// War Photographer: "Review contact sheet" user action on a press point. Reopens the player's contact sheet so they
// can look over everything they have filed this round and change their selects.
// Owned by: Filing.

class WP_ReviewContactSheetAction : ScriptedUserAction
{
	//------------------------------------------------------------------------------------------------
	override bool CanBeShownScript(IEntity user)
	{
		return WP_PressPointComponent.Cast(GetOwner().FindComponent(WP_PressPointComponent)) != null;
	}

	//------------------------------------------------------------------------------------------------
	override bool CanBePerformedScript(IEntity user)
	{
		if (WP_ContactSheetUI.IsOpen())
		{
			SetCannotPerformReason("Already open");
			return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		// Runs on the server and is broadcast to clients; only the server builds and sends the sheet.
		if (!WP_PhotoStore.IsAuthority())
			return;

		int playerId = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(pUserEntity);
		if (playerId > 0)
			WP_PictureDesk.Get().SendSheet(playerId);
	}
}
