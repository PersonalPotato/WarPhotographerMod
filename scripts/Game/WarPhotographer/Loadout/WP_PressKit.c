// War Photographer: what a press photographer carries, and the helpers that hand it out.
// Owned by: Loadout.
//
// The press character prefabs (Prefabs/Characters/WarPhotographer/WP_Character_Press_*.et) inherit a vanilla
// rifleman for the uniform, swap the vest for the press vest and clear the rifle slot. Because the rifleman's
// inherited inventory (magazines, grenades) can't be removed cleanly from a child prefab, WP_PressKitComponent
// calls Apply() on the server after spawn to strip anything that is a weapon or ammunition and hand out the camera
// and fresh rolls.

class WP_PressKit
{
	static const ResourceName CAMERA_PREFAB = "{3E76772B9F838D99}Prefabs/Items/WarPhotographer/WP_Camera_SLR.et";
	static const ResourceName VEST_PREFAB = "{19F845AA948CAD65}Prefabs/Characters/WarPhotographer/WP_PressVest.et";
	static const ResourceName ARSENAL_CATALOG = "{ABD89D4A45182EA7}Configs/WarPhotographer/WP_PressItems.conf";

	//! Spare lenses in the kit; the camera comes with the 50 on.
	static const ref array<WP_ELens> SPARE_LENSES = {WP_ELens.WIDE_28, WP_ELens.TELE_200};

	//! Name shown in the deploy menu.
	static const string LOADOUT_NAME = "Press Photographer";

	//------------------------------------------------------------------------------------------------
	//! Press character prefab for a faction, or empty if that faction has no press role yet.
	static ResourceName GetCharacterPrefab(FactionKey factionKey)
	{
		switch (factionKey)
		{
			case "US":
				return "{433317C095054D6A}Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et";
			case "USSR":
				return "{D12467644ED2C82E}Prefabs/Characters/WarPhotographer/WP_Character_Press_USSR.et";
		}

		return ResourceName.Empty;
	}

	//------------------------------------------------------------------------------------------------
	static bool IsAuthority()
	{
		return !Replication.IsRunning() || Replication.IsServer();
	}

	//------------------------------------------------------------------------------------------------
	//! Server: make character an unarmed photographer. Strips weapons and ammunition, makes sure there is a camera,
	//! and adds freshRolls fresh film rolls. Safe to call more than once with freshRolls 0.
	static void Apply(IEntity character, int freshRolls)
	{
		if (!character || !IsAuthority())
			return;

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(character.FindComponent(InventoryStorageManagerComponent));
		if (!inventory)
		{
			WP_Log.Warning("Press kit: character has no inventory");
			return;
		}

		int removed = StripWeapons(inventory);

		// The binoculars key raises the first binocular-type gadget, and the base soldiers carry real binoculars in
		// the gadget slot. Take them away so the key raises the camera, and the camera gets the free slot.
		removed += StripBinoculars(inventory);

		if (!HasCamera(inventory))
		{
			if (!inventory.TrySpawnPrefabToStorage(CAMERA_PREFAB))
				WP_Log.Warning("Press kit: no room for the camera");
		}

		int added;
		for (int i = 0; i < freshRolls; i++)
		{
			if (inventory.TrySpawnPrefabToStorage(WP_FilmRollComponent.DEFAULT_PREFAB))
				added++;
		}

		if (added < freshRolls)
			WP_Log.Warning(string.Format("Press kit: only %1 of %2 film rolls fit", added, freshRolls));

		// spare lenses (the 50 is on the camera): only when the kit has none yet, so calling again adds nothing
		array<WP_LensItemComponent> spares = {};
		WP_LensItemComponent.FindCarriedBy(character, spares);
		if (spares.IsEmpty())
		{
			foreach (WP_ELens lens : SPARE_LENSES)
			{
				if (!inventory.TrySpawnPrefabToStorage(WP_LensItemComponent.GetPrefab(lens)))
					WP_Log.Warning(string.Format("Press kit: no room for the %1 lens", WP_LensData.GetName(lens)));
			}
		}

		WP_Log.Debug(string.Format("Press kit applied: removed %1 weapon items, added %2 rolls", removed, added));
	}

	//------------------------------------------------------------------------------------------------
	//! Delete every weapon, grenade and magazine in the inventory, including the weapon slots.
	//! \return number of items deleted
	static int StripWeapons(notnull InventoryStorageManagerComponent inventory)
	{
		array<IEntity> items = {};
		inventory.GetItems(items);

		array<IEntity> toDelete = {};
		foreach (IEntity item : items)
		{
			if (item && IsWeaponItem(item))
				toDelete.Insert(item);
		}

		int removed;
		foreach (IEntity doomed : toDelete)
		{
			// A magazine inside a rifle we already deleted is gone by now.
			if (!doomed)
				continue;

			if (!inventory.TryDeleteItem(doomed))
				SCR_EntityHelper.DeleteEntityAndChildren(doomed);

			removed++;
		}

		return removed;
	}

	//------------------------------------------------------------------------------------------------
	//! Delete binoculars that are not a press camera. \return number of items deleted
	static int StripBinoculars(notnull InventoryStorageManagerComponent inventory)
	{
		array<IEntity> items = {};
		inventory.GetItems(items);

		int removed;
		foreach (IEntity item : items)
		{
			if (!item || !item.FindComponent(SCR_BinocularsComponent) || item.FindComponent(WP_CameraComponent))
				continue;

			if (!inventory.TryDeleteItem(item))
				SCR_EntityHelper.DeleteEntityAndChildren(item);

			removed++;
		}

		return removed;
	}

	//------------------------------------------------------------------------------------------------
	//! Guns, launchers, grenades and magazines. The camera (a sidearm) is kept.
	static bool IsWeaponItem(notnull IEntity item)
	{
		// The camera is built on a pistol, so it has a weapon component; it is not a weapon.
		if (item.FindComponent(WP_CameraComponent))
			return false;

		return item.FindComponent(BaseWeaponComponent) != null || item.FindComponent(BaseMagazineComponent) != null;
	}

	//------------------------------------------------------------------------------------------------
	static bool HasCamera(notnull InventoryStorageManagerComponent inventory)
	{
		array<IEntity> items = {};
		inventory.GetItems(items);
		foreach (IEntity item : items)
		{
			if (item && item.FindComponent(WP_CameraComponent))
				return true;
		}

		return false;
	}
}
