// War Photographer: the camera's sight picture takes the field of view of the mounted lens.
// Owned by: Camera. Set as SightsFOVInfo on the camera prefab's SightsComponent.

[BaseContainerProps()]
class WP_LensFOVInfo : ScriptedSightsFOVInfo
{
	protected WP_CameraComponent m_Camera;

	//------------------------------------------------------------------------------------------------
	override protected void OnInit(IEntity owner, BaseSightsComponent sights)
	{
		if (owner)
			m_Camera = WP_CameraComponent.Cast(owner.FindComponent(WP_CameraComponent));
	}

	//------------------------------------------------------------------------------------------------
	override protected float GetCurrentFOV()
	{
		if (!m_Camera)
			return 0;

		return m_Camera.GetLensFov();
	}
}
