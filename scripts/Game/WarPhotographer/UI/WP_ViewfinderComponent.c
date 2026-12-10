// War Photographer: UI entry point that rides on the camera prefab.
// Owned by: UI.
//
// UI code may not use modded classes, and the camera component raises events through static invokers rather than
// calling UI directly, so something on the client has to subscribe. This component sits on WP_Camera_SLR.et; the
// first camera that initialises on a machine with a screen hooks the viewfinder and the front page. Every later camera
// finds them already hooked and does nothing.

[ComponentEditorProps(category: "GameScripted/WarPhotographer", description: "Hooks the War Photographer viewfinder and front page on clients")]
class WP_ViewfinderComponentClass : ScriptComponentClass
{
}

class WP_ViewfinderComponent : ScriptComponent
{
	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		// Dedicated servers have no screen. The front page still needs the authority hook on a listen host,
		// which is a non-console app, so one check covers both.
		if (System.IsConsoleApp())
			return;

		WP_Viewfinder.EnsureHooked();
		WP_FrontPageUI.EnsureHooked();
	}
}
