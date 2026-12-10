// War Photographer: the server gallery of filed photos (plan: WP_GalleryManager).
// Owned by: Filing.
//
// Holds every photo filed this session and writes it to JSON in the server profile folder after each filing, so
// a crash loses nothing and server owners can read or publish the gallery. One file per session:
//   $profile:WarPhotographer/gallery_YYYYMMDD_HHMMSS.json
// Public Support and the front page (game-mode layer, UI) hook GetOnPhotosFiled() instead of reaching in here.

//! What goes in the JSON file. Plain fields only so the JSON save context can serialise it member by member.
class WP_GalleryFile
{
	int m_iVersion = 1;
	string m_sSessionStarted;
	ref array<ref WP_PhotoRecord> m_aPhotos = {};
}

void WP_OnPhotosFiledMethod(array<ref WP_PhotoRecord> records, int filedById);
typedef func WP_OnPhotosFiledMethod;

class WP_GalleryManager
{
	protected static ref WP_GalleryManager s_Instance;

	protected BaseWorld m_World;
	protected ref WP_GalleryFile m_File = new WP_GalleryFile();
	protected string m_sFilePath;
	protected ref ScriptInvokerBase<WP_OnPhotosFiledMethod> m_OnPhotosFiled = new ScriptInvokerBase<WP_OnPhotosFiledMethod>();

	//------------------------------------------------------------------------------------------------
	static WP_GalleryManager Get()
	{
		BaseWorld world = GetGame().GetWorld();
		// Statics outlive a Workbench play session, so start a new gallery (and file) when the world changes.
		if (!s_Instance || s_Instance.m_World != world)
		{
			s_Instance = new WP_GalleryManager();
			s_Instance.m_World = world;
			s_Instance.StartSession();
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	protected void StartSession()
	{
		int year, month, day, hour, minute, second;
		System.GetYearMonthDay(year, month, day);
		System.GetHourMinuteSecond(hour, minute, second);

		string stamp = string.Format("%1%2%3_%4%5%6", year, Pad2(month), Pad2(day), Pad2(hour), Pad2(minute), Pad2(second));
		m_File.m_sSessionStarted = stamp;
		m_sFilePath = string.Format("%1/gallery_%2.json", WP_Settings.Get().m_sGalleryFolder, stamp);
	}

	//------------------------------------------------------------------------------------------------
	protected static string Pad2(int value)
	{
		if (value < 10)
			return "0" + value.ToString();

		return value.ToString();
	}

	//------------------------------------------------------------------------------------------------
	//! Invoked on the server after each filing, with the records just filed and the player who handed them in.
	ScriptInvokerBase<WP_OnPhotosFiledMethod> GetOnPhotosFiled()
	{
		return m_OnPhotosFiled;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: move records into the gallery and save. filedById is the player who carried the roll in, which may
	//! differ from the photographer.
	void AddFiled(notnull array<ref WP_PhotoRecord> records, int filedById)
	{
		string filedByName = GetGame().GetPlayerManager().GetPlayerName(filedById);
		float now = GetGame().GetWorld().GetWorldTime();

		foreach (WP_PhotoRecord record : records)
		{
			record.m_bFiled = true;
			record.m_iFiledById = filedById;
			record.m_sFiledByName = filedByName;
			record.m_fFiledWorldTime = now;
			m_File.m_aPhotos.Insert(record);
		}

		WP_Log.Info(string.Format("%1 filed %2 photos (gallery now %3)", filedByName, records.Count(), m_File.m_aPhotos.Count()));

		Save();
		m_OnPhotosFiled.Invoke(records, filedById);
	}

	//------------------------------------------------------------------------------------------------
	array<ref WP_PhotoRecord> GetPhotos()
	{
		return m_File.m_aPhotos;
	}

	//------------------------------------------------------------------------------------------------
	string GetFilePath()
	{
		return m_sFilePath;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: write the whole gallery to its JSON file. Returns false if writing failed.
	bool Save()
	{
		if (!WP_Settings.Get().m_bSaveGallery)
			return true;

		FileIO.MakeDirectory(WP_Settings.Get().m_sGalleryFolder);

		SCR_JsonSaveContext context = new SCR_JsonSaveContext();
		context.WriteValue("gallery", m_File);
		if (!context.SaveToFile(m_sFilePath))
		{
			WP_Log.Error("Could not write gallery to " + m_sFilePath);
			return false;
		}

		WP_Log.Debug("Gallery saved to " + m_sFilePath);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Read a gallery file written by Save, e.g. to show a past session. Returns null if it cannot be read.
	static WP_GalleryFile Load(string path)
	{
		SCR_JsonLoadContext context = new SCR_JsonLoadContext();
		if (!context.LoadFromFile(path))
			return null;

		WP_GalleryFile file = new WP_GalleryFile();
		if (!context.ReadValue("gallery", file))
			return null;

		return file;
	}
}
