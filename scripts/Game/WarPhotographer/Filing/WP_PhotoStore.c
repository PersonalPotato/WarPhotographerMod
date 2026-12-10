// War Photographer: server-side entry point of the Filing module.
// Owned by: Filing.
//
// Unfiled photos live on WP_FilmRollComponent items, so they drop with the photographer and can be carried home by
// someone else. Filed photos live in WP_GalleryManager, which writes them to JSON.
//
// Public API used by WP_PhotoService (Core): NextPhotoId, AddUnfiled. Also kept from the prototype: FileAll,
// GetFiled, GetUnfiledCount.

class WP_PhotoStore
{
	protected static ref WP_PhotoStore s_Instance;

	protected BaseWorld m_World;
	protected int m_iNextPhotoId = 1;
	protected SCR_BaseGameMode m_HookedGameMode;

	//------------------------------------------------------------------------------------------------
	static WP_PhotoStore Get()
	{
		BaseWorld world = GetGame().GetWorld();
		// Statics outlive a Workbench play session, so start fresh when the world changes.
		if (!s_Instance || s_Instance.m_World != world)
		{
			s_Instance = new WP_PhotoStore();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	static bool IsAuthority()
	{
		return !Replication.IsRunning() || Replication.IsServer();
	}

	//------------------------------------------------------------------------------------------------
	//! Server: listen for deaths so photographers drop their exposed rolls. Safe to call repeatedly.
	void EnsureHooked()
	{
		SCR_BaseGameMode gameMode = SCR_BaseGameMode.Cast(GetGame().GetGameMode());
		if (!gameMode || gameMode == m_HookedGameMode)
			return;

		gameMode.GetOnControllableDestroyed().Insert(OnControllableDestroyed);
		m_HookedGameMode = gameMode;
		WP_Log.Debug("Photo store hooked to game mode (roll drops on death).");
	}

	//------------------------------------------------------------------------------------------------
	int NextPhotoId()
	{
		return m_iNextPhotoId++;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: put a freshly scored photo on the photographer's roll.
	//! Uses, in order: the roll this photographer is already exposing, a fresh roll from their inventory, a new roll
	//! spawned into their inventory (or at their feet if it is full).
	void AddUnfiled(int playerId, notnull WP_PhotoRecord record)
	{
		EnsureHooked();

		IEntity photographer = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		WP_FilmRollComponent roll = FindRollToExpose(photographer, playerId);
		if (!roll)
			roll = SpawnRollFor(photographer);

		if (!roll || !roll.AddRecord(record))
		{
			WP_Log.Error(string.Format("Photo #%1 by player %2 lost: no film roll could take it.", record.m_iPhotoId, playerId));
			return;
		}

		WP_Log.Debug(string.Format("Photo #%1 on roll (%2 photos)", record.m_iPhotoId, roll.GetPhotoCount()));
	}

	//------------------------------------------------------------------------------------------------
	protected WP_FilmRollComponent FindRollToExpose(IEntity photographer, int playerId)
	{
		array<WP_FilmRollComponent> rolls = {};
		WP_FilmRollComponent.FindRollsCarriedBy(photographer, rolls);

		WP_FilmRollComponent fresh;
		foreach (WP_FilmRollComponent roll : rolls)
		{
			if (roll.GetPhotographerId() == playerId && !roll.IsFull())
				return roll;

			if (!fresh && roll.IsFresh())
				fresh = roll;
		}

		return fresh;
	}

	//------------------------------------------------------------------------------------------------
	protected WP_FilmRollComponent SpawnRollFor(IEntity photographer)
	{
		if (!photographer)
			return null;

		IEntity rollEntity = SpawnRollAt(photographer.GetOrigin() + "0 0.3 0");
		if (!rollEntity)
			return null;

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(photographer.FindComponent(InventoryStorageManagerComponent));
		if (!inventory || !inventory.TryInsertItem(rollEntity))
			WP_Log.Warning("No room for a new film roll; it was left at the photographer's feet.");

		return WP_FilmRollComponent.FromEntity(rollEntity);
	}

	//------------------------------------------------------------------------------------------------
	protected IEntity SpawnRollAt(vector position)
	{
		Resource resource = Resource.Load(WP_FilmRollComponent.DEFAULT_PREFAB);
		if (!resource || !resource.IsValid())
		{
			WP_Log.Error("Film roll prefab not found: " + WP_FilmRollComponent.DEFAULT_PREFAB);
			return null;
		}

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		params.Transform[3] = position;
		return GetGame().SpawnEntityPrefab(resource, GetGame().GetWorld(), params);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: a photographer died. Every roll with photos on it leaves the body and lands on the ground as a pickup.
	protected void OnControllableDestroyed(notnull SCR_InstigatorContextData data)
	{
		if (!WP_Settings.Get().m_bDropRollsOnDeath)
			return;

		IEntity victim = data.GetVictimEntity();
		if (!victim)
			return;

		array<WP_FilmRollComponent> rolls = {};
		WP_FilmRollComponent.FindRollsCarriedBy(victim, rolls);
		if (rolls.IsEmpty())
			return;

		SCR_InventoryStorageManagerComponent inventory = SCR_InventoryStorageManagerComponent.Cast(victim.FindComponent(SCR_InventoryStorageManagerComponent));
		foreach (WP_FilmRollComponent roll : rolls)
		{
			if (!roll.HasPhotos())
				continue;

			IEntity rollEntity = roll.GetOwner();
			if (inventory && inventory.TryRemoveItemFromInventory(rollEntity))
			{
				WP_Log.Info(string.Format("Roll of %1 photos by %2 dropped at %3", roll.GetPhotoCount(), roll.GetPhotographerName(), victim.GetOrigin()));
				continue;
			}

			// Inventory refused (e.g. locked on a dead body): spawn a new roll beside the body and move the photos.
			IEntity dropped = SpawnRollAt(victim.GetOrigin() + "0 0.3 0");
			WP_FilmRollComponent droppedRoll = WP_FilmRollComponent.FromEntity(dropped);
			if (!droppedRoll)
				continue;

			droppedRoll.AdoptFrom(roll);
			DeleteRoll(inventory, rollEntity);
			WP_Log.Info(string.Format("Roll of %1 photos by %2 respawned beside the body at %3", droppedRoll.GetPhotoCount(), droppedRoll.GetPhotographerName(), victim.GetOrigin()));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Server: file every roll with photos that character carries. filedById is who handed them in.
	//! Returns the filed records (empty if there was nothing to file).
	array<ref WP_PhotoRecord> FileRollsCarriedBy(IEntity character, int filedById)
	{
		array<ref WP_PhotoRecord> filed = {};
		if (!character)
			return filed;

		array<WP_FilmRollComponent> rolls = {};
		WP_FilmRollComponent.FindRollsCarriedBy(character, rolls);

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(character.FindComponent(InventoryStorageManagerComponent));
		foreach (WP_FilmRollComponent roll : rolls)
		{
			if (!roll.HasPhotos())
				continue;

			roll.TakeRecords(filed);
			DeleteRoll(inventory, roll.GetOwner());
		}

		if (!filed.IsEmpty())
			WP_GalleryManager.Get().AddFiled(filed, filedById);

		return filed;
	}

	//------------------------------------------------------------------------------------------------
	//! A developed roll is used up: remove it from the world.
	protected void DeleteRoll(InventoryStorageManagerComponent inventory, IEntity rollEntity)
	{
		if (!rollEntity)
			return;

		if (inventory && inventory.TryDeleteItem(rollEntity))
			return;

		RplComponent.DeleteRplEntity(rollEntity, false);
	}

	//------------------------------------------------------------------------------------------------
	//! Debug / prototype: file whatever the player is carrying without a press point. Returns how many were filed.
	int FileAll(int playerId)
	{
		IEntity character = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		return FileRollsCarriedBy(character, playerId).Count();
	}

	//------------------------------------------------------------------------------------------------
	//! Unfiled photos by this photographer, wherever their rolls are.
	int GetUnfiledCount(int playerId)
	{
		int count;
		foreach (WP_FilmRollComponent roll : WP_FilmRollComponent.GetAll())
		{
			if (roll && roll.GetPhotographerId() == playerId)
				count += roll.GetPhotoCount();
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	array<ref WP_PhotoRecord> GetFiled()
	{
		return WP_GalleryManager.Get().GetPhotos();
	}
}
