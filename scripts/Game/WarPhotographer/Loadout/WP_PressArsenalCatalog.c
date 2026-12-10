// War Photographer: puts the press vest, camera and film rolls into faction arsenals.
// Owned by: Loadout. Thin modded class on purpose: it only adds one catalog before the faction merges its catalogs.
//
// Factions merge every ITEM catalog in m_aEntityCatalogs into one on Init, and arsenals read that merged catalog.
// Adding our catalog here means no vanilla catalog file has to be overridden, so other gear mods keep working.

modded class SCR_Faction
{
	//------------------------------------------------------------------------------------------------
	override void Init(IEntity owner)
	{
		if (!SCR_Global.IsEditMode() && m_aEntityCatalogs && WP_Settings.Get().m_aPressArsenalFactions.Contains(GetFactionKey()))
		{
			SCR_EntityCatalog pressItems = WP_LoadPressItemCatalog();
			if (pressItems)
				m_aEntityCatalogs.Insert(pressItems);
		}

		super.Init(owner);
	}

	//------------------------------------------------------------------------------------------------
	//! A new instance per faction, because merging empties the catalog that was merged in.
	protected SCR_EntityCatalog WP_LoadPressItemCatalog()
	{
		Resource resource = BaseContainerTools.LoadContainer(WP_PressKit.ARSENAL_CATALOG);
		if (!resource || !resource.IsValid())
		{
			WP_Log.Error("Could not load press arsenal catalog " + WP_PressKit.ARSENAL_CATALOG);
			return null;
		}

		return SCR_EntityCatalog.Cast(BaseContainerTools.CreateInstanceFromContainer(resource.GetResource().ToBaseContainer()));
	}
}
