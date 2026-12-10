// War Photographer: checks for the exposure modes, the mode button and the autofocus frame test. Diag builds only;
// WP_SelfTest runs them.
// Owned by: Camera.

#ifdef ENABLE_DIAG
class WP_ExposureTests
{
	protected int m_iFailures;

	//------------------------------------------------------------------------------------------------
	//! Run every check. Returns the number of failures.
	static int Run()
	{
		WP_ExposureTests tests = new WP_ExposureTests();
		tests.TestModeCycle();
		tests.TestAperturePriority();
		tests.TestSelection();
		tests.TestServerModeCheck();
		tests.TestFrameCheck();
		tests.TestPortrait();
		tests.TestLookBrightness();
		return tests.m_iFailures;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS exposure: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL exposure: " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The exposure look goes through the ColorsEffect Brightness (not the camera EV, which also lit the UI):
	//! neutral when correctly exposed, brighter over, darker under, and never negative as a multiplier.
	protected void TestLookBrightness()
	{
		Check(WP_Settings.Get().m_bLookExposureInPostProcess, "photo look: exposure shift goes through the post-process pass, not the camera EV");

		WP_PhotoLookParams look = new WP_PhotoLookParams();
		float neutral = WP_PhotoLookParams.GetNeutralBrightness();
		look.m_fEvShift = 0;
		Check(Math.AbsFloat(look.GetBrightness() - neutral) < 0.001, string.Format("photo look: correct exposure leaves brightness at %1 (got %2)", neutral, look.GetBrightness()));

		look.m_fEvShift = 2;
		float over = look.GetBrightness();
		look.m_fEvShift = -3;
		float under = look.GetBrightness();
		Check(over > neutral && under < neutral, string.Format("photo look: 2 over brightens (%1), 3 under darkens (%2)", over.ToString(-1, 3), under.ToString(-1, 3)));
		Check(WP_Settings.Get().m_bLookBrightnessIsOffset || under > 0, "photo look: brightness multiplier stays above 0 at 3 under");
	}

	//------------------------------------------------------------------------------------------------
	//! The mode button goes Auto, Aperture priority, Shutter priority, Manual, then back to Auto.
	protected void TestModeCycle()
	{
		WP_ExposureState state = new WP_ExposureState();
		state.SetFromValues(WP_EExposureMode.AUTO, 5.6, 0.004, 400);

		state.CycleMode(WP_ELens.STANDARD_50);
		Check(state.m_eMode == WP_EExposureMode.APERTURE_PRIORITY, "mode button: Auto -> Aperture priority");
		state.CycleMode(WP_ELens.STANDARD_50);
		Check(state.m_eMode == WP_EExposureMode.SHUTTER_PRIORITY, "mode button: Aperture priority -> Shutter priority");
		state.CycleMode(WP_ELens.STANDARD_50);
		Check(state.m_eMode == WP_EExposureMode.MANUAL, "mode button: Shutter priority -> Manual");
		state.CycleMode(WP_ELens.STANDARD_50);
		Check(state.m_eMode == WP_EExposureMode.AUTO, "mode button: Manual -> Auto");
	}

	//------------------------------------------------------------------------------------------------
	//! Aperture priority keeps the player's aperture and picks a shutter speed that exposes the scene.
	protected void TestAperturePriority()
	{
		WP_ExposureState state = new WP_ExposureState();
		state.SetFromValues(WP_EExposureMode.APERTURE_PRIORITY, 5.6, 0.004, 400);

		float aperture = state.GetAperture(WP_ELens.STANDARD_50);
		Check(Math.AbsFloat(aperture - 5.6) < 0.01, string.Format("aperture priority keeps f/5.6 (got %1)", aperture));

		float shutter = state.GetShutterSpeed(WP_ELens.STANDARD_50);
		float fastest = WP_Exposure.SHUTTER_STOPS[0];
		float slowest = WP_Exposure.SHUTTER_STOPS[WP_Exposure.SHUTTER_STOPS.Count() - 1];
		bool clamped = shutter <= fastest * 1.001 || shutter >= slowest * 0.999;
		float error = state.GetExposureError(WP_ELens.STANDARD_50);
		Check(clamped || Math.AbsFloat(error) < 0.1, string.Format("aperture priority exposes correctly (shutter %1 s, error %2 EV)", shutter, error));

		// The adjust input moves the aperture, and the shutter follows.
		state.Step(1, WP_ELens.STANDARD_50);
		float stoppedDown = state.GetAperture(WP_ELens.STANDARD_50);
		Check(Math.AbsFloat(stoppedDown - 8) < 0.01, string.Format("adjust up stops down to f/8 (got %1)", stoppedDown));
		Check(clamped || state.GetShutterSpeed(WP_ELens.STANDARD_50) > shutter, "shutter slows when the aperture closes");
	}

	//------------------------------------------------------------------------------------------------
	//! Each mode points the adjust input at the value the player sets; only Manual lets them pick.
	protected void TestSelection()
	{
		WP_ExposureState state = new WP_ExposureState();
		state.SetFromValues(WP_EExposureMode.AUTO, 5.6, 0.004, 400);
		Check(state.m_eSelected == WP_EExposureSetting.MODE, "Auto selects nothing to adjust");

		state.CycleMode(WP_ELens.STANDARD_50);
		Check(state.m_eSelected == WP_EExposureSetting.APERTURE, "Aperture priority selects the aperture");
		state.SelectNext();
		Check(state.m_eSelected == WP_EExposureSetting.APERTURE, "Aperture priority can't select the shutter");

		state.CycleMode(WP_ELens.STANDARD_50);
		Check(state.m_eSelected == WP_EExposureSetting.SHUTTER, "Shutter priority selects the shutter");

		state.CycleMode(WP_ELens.STANDARD_50);
		state.SelectNext();
		WP_EExposureSetting first = state.m_eSelected;
		state.SelectNext();
		Check(first != state.m_eSelected && state.IsEditable(first) && state.IsEditable(state.m_eSelected), "Manual switches between shutter and aperture");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestServerModeCheck()
	{
		Check(WP_Exposure.IsValidMode(WP_EExposureMode.APERTURE_PRIORITY), "server accepts Aperture priority");
		Check(!WP_Exposure.IsValidMode(99), "server refuses an unknown mode");
		Check(WP_Exposure.PlayerSetsAperture(WP_EExposureMode.APERTURE_PRIORITY) && !WP_Exposure.PlayerSetsShutter(WP_EExposureMode.APERTURE_PRIORITY), "Aperture priority sends the aperture, not the shutter");
	}

	//------------------------------------------------------------------------------------------------
	//! The locked subject drops when it leaves the 3:2 frame (WP_Autofocus.IsInFrame).
	protected void TestFrameCheck()
	{
		vector mat[4];
		mat[0] = "1 0 0";
		mat[1] = "0 1 0";
		mat[2] = "0 0 1";
		mat[3] = "0 0 0";
		float vfov = WP_LensData.GetVerticalFov(WP_ELens.STANDARD_50); // about 27 degrees, half-height tan ~0.24

		Check(WP_Autofocus.IsInFrame(mat, vfov, "0 0 10"), "autofocus: a subject dead ahead is in frame");
		Check(WP_Autofocus.IsInFrame(mat, vfov, "3 0 10"), "autofocus: a subject inside the wide side of the 3:2 frame is in frame");
		Check(!WP_Autofocus.IsInFrame(mat, vfov, "0 3 10"), "autofocus: the same offset upwards is out of frame");
		Check(!WP_Autofocus.IsInFrame(mat, vfov, "0 0 -10"), "autofocus: a subject behind the camera is out of frame");
	}
	//------------------------------------------------------------------------------------------------
	//! Portrait: a 2:3 frame whose long (vertical) side keeps the lens's full 36 mm angle.
	protected void TestPortrait()
	{
		WP_ELens lens = WP_ELens.STANDARD_50;
		Check(Math.AbsFloat(WP_LensData.GetFrameAspect(true) * WP_LensData.FRAME_ASPECT - 1) < 0.001, "portrait: the frame is 2:3");
		Check(WP_LensData.GetFrameAspect(false) == WP_LensData.FRAME_ASPECT, "portrait: level stays 3:2");
		Check(WP_LensData.GetFrameVerticalFov(lens, false) == WP_LensData.GetVerticalFov(lens), "portrait: level FOV is the lens FOV");

		float levelTan = Math.Tan(WP_LensData.GetVerticalFov(lens) * Math.DEG2RAD * 0.5);
		float portraitV = WP_LensData.GetFrameVerticalFov(lens, true);
		float portraitTan = Math.Tan(portraitV * Math.DEG2RAD * 0.5);
		Check(Math.AbsFloat(portraitTan / levelTan - WP_LensData.FRAME_ASPECT) < 0.001, "portrait: the view is 1.5x as tall");

		// The short side across: the horizontal FOV in portrait is the level vertical FOV.
		WP_ShutterRequest request = new WP_ShutterRequest();
		request.m_fVerticalFov = portraitV;
		request.m_fAspect = WP_LensData.GetFrameAspect(true);
		Check(Math.AbsFloat(request.GetHorizontalFov() - WP_LensData.GetVerticalFov(lens)) < 0.05, "portrait: the frame is as wide as the level frame is tall");

		vector mat[4];
		mat[0] = "1 0 0";
		mat[1] = "0 1 0";
		mat[2] = "0 0 1";
		mat[3] = "0 0 0";
		float aspect = WP_LensData.GetFrameAspect(true);
		Check(WP_Autofocus.IsInFrame(mat, portraitV, "0 3 10", aspect), "portrait: a subject above centre is in the tall frame");
		Check(!WP_Autofocus.IsInFrame(mat, portraitV, "3 0 10", aspect), "portrait: the same offset sideways is out of frame");
	}
}
#endif
