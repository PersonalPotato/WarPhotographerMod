// War Photographer: keeps the raised camera's view at the mounted lens's true field of view.
// Owned by: Camera.
//
// Two vanilla behaviours narrow an aimed view, which is right for gun sights but wrong for a camera lens:
//  * Focus mode: while aiming, the player camera blends half way towards its focus FOV (28 degrees tall). Anything
//    wider is pulled in, so the 28mm lens (46.4 degrees tall on a 35mm frame) came out 37.2 degrees tall.
//  * The aim-down-sights camera clamps the sights' FOV to the player's first-person FOV setting.
// While the WP camera is the current weapon, focus mode is held at zero and the clamp allows the lens's FOV.

//------------------------------------------------------------------------------------------------
//! The WP camera the character is holding as its current weapon, or null.
WP_CameraComponent WP_GetHeldCamera(IEntity character)
{
	if (!character)
		return null;

	BaseWeaponManagerComponent weapons = BaseWeaponManagerComponent.Cast(character.FindComponent(BaseWeaponManagerComponent));
	if (!weapons)
		return null;

	BaseWeaponComponent weapon = weapons.GetCurrentWeapon();
	if (!weapon)
		return null;

	return WP_CameraComponent.Cast(weapon.GetOwner().FindComponent(WP_CameraComponent));
}

modded class CharacterCameraADS
{
	//------------------------------------------------------------------------------------------------
	override float GetBaseFOV()
	{
		float baseFov = super.GetBaseFOV();
		WP_CameraComponent camera = WP_GetHeldCamera(m_OwnerCharacter);
		if (!camera)
			return baseFov;

		return Math.Max(baseFov, camera.GetLensFov());
	}

}

modded class SCR_CharacterCameraHandlerComponent
{
	//------------------------------------------------------------------------------------------------
	override void OnBeforeCameraUpdate(float pDt, bool pIsKeyframe)
	{
		super.OnBeforeCameraUpdate(pDt, pIsKeyframe);

		if (!WP_GetHeldCamera(GetOwner()))
			return;

		// A lens has one field of view: no focus zoom
		m_fFocusValue = 0;
		m_fFocusTargetValue = 0;
		m_bDoInterpolateFocus = false;
		SetFocusMode(0);
	}
}
