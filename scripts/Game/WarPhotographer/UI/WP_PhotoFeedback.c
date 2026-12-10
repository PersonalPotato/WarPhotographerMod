// War Photographer: client-side feedback after the shutter fires.
// Owned by: UI. Called by Network (SCR_PlayerController.WP_SendShutterResult) on the photographer's client.
//
// The frame count and refusals go to the viewfinder when it is up; the hint box is only a fallback for when the
// camera was lowered before the answer came back, and for the prototype score breakdown
// (WP_Settings.m_bShowScoreOnShutter; on film you would not see a result until filing).

class WP_PhotoFeedback
{
	//------------------------------------------------------------------------------------------------
	static void ShowShutterResult(WP_EShutterResult result, int framesLeft, string breakdown)
	{
		if (result != WP_EShutterResult.OK)
		{
			if (WP_Viewfinder.IsShown())
				WP_Viewfinder.ShowMessage(GetRefusalShortText(result), true);
			else
				SCR_HintManagerComponent.ShowCustomHint(GetRefusalText(result), "Camera", 3);

			return;
		}

		WP_Viewfinder.SetFramesLeft(framesLeft);

		if (framesLeft == 0 && WP_Viewfinder.IsShown())
			WP_Viewfinder.ShowMessage("LAST FRAME", false);

		if (!breakdown.IsEmpty())
			SCR_HintManagerComponent.ShowCustomHint(string.Format("%1\nFrames left: %2", breakdown, framesLeft), "Click", 5);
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

	//------------------------------------------------------------------------------------------------
	//! Viewfinder wording: short capitals, like the warning lights of a real camera.
	protected static string GetRefusalShortText(WP_EShutterResult result)
	{
		switch (result)
		{
			case WP_EShutterResult.NO_FRAMES_LEFT: return "OUT OF FILM";
			case WP_EShutterResult.RATE_LIMITED: return "ADVANCE FILM";
			case WP_EShutterResult.NOT_HOLDING_CAMERA: return "NO CAMERA";
		}

		return "SHOT FAILED";
	}
}
