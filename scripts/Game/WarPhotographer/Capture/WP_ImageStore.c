// War Photographer: the server's photo images. Asks a photographer's machine for a photo when it is picked as a
// select, takes the upload in parts, checks it, and keeps it for the front page.
// Owned by: Capture. Server only.
//
// Rules (docs/CAPTURE.md, "Uploads"):
//   - Only selects are asked for, and only from the photographer's own machine (it has the shot). A dropped select
//     cancels its upload.
//   - A part is accepted only from the player the server asked, for a photo that is still a select, in order, within
//     m_iMaxImageBytes, and at no more than twice the upload rate. The first part must be a BC1 DDS header of a sane
//     size; the whole image must match the size it declared and its checksum.
//   - Images sit in memory up to m_iImageCacheMaxBytes; dropped selects go first, then the oldest.
//   - With m_bKeepImages the server also writes $profile:WarPhotographer/images/<session>_<photoId>.dds, and deletes
//     files older than m_iImageRetentionDays when it starts. Off: images last for the round only.
//   - m_bPhotoImages off: nothing is asked for; every photo uses the re-shoot or captioned frame.

void WP_ImageReadyMethod(int photoId);
typedef func WP_ImageReadyMethod;
typedef ScriptInvokerBase<WP_ImageReadyMethod> WP_ImageReadyInvoker;

class WP_ServerImage
{
	int m_iPhotoId;
	int m_iUploaderId;
	int m_iRequestedAt;
	int m_iLastPartAt;
	int m_iTotalInts;
	int m_iPartCount;
	int m_iChecksum;
	int m_iNextPart;
	int m_iWidth;
	int m_iHeight;
	bool m_bComplete;
	bool m_bSelect;
	bool m_bThumb;			//!< a contact thumbnail for a carried roll, relayed to m_iRelayTo and not kept
	int m_iRelayTo;
	int m_iLongSide;		//!< the size asked for, so a cancel stops only this request
	ref array<int> m_aInts = {};
}

class WP_ImageStore
{
	protected static ref WP_ImageStore s_Instance;
	protected static BaseWorld s_World;

	protected ref map<int, ref WP_ServerImage> m_mImages = new map<int, ref WP_ServerImage>();
	//! Contact thumbnails on their way from a photographer to the teammate who filed their roll (photo id -> upload)
	protected ref map<int, ref WP_ServerImage> m_mThumbs = new map<int, ref WP_ServerImage>();
	protected ref map<int, int> m_mRateWindowStart = new map<int, int>();	//!< player id -> tick of the current 1 s window
	protected ref map<int, int> m_mRateWindowBytes = new map<int, int>();	//!< player id -> bytes in that window
	protected ref WP_ImageReadyInvoker m_OnImageReady = new WP_ImageReadyInvoker();
	protected string m_sSession;
	protected bool m_bTicking;

