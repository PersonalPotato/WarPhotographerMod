// War Photographer: "File film" user action on a press point.
// Owned by: Filing.
//
// Set Duration on the action in the prefab (plan: about 10 seconds, hold to file). The action can be interrupted by
// letting go, which files nothing. On completion the server files every roll with photos that the user carries,
// whoever shot them.

class WP_FileFilmAction : ScriptedUserAction
{
	//------------------------------------------------------------------------------------------------
	protected int CountCarriedPhotos(IEntity user)
	{
		array<WP_FilmRollComponent> rolls = {};
		WP_FilmRollComponent.FindRollsCarriedBy(user, rolls);

		int count;
		foreach (WP_FilmRollComponent roll : rolls)
		{
			count += roll.GetPhotoCount();
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	override bool CanBeShownScript(IEntity user)
	{
		return WP_PressPointComponent.Cast(GetOwner().FindComponent(WP_PressPointComponent)) != null;
	}

	//------------------------------------------------------------------------------------------------
	override bool CanBePerformedScript(IEntity user)
	{
		if (CountCarriedPhotos(user) <= 0)
		{
			SetCannotPerformReason("No exposed film");
			return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	override bool GetActionNameScript(out string outName)
	{
		IEntity user = SCR_PlayerController.GetLocalControlledEntity();
		int count = CountCarriedPhotos(user);
		if (count > 0)
			outName = string.Format("File film (%1 photos)", count);
		else
			outName = "File film";

		return true;
	}

	//------------------------------------------------------------------------------------------------
	override void PerformAction(IEntity pOwnerEntity, IEntity pUserEntity)
	{
		// Runs on the server and is broadcast to clients; only the server files.
		if (!WP_PhotoStore.IsAuthority())
			return;

		WP_PressPointComponent pressPoint = WP_PressPointComponent.Cast(pOwnerEntity.FindComponent(WP_PressPointComponent));
		if (pressPoint)
			pressPoint.FileFilm(pUserEntity);
	}
}
