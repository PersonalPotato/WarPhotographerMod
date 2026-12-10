// War Photographer: game hooks that feed WP_EventBuffer.
// Owned by: Snapshot.

//------------------------------------------------------------------------------------------------
modded class SCR_BaseGameMode
{
	override void OnGameStart()
	{
		super.OnGameStart();

		// Hook at game start so shots from every character spawned later are seen, not only after a camera exists.
		if (WP_EventBuffer.IsAuthority())
			WP_EventBuffer.EnsureHooked();
	}
}

//------------------------------------------------------------------------------------------------
modded class SCR_CharacterDamageManagerComponent
{
	override protected void OnDamage(notnull BaseDamageContext damageContext)
	{
		super.OnDamage(damageContext);
		WP_EventBuffer.Get().OnDamageTaken(GetOwner(), damageContext);
	}
}

//------------------------------------------------------------------------------------------------
modded class SCR_VehicleDamageManagerComponent
{
	override protected void OnDamage(notnull BaseDamageContext damageContext)
	{
		super.OnDamage(damageContext);
		WP_EventBuffer.Get().OnDamageTaken(GetOwner(), damageContext);
	}
}

//------------------------------------------------------------------------------------------------
modded class SCR_CharacterControllerComponent
{
	override void OnInit(IEntity owner)
	{
		super.OnInit(owner);

		// Every character, AI or player, however it was spawned: listen for its shots.
		if (WP_EventBuffer.IsAuthority())
			WP_EventBuffer.Get().WatchShots(owner);
	}
}