	//------------------------------------------------------------------------------------------------
	static WP_ImageStore Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_World != world)
		{
			if (s_Instance)
				s_Instance.Shutdown();

			s_World = world;
			s_Instance = new WP_ImageStore();
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	void WP_ImageStore()
	{
		int year, month, day, hour, minute, second;
		System.GetYearMonthDay(year, month, day);
		System.GetHourMinuteSecond(hour, minute, second);
		m_sSession = string.Format("%1%2%3_%4%5%6", year, Pad2(month), Pad2(day), Pad2(hour), Pad2(minute), Pad2(second));

		if (IsAuthority())
		{
			WP_PictureDesk.Get().GetOnSelectChanged().Insert(OnSelectChanged);
			WP_GalleryManager.Get().GetOnPhotosFiled().Insert(OnPhotosFiled);
		}

		if (IsAuthority() && WP_Settings.Get().m_bKeepImages)
		{
			FileIO.MakeDirectory("$profile:WarPhotographer");
			FileIO.MakeDirectory(WP_Settings.Get().m_sImageFolder);
			DeleteExpiredImages();
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void Shutdown()
	{
		// No unhook needed: the old world's picture desk (and its invoker) is replaced along with this store
		if (m_bTicking)
			GetGame().GetCallqueue().Remove(CheckStalled);

		m_bTicking = false;
	}

	//------------------------------------------------------------------------------------------------
	//! (photoId) once a photo's image is complete on the server. Step 5 pushes front page images from here.
	WP_ImageReadyInvoker GetOnImageReady()
	{
		return m_OnImageReady;
	}

	//------------------------------------------------------------------------------------------------
	//! The image as DDS ints, or null if the server doesn't have it (yet).
	array<int> GetImage(int photoId)
	{
		WP_ServerImage image = m_mImages.Get(photoId);
		if (!image || !image.m_bComplete)
			return null;

		return image.m_aInts;
	}

	//------------------------------------------------------------------------------------------------
	bool HasImage(int photoId)
	{
		return GetImage(photoId) != null;
	}

	//------------------------------------------------------------------------------------------------
	//! Player who uploaded photoId's image (its photographer), 0 if the server has none.
	int GetUploaderId(int photoId)
	{
		WP_ServerImage image = m_mImages.Get(photoId);
		if (!image)
			return 0;

		return image.m_iUploaderId;
	}

	//------------------------------------------------------------------------------------------------
	//! True while a contact thumbnail of photoId is on its way to a filer (self-test, debugging).
	bool IsThumbPending(int photoId)
	{
		return m_mThumbs.Contains(photoId);
	}

	//------------------------------------------------------------------------------------------------
	//! Long side the server asked for (m_iWireImageLongSide), 0 if it has no image.
	int GetLongSide(int photoId)
	{
		WP_ServerImage image = m_mImages.Get(photoId);
		if (!image)
			return 0;

		return image.m_iLongSide;
	}

	//------------------------------------------------------------------------------------------------
	//! Checksum of a complete image (WP_DdsHeader.Checksum), for the push to players.
	int GetChecksum(int photoId)
	{
		WP_ServerImage image = m_mImages.Get(photoId);
		if (!image)
			return 0;

		return image.m_iChecksum;
	}

	//------------------------------------------------------------------------------------------------
	//! Drop photoId's image or upload from memory (a kept file stays). Self-test cleanup, admin tools.
	void Forget(int photoId)
	{
		m_mImages.Remove(photoId);
	}

	//------------------------------------------------------------------------------------------------
	//! Path of the kept file, or empty if images aren't kept on disk.
	string GetImagePath(int photoId)
	{
		WP_Settings settings = WP_Settings.Get();
		if (!settings.m_bKeepImages || !HasImage(photoId))
			return string.Empty;

		return string.Format("%1/%2_%3.dds", settings.m_sImageFolder, m_sSession, photoId);
	}

	//------------------------------------------------------------------------------------------------
	// Asking for images
	//------------------------------------------------------------------------------------------------
	//! Server: a select was picked or dropped (WP_PictureDesk.GetOnSelectChanged).
	void OnSelectChanged(WP_PhotoRecord record, int playerId, bool selected)
	{
		if (!IsAuthority() || !record)
			return;

		WP_Settings settings = WP_Settings.Get();
		WP_ServerImage image = m_mImages.Get(record.m_iPhotoId);

		if (!selected)
		{
			if (!image)
				return;

			image.m_bSelect = false;
			if (!image.m_bComplete)
			{
				// Stop the photographer's upload; a later pick asks again
				SendRequest(image.m_iUploaderId, record.m_iPhotoId, -image.m_iLongSide);
				m_mImages.Remove(record.m_iPhotoId);
			}

			return;
		}

		if (!settings.m_bPhotoImages)
			return;

		if (image)
		{
			image.m_bSelect = true;
			return; // complete already, or on its way
		}

		// No image was taken for this shot (capture off, refused, console, the grab was busy)
		if (record.m_iClientShotId <= 0)
			return;

		if (!IsConnected(record.m_iPhotographerId))
		{
			WP_Log.Debug(string.Format("Image store: photo #%1 picked, but its photographer has left; no image", record.m_iPhotoId));
			return;
		}

		image = new WP_ServerImage();
		image.m_iPhotoId = record.m_iPhotoId;
		image.m_iUploaderId = record.m_iPhotographerId;
		image.m_iRequestedAt = System.GetTickCount();
		image.m_iLastPartAt = image.m_iRequestedAt;
		image.m_bSelect = true;
		image.m_iLongSide = settings.m_iWireImageLongSide;
		m_mImages.Set(record.m_iPhotoId, image);

		SendRequest(record.m_iPhotographerId, record.m_iPhotoId, settings.m_iWireImageLongSide);
		StartChecking();
	}

	//------------------------------------------------------------------------------------------------
	//! Server: rolls were filed (WP_GalleryManager.GetOnPhotosFiled). For frames someone else shot, ask each
	//! photographer for small contact thumbnails, so the filer's contact sheet shows real frames.
	void OnPhotosFiled(array<ref WP_PhotoRecord> records, int filedById)
	{
		WP_Settings settings = WP_Settings.Get();
		if (!IsAuthority() || !records || !settings.m_bPhotoImages || !settings.m_bRollThumbnails)
			return;

		int asked = 0;
		foreach (WP_PhotoRecord record : records)
		{
			// (-wpPushToSelf treats your own rolls as carried, to test this on one machine)
			if (!record || record.m_iClientShotId <= 0)
				continue;

			if (record.m_iPhotographerId == filedById && !WP_ImagePusher.PushToSelf())
				continue;

			if (m_mThumbs.Contains(record.m_iPhotoId) || !IsConnected(record.m_iPhotographerId))
				continue;

			WP_ServerImage thumb = new WP_ServerImage();
			thumb.m_iPhotoId = record.m_iPhotoId;
			thumb.m_iUploaderId = record.m_iPhotographerId;
			thumb.m_iRequestedAt = System.GetTickCount();
			thumb.m_iLastPartAt = thumb.m_iRequestedAt;
			thumb.m_bThumb = true;
			thumb.m_iRelayTo = filedById;
			thumb.m_iLongSide = settings.m_iRollThumbLongSide;
			m_mThumbs.Set(record.m_iPhotoId, thumb);
			SendRequest(record.m_iPhotographerId, record.m_iPhotoId, thumb.m_iLongSide);
			asked++;
		}

		if (asked > 0)
		{
			WP_Log.Debug(string.Format("Image store: asked for %1 contact thumbnails for player %2's filing", asked, filedById));
			StartChecking();
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void SendRequest(int playerId, int photoId, int longSide)
	{
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(playerId));
		if (controller)
			controller.WP_RequestImage(photoId, longSide);
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsConnected(int playerId)
	{
		return playerId > 0 && GetGame().GetPlayerManager().GetPlayerController(playerId) != null;
	}

	//------------------------------------------------------------------------------------------------
	// Receiving
	//------------------------------------------------------------------------------------------------
	//! Server: one part of an image from senderId (the RPC sender, never a parameter the client chose).
	//! longSide is the size the server asked for (a select's copy, or a contact thumbnail). partCount 0 means the
	//! photographer has no image for it.
	void HandleImagePart(int senderId, int photoId, int longSide, int part, int partCount, int totalInts, int checksum, notnull array<int> data)
	{
		if (!IsAuthority())
			return;

		WP_Settings settings = WP_Settings.Get();
		bool thumbPart = longSide == settings.m_iRollThumbLongSide;
		WP_ServerImage image;
		if (thumbPart)
			image = m_mThumbs.Get(photoId);
		else
			image = m_mImages.Get(photoId);

		if (!image || image.m_bComplete || image.m_iUploaderId != senderId || image.m_iLongSide != longSide)
		{
			WP_Log.Debug(string.Format("Image store: ignored an image part for photo #%1 from player %2 (not asked for)", photoId, senderId));
			return;
		}

		if (partCount <= 0)
		{
			WP_Log.Debug(string.Format("Image store: player %1 has no image for photo #%2", senderId, photoId));
			Discard(image);
			return;
		}

		if (!image.m_bThumb && !image.m_bSelect)
		{
			Refuse(image, "no longer a select");
			return;
		}

		if (!WithinRate(senderId, data.Count() * 4))
		{
			Refuse(image, "sending faster than the upload limit");
			return;
		}

		if (part == 0)
		{
			int width, height, declaredInts;
			// A thumbnail may be no larger than asked for
			int maxSide = settings.m_iMaxImageSide;
			if (image.m_bThumb)
				maxSide = image.m_iLongSide;

			if (!WP_DdsHeader.CheckBc1(data, maxSide, width, height, declaredInts))
			{
				Refuse(image, "not a BC1 DDS of an allowed size");
				return;
			}

			if (declaredInts != totalInts || totalInts * 4 > settings.m_iMaxImageBytes)
			{
				Refuse(image, string.Format("size %1 bytes doesn't match its header or is over the limit", totalInts * 4));
				return;
			}

			image.m_iWidth = width;
			image.m_iHeight = height;
			image.m_iTotalInts = totalInts;
			image.m_iPartCount = partCount;
			image.m_iChecksum = checksum;
			image.m_aInts.Reserve(totalInts);
		}

		if (part != image.m_iNextPart || partCount != image.m_iPartCount || totalInts != image.m_iTotalInts || checksum != image.m_iChecksum)
		{
			Refuse(image, string.Format("part %1 of %2 out of order or inconsistent", part, partCount));
			return;
		}

		if (data.Count() > settings.m_iImagePartInts || image.m_aInts.Count() + data.Count() > image.m_iTotalInts)
		{
			Refuse(image, "part too large");
			return;
		}

		image.m_aInts.InsertAll(data);
		image.m_iNextPart++;
		image.m_iLastPartAt = System.GetTickCount();

		if (image.m_iNextPart < image.m_iPartCount)
			return;

		if (image.m_aInts.Count() != image.m_iTotalInts || WP_DdsHeader.Checksum(image.m_aInts) != image.m_iChecksum)
		{
			Refuse(image, "incomplete or checksum mismatch");
			return;
		}

		if (image.m_bThumb)
			Relay(image);
		else
			Complete(image);
	}

	//------------------------------------------------------------------------------------------------
	//! A contact thumbnail is in: send it straight on to the filer and forget it.
	protected void Relay(WP_ServerImage thumb)
	{
		m_mThumbs.Remove(thumb.m_iPhotoId);
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(thumb.m_iRelayTo));
		if (!controller)
			return;

		WP_ImagePusher.SendWhole(controller, thumb.m_iPhotoId, thumb.m_iLongSide, thumb.m_aInts, thumb.m_iChecksum);
		WP_Log.Debug(string.Format("Image store: contact thumbnail of photo #%1 relayed to player %2 (%3 KB)", thumb.m_iPhotoId, thumb.m_iRelayTo, thumb.m_iTotalInts * 4 / 1024));
	}

	//------------------------------------------------------------------------------------------------
	protected void Discard(WP_ServerImage image)
	{
		if (image.m_bThumb)
			m_mThumbs.Remove(image.m_iPhotoId);
		else
			m_mImages.Remove(image.m_iPhotoId);
	}

	//------------------------------------------------------------------------------------------------
	protected void Complete(WP_ServerImage image)
	{
		WP_Settings settings = WP_Settings.Get();
		image.m_bComplete = true;
		WP_Log.Info(string.Format("Image store: photo #%1 image in, %2x%3, %4 KB, %5 ms after the pick", image.m_iPhotoId,
			image.m_iWidth, image.m_iHeight, image.m_iTotalInts * 4 / 1024, System.GetTickCount() - image.m_iRequestedAt));

		if (settings.m_bKeepImages)
		{
			string path = string.Format("%1/%2_%3.dds", settings.m_sImageFolder, m_sSession, image.m_iPhotoId);
			if (!WP_DdsHeader.WriteFile(path, image.m_aInts))
				WP_Log.Warning("Image store: can't write " + path);
		}

		EvictOverLimit(image.m_iPhotoId);
		m_OnImageReady.Invoke(image.m_iPhotoId);
	}

	//------------------------------------------------------------------------------------------------
	protected void Refuse(WP_ServerImage image, string why)
	{
		WP_Log.Warning(string.Format("Image store: refused the image for photo #%1 from player %2: %3", image.m_iPhotoId, image.m_iUploaderId, why));
		SendRequest(image.m_iUploaderId, image.m_iPhotoId, -image.m_iLongSide);
		Discard(image);
	}

	//------------------------------------------------------------------------------------------------
	//! Counts bytes per player in 5-second windows (reliable RPCs can arrive bunched after a lag spike); false once a
	//! player goes over twice the upload rate.
	protected bool WithinRate(int playerId, int bytes)
	{
		int now = System.GetTickCount();
		int windowStart;
		if (!m_mRateWindowStart.Find(playerId, windowStart) || now - windowStart >= 5000)
		{
			m_mRateWindowStart.Set(playerId, now);
			m_mRateWindowBytes.Set(playerId, 0);
		}

		int used = m_mRateWindowBytes.Get(playerId) + bytes;
		m_mRateWindowBytes.Set(playerId, used);
		return used <= 10 * WP_Settings.Get().m_iImageUploadBytesPerSec;
	}

	//------------------------------------------------------------------------------------------------
	//! Drop images until the cache fits: dropped selects first, then the oldest. keepId is never dropped.
	protected void EvictOverLimit(int keepId)
	{
		int limit = WP_Settings.Get().m_iImageCacheMaxBytes;
		while (CachedBytes() > limit)
		{
			int victim = 0;
			int victimAge = -1;
			bool victimSelect = true;
			int now = System.GetTickCount();
			foreach (int photoId, WP_ServerImage image : m_mImages)
			{
				if (!image.m_bComplete || photoId == keepId)
					continue;

				int age = now - image.m_iRequestedAt;
				bool better = (victimSelect && !image.m_bSelect) || (victimSelect == image.m_bSelect && age > victimAge);
				if (victim == 0 || better)
				{
					victim = photoId;
					victimAge = age;
					victimSelect = image.m_bSelect;
				}
			}

			if (victim == 0)
				return;

			WP_Log.Debug(string.Format("Image store: cache full, dropped the image of photo #%1 from memory", victim));
			m_mImages.Remove(victim);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected int CachedBytes()
	{
		int bytes = 0;
		foreach (int photoId, WP_ServerImage image : m_mImages)
		{
			bytes += image.m_aInts.Count() * 4;
		}

		return bytes;
	}

	//------------------------------------------------------------------------------------------------
	//! Every couple of seconds while uploads are under way: drop uploads that stalled (photographer left, lost).
	protected void StartChecking()
	{
		if (m_bTicking)
			return;

		m_bTicking = true;
		GetGame().GetCallqueue().CallLater(CheckStalled, 2000, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void CheckStalled()
	{
		bool pendingImages = DropStalled(m_mImages, WP_Settings.Get().m_iImageUploadTimeoutMs);
		// Thumbnails queue behind each other on the photographer's machine (a whole roll), so they get longer
		bool pendingThumbs = DropStalled(m_mThumbs, WP_Settings.Get().m_iRollThumbTimeoutMs);
		if (!pendingImages && !pendingThumbs)
		{
			GetGame().GetCallqueue().Remove(CheckStalled);
			m_bTicking = false;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Drop uploads in uploads with no part for timeoutMs, or whose photographer left. True if any are still going.
	protected bool DropStalled(notnull map<int, ref WP_ServerImage> uploads, int timeoutMs)
	{
		int now = System.GetTickCount();
		bool pending = false;
		array<int> stalled = {};
		foreach (int photoId, WP_ServerImage image : uploads)
		{
			if (image.m_bComplete)
				continue;

			if (now - image.m_iLastPartAt > timeoutMs || !IsConnected(image.m_iUploaderId))
				stalled.Insert(photoId);
			else
				pending = true;
		}

		foreach (int stalledId : stalled)
		{
			WP_Log.Debug(string.Format("Image store: the upload of photo #%1 stalled; no image", stalledId));
			uploads.Remove(stalledId);
		}

		return pending;
	}

	//------------------------------------------------------------------------------------------------
	// Retention
	//------------------------------------------------------------------------------------------------
	protected void DeleteExpiredImages()
	{
		WP_Settings settings = WP_Settings.Get();
		if (settings.m_iImageRetentionDays <= 0)
			return;

		int year, month, day;
		System.GetYearMonthDay(year, month, day);
		int today = DayNumber(year, month, day);

		array<string> files = {};
		FileIO.FindFiles(files.Insert, settings.m_sImageFolder, ".dds");
		int deleted = 0;
		foreach (string file : files)
		{
			int fileDay = DayFromName(file);
			if (fileDay > 0 && today - fileDay > settings.m_iImageRetentionDays)
			{
				FileIO.DeleteFile(file);
				deleted++;
			}
		}

		if (deleted > 0)
			WP_Log.Info(string.Format("Image store: deleted %1 images older than %2 days", deleted, settings.m_iImageRetentionDays));
	}

	//------------------------------------------------------------------------------------------------
	//! Day number from a file named .../YYYYMMDD_HHMMSS_<photoId>.dds, or 0 if the name doesn't fit.
	static int DayFromName(string path)
	{
		int slash = path.LastIndexOf("/");
		string name = path.Substring(slash + 1, path.Length() - slash - 1);
		if (name.Length() < 9 || name.Get(8) != "_")
			return 0;

		int year = name.Substring(0, 4).ToInt();
		int month = name.Substring(4, 2).ToInt();
		int day = name.Substring(6, 2).ToInt();
		if (year < 2000 || month < 1 || month > 12 || day < 1 || day > 31)
			return 0;

		return DayNumber(year, month, day);
	}

	//------------------------------------------------------------------------------------------------
	//! Days since a fixed point (civil calendar), so two dates subtract to the days between them.
	static int DayNumber(int year, int month, int day)
	{
		if (month <= 2)
			year--;

		int era = year / 400;
		int yearOfEra = year - era * 400;
		int shifted = month + 9;
		if (month > 2)
			shifted = month - 3;

		int dayOfYear = (153 * shifted + 2) / 5 + day - 1;
		int dayOfEra = yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
		return era * 146097 + dayOfEra;
	}

	//------------------------------------------------------------------------------------------------
	protected static string Pad2(int value)
	{
		if (value < 10)
			return "0" + value.ToString();

		return value.ToString();
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsAuthority()
	{
		return !Replication.IsRunning() || Replication.IsServer();
	}
}
