// War Photographer: a roll of film as an inventory item (plan: WP_FilmRollComponent).
// Owned by: Filing.
//
// The roll holds the unfiled WP_PhotoRecords of one photographer. Because the records live on an item, they move
// with it: a photographer who dies drops the roll (see WP_PhotoStore.OnControllableDestroyed), anyone can pick it
// up, and whoever carries it to a press point files it under the original photographer's name.
//
// A roll is in one of three states:
//   fresh    no photos, not in a camera. Photographers carry spares; the press point hands them out.
//   loaded   in the photographer's camera (still an inventory item, flagged m_bLoaded). New photos go here.
//   exposed  has photos, not in a camera. Sits in inventory until filed; drops on death.
// The camera owns when a roll is swapped (WP_PhotoStore.LoadFreshRoll / UnloadRoll); this item only holds state.
//
// Records are server-only. Clients see the replicated photo count, loaded flag and photographer's name, which is
// enough for the filing action and a frame counter.

[ComponentEditorProps(category: "GameScripted/WarPhotographer", description: "Film roll that holds unfiled photos")]
class WP_FilmRollComponentClass : ScriptComponentClass
{
}

class WP_FilmRollComponent : ScriptComponent
{
	//! Prefab spawned when a photographer shoots without a usable roll in their inventory.
	static const ResourceName DEFAULT_PREFAB = "{7A3C51E28F04B9D6}Prefabs/Items/WarPhotographer/WP_FilmRoll.et";

	//! Every roll in the current world, so the store can find rolls wherever they are (inventory, ground, body).
	protected static ref array<WP_FilmRollComponent> s_aAllRolls = {};

	[Attribute(defvalue: "36", desc: "Exposures on this roll", params: "1 72 1", category: "WarPhotographer")]
	protected int m_iCapacity;

	//! Server only: the photos on the roll, oldest first.
	protected ref array<ref WP_PhotoRecord> m_aRecords = {};

	[RplProp()]
	protected int m_iPhotoCount;

	//! Player who exposed this roll, 0 while the roll is fresh.
	[RplProp()]
	protected int m_iPhotographerId;

	[RplProp()]
	protected string m_sPhotographerName;

	//! In a camera. Set and cleared by WP_PhotoStore on the server.
	[RplProp()]
	protected bool m_bLoaded;

	//! Filed and about to be deleted. Never counts as fresh or loaded again.
	[RplProp()]
	protected bool m_bDeveloped;

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		s_aAllRolls.Insert(this);

		if (WP_PhotoStore.IsAuthority())
			GetGame().GetCallqueue().CallLater(HookDeathDrops, 0);
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		s_aAllRolls.RemoveItem(this);
		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	protected void HookDeathDrops()
	{
		WP_PhotoStore.Get().EnsureHooked();
	}

	//------------------------------------------------------------------------------------------------
	//! All rolls currently in the world. Null entries are skipped by callers.
	static array<WP_FilmRollComponent> GetAll()
	{
		return s_aAllRolls;
	}

	//------------------------------------------------------------------------------------------------
	static WP_FilmRollComponent FromEntity(IEntity entity)
	{
		if (!entity)
			return null;

		return WP_FilmRollComponent.Cast(entity.FindComponent(WP_FilmRollComponent));
	}

