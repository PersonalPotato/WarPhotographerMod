// War Photographer: the photographer's side of an image upload. The server asks for a photo (a select was picked),
// this makes a smaller wire copy of the stored shot and sends it in parts, paced to a bandwidth limit.
// Owned by: Capture. Client side; on a listen host or in single player the "upload" is a direct call.
//
// One request at a time:
//   WAIT    the shot is still being grabbed or processed (a pick right after the shutter), up to m_iImageUploadWaitMs
//   DECODE  read the stored BC1 DDS and decode it            (skipped if the stored file is already small enough)
//   SHRINK  scale to the wire size the server asked for, e.g. 720x480 (480x720 for portrait)
//   ENCODE  write <shotId>_w<longSide>.dds next to the shot (kept, so a second request reuses it)
//   SEND    m_iImagePartInts ints per part, one part every so often to stay under m_iImageUploadBytesPerSec
// Several sizes of one photo can be asked for (a select's 720, a carried roll's 240 thumbnail); each is its own request.
// A request for -longSide cancels that size, 0 cancels every size. A photo with no image here gets a "none" answer
// (partCount 0) at once, so the server can stop waiting and use the fallback.

enum WP_EUploadStage
{
	WAIT,
	DECODE,
	SHRINK,
	ENCODE,
	SEND
}

class WP_ImageUpload
{
	int m_iPhotoId;
	int m_iLongSide;
	int m_iShotId;
	WP_EUploadStage m_eStage;
	int m_iStarted;
	string m_sWirePath;

	ref array<int> m_aInts = {};
	ref WP_DdsReadJob m_ReadJob;
	ref WP_ImageShrinkJob m_ShrinkJob;
	ref WP_DdsWriteJob m_WriteJob;

	int m_iPartCount;
	int m_iNextPart;
	int m_iChecksum;
	int m_iNextSendAt;
}

class WP_ImageUploader
{
	protected static ref WP_ImageUploader s_Instance;
	protected static BaseWorld s_World;

	protected ref array<ref WP_ImageUpload> m_aQueue = {};
	protected ref WP_ImageUpload m_Current;
	protected bool m_bTicking;
	protected ref array<int> m_aPart = {};

