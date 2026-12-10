// War Photographer: put on a character prefab to make it a press photographer (plan: "Embedded press").
// Owned by: Loadout.
//
// Runs on the server shortly after the character spawns, whether it came from the deploy menu, Game Master or a
// world placement. WP_PressPlayerLoadout.OnLoadoutSpawned also calls ApplyKit straight away; the kit is only handed
// out once per character either way.

[ComponentEditorProps(category: "GameScripted/WarPhotographer", description: "Makes the character an unarmed press photographer")]
class WP_PressKitComponentClass : ScriptComponentClass
{
}

class WP_PressKitComponent : ScriptComponent
{
	[Attribute(defvalue: "-1", desc: "Fresh film rolls to hand out. -1 uses WP_Settings.m_iPressStartRolls", params: "-1 12 1", category: "WarPhotographer")]
	protected int m_iStartRolls;

	[Attribute(defvalue: "500", desc: "Delay after spawn before the kit is applied, in ms, so the inherited inventory has spawned first", params: "0 5000 50", category: "WarPhotographer")]
	protected int m_iApplyDelayMs;

	protected bool m_bApplied;

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		if (SCR_Global.IsEditMode() || !WP_PressKit.IsAuthority())
			return;

		GetGame().GetCallqueue().CallLater(ApplyKit, m_iApplyDelayMs);
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		GetGame().GetCallqueue().Remove(ApplyKit);
		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: strip weapons and hand out the camera and rolls, once.
	void ApplyKit()
	{
		if (m_bApplied || !WP_PressKit.IsAuthority())
			return;

		m_bApplied = true;
		GetGame().GetCallqueue().Remove(ApplyKit);

		int rolls = m_iStartRolls;
		if (rolls < 0)
			rolls = WP_Settings.Get().m_iPressStartRolls;

		WP_PressKit.Apply(GetOwner(), rolls);
	}

	//------------------------------------------------------------------------------------------------
	bool IsApplied()
	{
		return m_bApplied;
	}

	//------------------------------------------------------------------------------------------------
	static WP_PressKitComponent FromEntity(IEntity entity)
	{
		if (!entity)
			return null;

		return WP_PressKitComponent.Cast(entity.FindComponent(WP_PressKitComponent));
	}
}