	//------------------------------------------------------------------------------------------------
	//! Rolls carried by character (in any of its storages). Works on clients too, for the replicated fields.
	static void FindRollsCarriedBy(IEntity character, notnull array<WP_FilmRollComponent> outRolls)
	{
		if (!character)
			return;

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(character.FindComponent(InventoryStorageManagerComponent));
		if (!inventory)
			return;

		array<IEntity> items = {};
		inventory.GetItems(items);
		foreach (IEntity item : items)
		{
			WP_FilmRollComponent roll = FromEntity(item);
			if (roll)
				outRolls.Insert(roll);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The roll in character's camera, or null. Works on clients too.
	static WP_FilmRollComponent FindLoadedRoll(IEntity character)
	{
		array<WP_FilmRollComponent> rolls = {};
		FindRollsCarriedBy(character, rolls);
		foreach (WP_FilmRollComponent roll : rolls)
		{
			if (roll.IsLoaded())
				return roll;
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! Spare rolls character carries. Works on clients too.
	static int CountFreshRolls(IEntity character)
	{
		array<WP_FilmRollComponent> rolls = {};
		FindRollsCarriedBy(character, rolls);

		int count;
		foreach (WP_FilmRollComponent roll : rolls)
		{
			if (roll.IsFresh())
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: put a photo on the roll. The first photo claims the roll for its photographer.
	bool AddRecord(notnull WP_PhotoRecord record)
	{
		if (IsFull() || m_bDeveloped)
			return false;

		if (m_iPhotographerId == 0)
		{
			m_iPhotographerId = record.m_iPhotographerId;
			m_sPhotographerName = record.m_sPhotographerName;
		}

		m_aRecords.Insert(record);
		m_iPhotoCount = m_aRecords.Count();
		Replication.BumpMe();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: mark the roll as in (or out of) a camera.
	void SetLoaded(bool loaded)
	{
		if (m_bLoaded == loaded)
			return;

		m_bLoaded = loaded;
		Replication.BumpMe();
	}

	//------------------------------------------------------------------------------------------------
	//! Server: the roll has been filed. Deletion can take a moment, so make sure nothing reuses it meanwhile.
	void MarkDeveloped()
	{
		m_bDeveloped = true;
		m_bLoaded = false;
		Replication.BumpMe();
	}

	//------------------------------------------------------------------------------------------------
	//! Server: hand the records over (for filing or for moving them to another roll) and empty the roll.
	void TakeRecords(notnull array<ref WP_PhotoRecord> outRecords)
	{
		foreach (WP_PhotoRecord record : m_aRecords)
		{
			outRecords.Insert(record);
		}

		m_aRecords.Clear();
		m_iPhotoCount = 0;
		Replication.BumpMe();
	}

	//------------------------------------------------------------------------------------------------
	//! Server: copy owner and records from another roll (used when a dropped roll has to be respawned).
	void AdoptFrom(notnull WP_FilmRollComponent other)
	{
		m_iPhotographerId = other.m_iPhotographerId;
		m_sPhotographerName = other.m_sPhotographerName;
		m_iCapacity = other.m_iCapacity;
		other.TakeRecords(m_aRecords);
		m_iPhotoCount = m_aRecords.Count();
		Replication.BumpMe();
	}

	//------------------------------------------------------------------------------------------------
	//! Server only. Read-only view of the records; use TakeRecords to move them.
	array<ref WP_PhotoRecord> GetRecords()
	{
		return m_aRecords;
	}

	//------------------------------------------------------------------------------------------------
	int GetPhotoCount()
	{
		return m_iPhotoCount;
	}

	//------------------------------------------------------------------------------------------------
	bool HasPhotos()
	{
		return m_iPhotoCount > 0;
	}

	//------------------------------------------------------------------------------------------------
	bool IsFull()
	{
		return m_iPhotoCount >= m_iCapacity;
	}

	//------------------------------------------------------------------------------------------------
	//! A spare roll nobody has shot on and that is not in a camera.
	bool IsFresh()
	{
		return m_iPhotoCount == 0 && !m_bLoaded && !m_bDeveloped;
	}

	//------------------------------------------------------------------------------------------------
	bool IsLoaded()
	{
		return m_bLoaded && !m_bDeveloped;
	}

	//------------------------------------------------------------------------------------------------
	//! Has photos and is out of the camera: ready to file.
	bool IsExposed()
	{
		return m_iPhotoCount > 0 && !m_bLoaded;
	}

	//------------------------------------------------------------------------------------------------
	int GetFramesLeft()
	{
		return Math.Max(m_iCapacity - m_iPhotoCount, 0);
	}

	//------------------------------------------------------------------------------------------------
	int GetCapacity()
	{
		return m_iCapacity;
	}

	//------------------------------------------------------------------------------------------------
	int GetPhotographerId()
	{
		return m_iPhotographerId;
	}

	//------------------------------------------------------------------------------------------------
	string GetPhotographerName()
	{
		return m_sPhotographerName;
	}
}
