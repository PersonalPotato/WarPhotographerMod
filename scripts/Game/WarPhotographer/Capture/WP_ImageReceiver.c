// War Photographer: a player's side of the front page push. Puts each photo back together, checks it, writes it to
// $profile and registers it, so the open front page swaps the placeholder or re-shoot for the picture.
// Owned by: Capture. Client side (on a listen host the server's own screen goes through here too, without an RPC).
//
// Two kinds arrive: front page copies (720x480) at round end, and contact thumbnails (240x160) of a roll this player
// filed for a teammate. Files go to <m_sCaptureFolder>/received/<photoId>_<longSide>.dds. Photo ids restart every
// session, so the folder is emptied when the world changes. A photo this machine took itself is left alone; a
// received thumbnail is replaced by a larger copy when one arrives, never the other way round.

class WP_ReceivedImage
{
	int m_iPartCount;
	int m_iTotalInts;
	int m_iChecksum;
	int m_iNextPart;
	ref array<int> m_aInts = {};
}

class WP_ImageReceiver
{
	protected static ref WP_ImageReceiver s_Instance;
	protected static BaseWorld s_World;

	protected string m_sFolder;
	protected ref map<string, ref WP_ReceivedImage> m_mIncoming = new map<string, ref WP_ReceivedImage>();	//!< "photoId:longSide"
	protected ref map<int, int> m_mRegisteredSide = new map<int, int>();	//!< photo id -> long side of the copy registered here

	//------------------------------------------------------------------------------------------------
	static WP_ImageReceiver Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_World != world)
		{
			s_World = world;
			s_Instance = new WP_ImageReceiver();
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	void WP_ImageReceiver()
	{
		WP_Settings settings = WP_Settings.Get();
		m_sFolder = settings.m_sCaptureFolder + "/received";
		FileIO.MakeDirectory("$profile:WarPhotographer");
		FileIO.MakeDirectory(settings.m_sCaptureFolder);
		FileIO.MakeDirectory(m_sFolder);

		array<string> files = {};
		FileIO.FindFiles(files.Insert, m_sFolder, ".dds");
		foreach (string file : files)
		{
			FileIO.DeleteFile(file);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! One part of photoId's image from the server (WP_ImagePusher, or a relayed contact thumbnail).
	void HandlePart(int photoId, int longSide, int part, int partCount, int totalInts, int checksum, notnull array<int> data)
	{
		WP_Settings settings = WP_Settings.Get();
		if (!Wants(photoId, longSide))
			return;

		if (partCount <= 0 || totalInts <= 0 || totalInts * 4 > settings.m_iMaxImageBytes)
			return;

		string key = string.Format("%1:%2", photoId, longSide);
		WP_ReceivedImage image = m_mIncoming.Get(key);
		if (part == 0)
		{
			int width, height, declaredInts;
			if (!WP_DdsHeader.CheckBc1(data, settings.m_iMaxImageSide, width, height, declaredInts) || declaredInts != totalInts)
			{
				WP_Log.Warning(string.Format("Image receiver: photo #%1 isn't a BC1 DDS of an allowed size; ignored", photoId));
				m_mIncoming.Remove(key);
				return;
			}

			image = new WP_ReceivedImage();
			image.m_iPartCount = partCount;
			image.m_iTotalInts = totalInts;
			image.m_iChecksum = checksum;
			image.m_aInts.Reserve(totalInts);
			m_mIncoming.Set(key, image);
		}

		if (!image || part != image.m_iNextPart || partCount != image.m_iPartCount || totalInts != image.m_iTotalInts)
			return;

		if (image.m_aInts.Count() + data.Count() > image.m_iTotalInts)
		{
			m_mIncoming.Remove(key);
			return;
		}

		image.m_aInts.InsertAll(data);
		image.m_iNextPart++;
		if (image.m_iNextPart < image.m_iPartCount)
			return;

		m_mIncoming.Remove(key);
		if (image.m_aInts.Count() != image.m_iTotalInts || WP_DdsHeader.Checksum(image.m_aInts) != image.m_iChecksum)
		{
			WP_Log.Warning(string.Format("Image receiver: photo #%1 arrived damaged; keeping the fallback", photoId));
			return;
		}

		// A larger copy may have finished while this one was on its way
		if (!Wants(photoId, longSide))
			return;

		string path = string.Format("%1/%2_%3.dds", m_sFolder, photoId, longSide);
		if (!WP_DdsHeader.WriteFile(path, image.m_aInts))
		{
			// A machine that can't write files (console?) keeps the re-shoot or captioned frame
			WP_Log.Debug("Image receiver: can't write " + path);
			return;
		}

		WP_Log.Debug(string.Format("Image receiver: photo #%1 in, %2 KB", photoId, image.m_iTotalInts * 4 / 1024));
		m_mRegisteredSide.Set(photoId, longSide);
		WP_PhotoThumbnail.Register(photoId, path);
	}

	//------------------------------------------------------------------------------------------------
	//! Long side of the received copy registered for photoId, 0 if none (self-test, debugging).
	int GetRegisteredSide(int photoId)
	{
		int side;
		m_mRegisteredSide.Find(photoId, side);
		return side;
	}

	//------------------------------------------------------------------------------------------------
	//! False if this machine already shows photoId at least this large: its own shot (always the full size), or a
	//! received copy no smaller than longSide.
	protected bool Wants(int photoId, int longSide)
	{
		if (!WP_PhotoThumbnail.HasImage(photoId))
			return true;

		int registeredSide;
		if (!m_mRegisteredSide.Find(photoId, registeredSide))
			return WP_ImagePusher.PushToSelf(); // its own shot (the diag flag replaces it to test the push)

		return registeredSide < longSide;
	}
}
