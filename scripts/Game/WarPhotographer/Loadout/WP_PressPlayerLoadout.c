// War Photographer: the "Press Photographer" entry in the deploy menu, one per faction.
// Owned by: Loadout.
//
// Added to the world's loadout manager at load time (see WP_PressLoadoutManager.c), so no world or config file has
// to be edited. Limits how many players can take it: one slot per WP_Settings.m_iPlayersPerPressSlot players on the
// faction, at least one, at most WP_Settings.m_iMaxPressSlotsPerFaction.

[BaseContainerProps(configRoot: true), BaseContainerCustomTitleField("m_sLoadoutName")]
class WP_PressPlayerLoadout : SCR_FactionPlayerLoadout
{
	//------------------------------------------------------------------------------------------------
	static WP_PressPlayerLoadout Create(FactionKey factionKey, ResourceName characterPrefab)
	{
		WP_PressPlayerLoadout loadout = new WP_PressPlayerLoadout();
		loadout.m_sLoadoutName = WP_PressKit.LOADOUT_NAME;
		loadout.m_sLoadoutResource = characterPrefab;
		loadout.m_sAffiliatedFaction = factionKey;
		return loadout;
	}

	//------------------------------------------------------------------------------------------------
	override void OnLoadoutSpawned(GenericEntity pOwner, int playerId)
	{
		super.OnLoadoutSpawned(pOwner, playerId);

		// The component also applies the kit on its own after a short delay; doing it here makes a deploy-menu spawn
		// immediate. ApplyKit only runs once.
		WP_PressKitComponent kit = WP_PressKitComponent.FromEntity(pOwner);
		if (kit)
			kit.ApplyKit();
		else
			WP_PressKit.Apply(pOwner, WP_Settings.Get().m_iPressStartRolls);
	}

	//------------------------------------------------------------------------------------------------
	//! Greys the entry out in the deploy menu when the faction's press slots are taken.
	override bool IsLoadoutAvailableClient()
	{
		SCR_LoadoutManager manager = GetGame().GetLoadoutManager();
		if (manager && manager.GetLocalPlayerLoadout() == this)
			return true;

		return HasFreeSlot();
	}

	//------------------------------------------------------------------------------------------------
	//! True while fewer players use this loadout than the faction's slot count allows.
	bool HasFreeSlot()
	{
		return GetUsedSlots() < GetSlotCount();
	}

	//------------------------------------------------------------------------------------------------
	int GetUsedSlots()
	{
		SCR_LoadoutManager manager = GetGame().GetLoadoutManager();
		if (!manager)
			return 0;

		return manager.GetLoadoutPlayerCount(this);
	}

	//------------------------------------------------------------------------------------------------
	//! Press slots this faction has right now.
	int GetSlotCount()
	{
		WP_Settings settings = WP_Settings.Get();
		int perSlot = settings.m_iPlayersPerPressSlot;
		int cap = settings.m_iMaxPressSlotsPerFaction;

		if (perSlot <= 0)
		{
			if (cap > 0)
				return cap;

			return int.MAX;
		}

		int players;
		FactionManager factionManager = GetGame().GetFactionManager();
		if (factionManager)
			players = SCR_FactionManager.SGetFactionPlayerCount(factionManager.GetFactionByKey(m_sAffiliatedFaction));

		// Round up: 1 to 10 players is one slot, 11 to 20 is two.
		int slots = (players + perSlot - 1) / perSlot;
		if (slots < 1)
			slots = 1;

		if (cap > 0)
			slots = Math.Min(slots, cap);

		return slots;
	}
}
