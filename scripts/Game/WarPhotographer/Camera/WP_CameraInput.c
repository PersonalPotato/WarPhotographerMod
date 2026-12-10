// War Photographer: left mouse on the camera.
// Owned by: Camera.
//
// In the base game, left mouse with a gadget in hand is "GadgetCancel" and puts the gadget away. For the camera,
// left mouse raises it to the eye, and once raised it is the shutter release. B still puts it away.

modded class SCR_GadgetManagerComponent
{
	override void RemoveHeldGadget()
	{
		// Only the GadgetCancel input is redirected; every other caller (death, weapon switch, ...) still puts it away.
		WP_CameraComponent camera = WP_CameraComponent.Cast(GetHeldGadgetComponent());
		if (camera && camera.IsLocalPlayerCamera() && GetGame().GetInputManager().GetActionTriggered("GadgetCancel"))
		{
			if (camera.IsRaised())
				camera.PressShutter();
			else
				SetGadgetADS(true);

			return;
		}

		super.RemoveHeldGadget();
	}
}
