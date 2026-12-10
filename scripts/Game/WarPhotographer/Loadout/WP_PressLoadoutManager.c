// War Photographer: adds the press loadouts to whatever loadout manager the world uses (Conflict, Game Master,
// scenario worlds), and enforces the press slot limit on the server.
// Owned by: Loadout. Thin modded class on purpose: it only appends entries and filters one request.
//
// Loadouts are replicated by index, so the press entries must be appended in the same order on server and clients.
// They are: the constructor runs on every machine from the same world data and appends in faction order.

modded class SCR_LoadoutManager
{
	//------------------------------------------------------------------------------------------------
	void SCR_LoadoutManager(IEntitySource src, IEntity parent)
	{
		if (SCR_Global.IsEditMode())
			return;

		WP_AddPressLoadouts();
	}

	//------------------------------------------------------------------------------------------------
	//! For every faction that already has loadouts in this manager and has a press prefab, append a press loadout.
	protected void WP_AddPressLoadouts()
	{
		if (!m_aPlayerLoadouts)
			return;

		// Factions with loadouts here, in first-seen order, and factions that already have a press loadout.
		array<FactionKey> factionKeys = {};
		array<FactionKey> alreadyHasPress = {};
		foreach (SCR_BasePlayerLoadout loadout : m_aPlayerLoadouts)
		{
			SCR_FactionPlayerLoadout factionLoadout = SCR_FactionPlayerLoadout.Cast(loadout);
			if (!factionLoadout)
				continue;

			FactionKey key = factionLoadout.GetFactionKey();
			if (!factionKeys.Contains(key))
				factionKeys.Insert(key);

			// Placed by hand in the world: leave that faction alone.
			if (WP_PressPlayerLoadout.Cast(factionLoadout) || factionLoadout.GetDefaultLoadoutResource() == WP_PressKit.GetCharacterPrefab(key))
				alreadyHasPress.Insert(key);
		}

		foreach (FactionKey factionKey : factionKeys)
		{
			if (alreadyHasPress.Contains(factionKey))
				continue;

			ResourceName prefab = WP_PressKit.GetCharacterPrefab(factionKey);
			if (prefab.IsEmpty())
				continue;

			m_aPlayerLoadouts.Insert(WP_PressPlayerLoadout.Create(factionKey, prefab));
			WP_Log.Debug(string.Format("Added press loadout for faction %1", factionKey));
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Server: refuse the press loadout when the faction's press slots are full.
	override bool CanAssignLoadout_S(SCR_PlayerLoadoutComponent playerLoadoutComponent, SCR_BasePlayerLoadout loadout)
	{
		if (!super.CanAssignLoadout_S(playerLoadoutComponent, loadout))
			return false;

		WP_PressPlayerLoadout press = WP_PressPlayerLoadout.Cast(loadout);
		if (!press)
			return true;

		// Keeping the loadout you already have never needs a new slot.
		if (playerLoadoutComponent && playerLoadoutComponent.GetLoadout() == loadout)
			return true;

		return press.HasFreeSlot();
	}

	//------------------------------------------------------------------------------------------------
	//! When the faction uses group roles, the deploy menu only lists loadouts in the player's group role. The press
	//! role sits outside groups, so add it to every group's list.
	override int GetPlayerLoadoutsByGroup(notnull SCR_AIGroup group, notnull Faction faction, out notnull array<ref SCR_BasePlayerLoadout> outLoadouts)
	{
		int count = super.GetPlayerLoadoutsByGroup(group, faction, outLoadouts);
		if (!m_aPlayerLoadouts)
			return count;

		FactionKey key = faction.GetFactionKey();
		foreach (SCR_BasePlayerLoadout loadout : m_aPlayerLoadouts)
		{
			WP_PressPlayerLoadout press = WP_PressPlayerLoadout.Cast(loadout);
			if (!press || press.GetFactionKey() != key || outLoadouts.Contains(press))
				continue;

			outLoadouts.Insert(press);
			count++;
		}

		return count;
	}
}
