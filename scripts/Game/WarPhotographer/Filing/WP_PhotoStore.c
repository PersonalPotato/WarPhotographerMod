// War Photographer: server-side entry point of the Filing module.
// Owned by: Filing.
//
// Unfiled photos live on WP_FilmRollComponent items, so they drop with the photographer and can be carried home by
// someone else. Filed photos live in WP_GalleryManager, which writes them to JSON.
//
// Public API used by WP_PhotoService (Core): NextPhotoId, AddUnfiled. For the camera's reload: LoadFreshRoll,
// UnloadRoll (the roll's replicated loaded flag is the single source of truth for "the roll in the camera").
// For the press point and Loadout: GiveFreshRolls. Also kept from the prototype: FileAll, GetFiled, GetUnfiledCount.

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
		// The front page goes out from the server at round end; make sure it is listening wherever film exists.
		WP_FrontPageDesk.EnsureHooked();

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
	//! Server: put a freshly scored photo on the roll in the photographer's camera. roll, if given and usable, wins
	//! over the lookup. If no roll is loaded, a spare is loaded first. With no spare either, a roll is spawned when
	//! m_bSpawnRollWhenOutOfFilm is on; otherwise the photo is lost (the camera should have refused the shot).
	void AddUnfiled(int playerId, notnull WP_PhotoRecord record, WP_FilmRollComponent roll = null)
	{
		EnsureHooked();

		IEntity photographer = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		if (!roll || roll.IsFull() || !roll.IsLoaded())
			roll = WP_FilmRollComponent.FindLoadedRoll(photographer);

		if (!roll || roll.IsFull())
			roll = LoadFreshRoll(photographer);

		if (!roll && WP_Settings.Get().m_bSpawnRollWhenOutOfFilm)
		{
			GiveFreshRolls(photographer, 1);
			roll = LoadFreshRoll(photographer);
		}

		if (!roll || !roll.AddRecord(record))
		{
			WP_Log.Warning(string.Format("Photo #%1 by player %2 lost: no film loaded and no spare roll.", record.m_iPhotoId, playerId));
			return;
		}

		WP_Log.Debug(string.Format("Photo #%1 on roll (%2 of %3)", record.m_iPhotoId, roll.GetPhotoCount(), roll.GetCapacity()));
	}

	//------------------------------------------------------------------------------------------------
	//! Server: take the roll out of character's camera. It becomes an exposed roll in their inventory (or a fresh
	//! one again if nothing was shot on it). Returns the unloaded roll, or null if none was loaded.
	WP_FilmRollComponent UnloadRoll(IEntity character)
	{
		WP_FilmRollComponent loaded = WP_FilmRollComponent.FindLoadedRoll(character);
		if (loaded)
			loaded.SetLoaded(false);

		return loaded;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: unload the current roll (if any) and load a spare. For the camera's reload. Returns the newly
	//! loaded roll, or null if character has no spare (the old roll stays unloaded either way).
	WP_FilmRollComponent LoadFreshRoll(IEntity character)
	{
		UnloadRoll(character);

		array<WP_FilmRollComponent> rolls = {};
		WP_FilmRollComponent.FindRollsCarriedBy(character, rolls);
		foreach (WP_FilmRollComponent roll : rolls)
		{
			if (!roll.IsFresh())
				continue;

			roll.SetLoaded(true);
			return roll;
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: spawn count fresh rolls into character's inventory (at their feet if there is no room).
	//! Returns how many were spawned; outRolls, if given, receives them.
	int GiveFreshRolls(IEntity character, int count, array<WP_FilmRollComponent> outRolls = null)
	{
		if (!character || count <= 0)
			return 0;

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(character.FindComponent(InventoryStorageManagerComponent));
		int given;
		for (int i = 0; i < count; i++)
		{
			IEntity rollEntity = SpawnRollAt(character.GetOrigin() + "0 0.3 0");
			if (!rollEntity)
				break;

			if (!inventory || !inventory.TryInsertItem(rollEntity))
				WP_Log.Warning("No room for a fresh film roll; it was left at the player's feet.");

			if (outRolls)
				outRolls.Insert(WP_FilmRollComponent.FromEntity(rollEntity));

			given++;
		}

		return given;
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
	//! Server: a photographer died. Every roll with photos on it (the one in the camera too) leaves the body and lands on the ground as a pickup.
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

			roll.SetLoaded(false);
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
	//! Server: file every roll with photos that character carries, including a part-shot roll in their camera.
	//! filedById is who handed them in. Returns the filed records (empty if there was nothing to file).
	//! Fresh rolls are handed out separately (WP_PressPointComponent.FileFilm).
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
			roll.MarkDeveloped();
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