	//------------------------------------------------------------------------------------------------
	static WP_ImageUploader Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_World != world)
		{
			if (s_Instance)
				s_Instance.Stop();

			s_World = world;
			s_Instance = new WP_ImageUploader();
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! The server wants photoId at longSide pixels on its long side. -longSide cancels that size, 0 cancels the photo.
	//! Larger requests (a select for the front page) go ahead of contact thumbnails, which can come a whole roll at once.
	void HandleRequest(int photoId, int longSide)
	{
		if (longSide <= 0)
		{
			Cancel(photoId, -longSide);
			return;
		}

		if (m_Current && m_Current.m_iPhotoId == photoId && m_Current.m_iLongSide == longSide)
			return;

		int insertAt = m_aQueue.Count();
		foreach (int i, WP_ImageUpload queued : m_aQueue)
		{
			if (queued.m_iPhotoId == photoId && queued.m_iLongSide == longSide)
				return;

			if (insertAt == m_aQueue.Count() && queued.m_iLongSide < longSide)
				insertAt = i;
		}

		WP_ImageUpload upload = new WP_ImageUpload();
		upload.m_iPhotoId = photoId;
		upload.m_iLongSide = longSide;
		upload.m_eStage = WP_EUploadStage.WAIT;
		upload.m_iStarted = System.GetTickCount();
		m_aQueue.InsertAt(upload, insertAt);
		StartTicking();
	}

	//------------------------------------------------------------------------------------------------
	//! Stop photoId's request at longSide, or every request for it if longSide is 0.
	protected void Cancel(int photoId, int longSide)
	{
		if (m_Current && m_Current.m_iPhotoId == photoId && (longSide == 0 || m_Current.m_iLongSide == longSide))
		{
			WP_Log.Debug(string.Format("Capture upload: photo #%1 cancelled by the server", photoId));
			m_Current = null;
		}

		for (int i = m_aQueue.Count() - 1; i >= 0; i--)
		{
			if (m_aQueue[i].m_iPhotoId == photoId && (longSide == 0 || m_aQueue[i].m_iLongSide == longSide))
				m_aQueue.RemoveOrdered(i);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void StartTicking()
	{
		if (m_bTicking)
			return;

		m_bTicking = true;
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void Stop()
	{
		if (m_bTicking)
			GetGame().GetCallqueue().Remove(Tick);

		m_bTicking = false;
		m_Current = null;
		m_aQueue.Clear();
	}

	//------------------------------------------------------------------------------------------------
	protected void Tick()
	{
		if (!m_Current && !m_aQueue.IsEmpty())
		{
			m_Current = m_aQueue[0];
			m_aQueue.RemoveOrdered(0);
		}

		if (!m_Current)
		{
			GetGame().GetCallqueue().Remove(Tick);
			m_bTicking = false;
			return;
		}

		StepUpload(m_Current, WP_Settings.Get().m_iCaptureSliceMs);
	}

	//------------------------------------------------------------------------------------------------
	protected void StepUpload(WP_ImageUpload upload, int budgetMs)
	{
		WP_Settings settings = WP_Settings.Get();
		WP_CaptureService capture = WP_CaptureService.Get();

		if (upload.m_eStage == WP_EUploadStage.WAIT)
		{
			upload.m_iShotId = capture.GetShotOfPhoto(upload.m_iPhotoId);
			string stored;
			if (upload.m_iShotId > 0)
				stored = capture.GetImagePath(upload.m_iShotId);

			if (!stored.IsEmpty())
			{
				StartConvert(upload, stored);
				return;
			}

			bool mayAppear = upload.m_iShotId > 0 && capture.IsShotInProgress(upload.m_iShotId);
			if (!mayAppear || System.GetTickCount() - upload.m_iStarted > settings.m_iImageUploadWaitMs)
				Finish(upload, false, "no image for this photo on this machine");

			return;
		}

		if (upload.m_eStage == WP_EUploadStage.DECODE)
		{
			if (!upload.m_ReadJob.Step(budgetMs))
				return;

			if (upload.m_ReadJob.HasFailed())
			{
				Finish(upload, false, "stored image doesn't decode");
				return;
			}

			WP_Image source = upload.m_ReadJob.GetImage();
			upload.m_ReadJob = null;
			upload.m_aInts.Clear();
			int dstW, dstH;
			WireSize(source.m_iWidth, source.m_iHeight, upload.m_iLongSide, dstW, dstH);
			upload.m_ShrinkJob = new WP_ImageShrinkJob(source, dstW, dstH, settings.m_iCaptureSamples);
			upload.m_eStage = WP_EUploadStage.SHRINK;
			return;
		}

		if (upload.m_eStage == WP_EUploadStage.SHRINK)
		{
			if (!upload.m_ShrinkJob.Step(budgetMs))
				return;

			upload.m_WriteJob = new WP_DdsWriteJob(upload.m_ShrinkJob.GetImage(), upload.m_sWirePath, WP_EDdsFormat.BC1);
			upload.m_ShrinkJob = null;
			upload.m_eStage = WP_EUploadStage.ENCODE;
			return;
		}

		if (upload.m_eStage == WP_EUploadStage.ENCODE)
		{
			if (!upload.m_WriteJob.Step(budgetMs))
				return;

			bool failed = upload.m_WriteJob.HasFailed();
			upload.m_WriteJob = null;
			if (failed || !StartSend(upload, upload.m_sWirePath))
				Finish(upload, false, "couldn't write the wire copy");

			return;
		}

		SendDueParts(upload);
	}

	//------------------------------------------------------------------------------------------------
	//! Wire size for a stored image: the long side becomes longSide (never larger than stored), multiples of 4.
	static void WireSize(int width, int height, int longSide, out int dstW, out int dstH)
	{
		if (width >= height)
		{
			dstW = longSide;
			if (dstW > width)
				dstW = width;
			dstH = (height * dstW) / width;
		}
		else
		{
			dstH = longSide;
			if (dstH > height)
				dstH = height;
			dstW = (width * dstH) / height;
		}

		dstW = dstW - (dstW & 3);
		dstH = dstH - (dstH & 3);
		if (dstW < 4)
			dstW = 4;
		if (dstH < 4)
			dstH = 4;
	}

	//------------------------------------------------------------------------------------------------
	protected void StartConvert(WP_ImageUpload upload, string stored)
	{
		WP_Settings settings = WP_Settings.Get();
		upload.m_sWirePath = string.Format("%1/%2_w%3.dds", WP_CaptureService.Get().GetFolder(), upload.m_iShotId, upload.m_iLongSide);

		// Made before for an earlier request: send it again
		if (FileIO.FileExists(upload.m_sWirePath) && StartSend(upload, upload.m_sWirePath))
			return;

		if (!WP_DdsHeader.ReadFile(stored, upload.m_aInts))
		{
			Finish(upload, false, "can't read " + stored);
			return;
		}

		int width, height, totalInts;
		if (!WP_DdsHeader.CheckBc1(upload.m_aInts, settings.m_iMaxImageSide, width, height, totalInts))
		{
			Finish(upload, false, "stored image isn't a BC1 DDS we wrote");
			return;
		}

		// Already small enough: send the stored file as it is
		int dstW, dstH;
		WireSize(width, height, upload.m_iLongSide, dstW, dstH);
		if (dstW == width && dstH == height)
		{
			if (!StartSend(upload, stored))
				Finish(upload, false, "can't read " + stored);

			return;
		}

		upload.m_ReadJob = new WP_DdsReadJob(upload.m_aInts, settings.m_iMaxImageSide);
		upload.m_eStage = WP_EUploadStage.DECODE;
	}

	//------------------------------------------------------------------------------------------------
	protected bool StartSend(WP_ImageUpload upload, string path)
	{
		WP_Settings settings = WP_Settings.Get();
		if (!WP_DdsHeader.ReadFile(path, upload.m_aInts))
			return false;

		int width, height, totalInts;
		if (!WP_DdsHeader.CheckBc1(upload.m_aInts, settings.m_iMaxImageSide, width, height, totalInts) || totalInts != upload.m_aInts.Count())
			return false;

		if (upload.m_aInts.Count() * 4 > settings.m_iMaxImageBytes)
			return false;

		int partInts = settings.m_iImagePartInts;
		upload.m_iPartCount = (upload.m_aInts.Count() + partInts - 1) / partInts;
		upload.m_iNextPart = 0;
		upload.m_iChecksum = WP_DdsHeader.Checksum(upload.m_aInts);
		upload.m_iNextSendAt = System.GetTickCount();
		upload.m_eStage = WP_EUploadStage.SEND;
		WP_Log.Debug(string.Format("Capture upload: photo #%1 ready to send, %2x%3, %4 bytes in %5 parts", upload.m_iPhotoId, width, height, upload.m_aInts.Count() * 4, upload.m_iPartCount));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected void SendDueParts(WP_ImageUpload upload)
	{
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!controller)
		{
			Finish(upload, false, "no player controller");
			return;
		}

		WP_Settings settings = WP_Settings.Get();
		int partInts = settings.m_iImagePartInts;
		int bytesPerSec = settings.m_iImageUploadBytesPerSec;
		if (bytesPerSec < 1024)
			bytesPerSec = 1024;

		int now = System.GetTickCount();
		while (upload.m_iNextPart < upload.m_iPartCount && now >= upload.m_iNextSendAt)
		{
			int first = upload.m_iNextPart * partInts;
			int count = upload.m_aInts.Count() - first;
			if (count > partInts)
				count = partInts;

			m_aPart.Resize(count);
			for (int i = 0; i < count; i++)
			{
				m_aPart[i] = upload.m_aInts[first + i];
			}

			controller.WP_SendImagePart(upload.m_iPhotoId, upload.m_iLongSide, upload.m_iNextPart, upload.m_iPartCount, upload.m_aInts.Count(), upload.m_iChecksum, m_aPart);
			upload.m_iNextPart++;
			upload.m_iNextSendAt = upload.m_iNextSendAt + (count * 4 * 1000) / bytesPerSec;

			// The controller call can cancel this upload (listen host: the server handles the part right here)
			if (m_Current != upload)
				return;
		}

		if (upload.m_iNextPart >= upload.m_iPartCount)
			Finish(upload, true, string.Empty);
	}

	//------------------------------------------------------------------------------------------------
	protected void Finish(WP_ImageUpload upload, bool sent, string why)
	{
		if (sent)
		{
			WP_Log.Debug(string.Format("Capture upload: photo #%1 sent in %2 ms", upload.m_iPhotoId, System.GetTickCount() - upload.m_iStarted));
		}
		else
		{
			WP_Log.Debug(string.Format("Capture upload: photo #%1 not sent: %2", upload.m_iPhotoId, why));
			SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
			if (controller)
				controller.WP_SendImagePart(upload.m_iPhotoId, upload.m_iLongSide, 0, 0, 0, 0, new array<int>());
		}

		if (m_Current == upload)
			m_Current = null;
	}
}
