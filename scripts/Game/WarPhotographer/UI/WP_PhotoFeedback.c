// War Photographer: client-side feedback after the shutter fires.
// Owned by: UI. Prototype readout through the stock hint box; the UI thread replaces it with the viewfinder overlay,
// frame counter and, later, the filing breakdown and front page.

class WP_PhotoFeedback
{
	//------------------------------------------------------------------------------------------------
	static void ShowShutterResult(WP_EShutterResult result, int framesLeft, string breakdown)
	{
		if (result != WP_EShutterResult.OK)
		{
			SCR_HintManagerComponent.ShowCustomHint(GetRefusalText(result), "Camera", 3);
			return;
		}

		string text = string.Format("Frames left: %1", framesLeft);
		if (!breakdown.IsEmpty())
			text = string.Format("%1\n%2", breakdown, text);

		SCR_HintManagerComponent.ShowCustomHint(text, "Click", 5);
	}

	//------------------------------------------------------------------------------------------------
	protected static string GetRefusalText(WP_EShutterResult result)
	{
		switch (result)
		{
			case WP_EShutterResult.NO_FRAMES_LEFT: return "Out of film. Load a new roll.";
			case WP_EShutterResult.RATE_LIMITED: return "Film is still advancing.";
			case WP_EShutterResult.NOT_HOLDING_CAMERA: return "You need the camera in your hands.";
		}

		return string.Format("Shot failed (%1).", typename.EnumToString(WP_EShutterResult, result));
	}
}
