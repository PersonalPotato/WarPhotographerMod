// War Photographer: server-side store of photo records (plan: WP_FilmRollComponent + WP_GalleryManager).
// Owned by: Filing.
//
// Prototype stand-in. Unfiled records are kept per player here; the Filing thread moves them onto a film roll
// item (so they drop on death and transfer), adds press points, and promotes filed records to the gallery.
// Keep the public API (AddUnfiled, FileAll, GetFiled) stable or update WP_PhotoService with it.

class WP_PhotoStore
{
	protected static ref WP_PhotoStore s_Instance;

	protected BaseWorld m_World;
	protected int m_iNextPhotoId = 1;
	protected ref map<int, ref array<ref WP_PhotoRecord>> m_mUnfiled = new map<int, ref array<ref WP_PhotoRecord>>();
	protected ref array<ref WP_PhotoRecord> m_aFiled = {};

	//------------------------------------------------------------------------------------------------
	static WP_PhotoStore Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_Instance.m_World != world)
		{
			s_Instance = new WP_PhotoStore();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	int NextPhotoId()
	{
		return m_iNextPhotoId++;
	}

	//------------------------------------------------------------------------------------------------
	void AddUnfiled(int playerId, notnull WP_PhotoRecord record)
	{
		array<ref WP_PhotoRecord> roll = m_mUnfiled.Get(playerId);
		if (!roll)
		{
			roll = {};
			m_mUnfiled.Set(playerId, roll);
		}

		roll.Insert(record);
	}

	//------------------------------------------------------------------------------------------------
	int GetUnfiledCount(int playerId)
	{
		array<ref WP_PhotoRecord> roll = m_mUnfiled.Get(playerId);
		if (!roll)
			return 0;

		return roll.Count();
	}

	//------------------------------------------------------------------------------------------------
	//! Move all of a player's unfiled records to the filed list. Returns how many were filed.
	int FileAll(int playerId)
	{
		array<ref WP_PhotoRecord> roll = m_mUnfiled.Get(playerId);
		if (!roll)
			return 0;

		int count = roll.Count();
		foreach (WP_PhotoRecord record : roll)
		{
			record.m_bFiled = true;
			m_aFiled.Insert(record);
		}

		m_mUnfiled.Remove(playerId);
		return count;
	}

	//------------------------------------------------------------------------------------------------
	array<ref WP_PhotoRecord> GetFiled()
	{
		return m_aFiled;
	}
}
