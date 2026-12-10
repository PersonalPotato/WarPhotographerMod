// War Photographer: a roll of film as an inventory item (plan: WP_FilmRollComponent).
// Owned by: Filing.
//
// The roll holds the unfiled WP_PhotoRecords of one photographer. Because the records live on an item, they move
// with it: a photographer who dies drops the roll (see WP_PhotoStore.OnControllableDestroyed), anyone can pick it
// up, and whoever carries it to a press point files it under the original photographer's name.
//
// Records are server-only. Clients only see the replicated photo count and the photographer's name, which is
// enough for the filing action to know whether there is anything to file.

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
	//! Server: put a photo on the roll. The first photo claims the roll for its photographer.
	bool AddRecord(notnull WP_PhotoRecord record)
	{
		if (IsFull())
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
	//! A roll nobody has shot on yet.
	bool IsFresh()
	{
		return m_iPhotographerId == 0 && m_iPhotoCount == 0;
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
