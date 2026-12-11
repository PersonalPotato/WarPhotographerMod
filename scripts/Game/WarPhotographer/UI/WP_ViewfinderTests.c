// War Photographer: checks for the viewfinder's shutter blackout timing (never in the photo). Diag builds only;
// WP_SelfTest runs them.
// Owned by: UI.

#ifdef ENABLE_DIAG
class WP_ViewfinderTests
{
	protected static const int BLACKOUT_MS = 110;
	protected static const int AFTER_CAPTURE_MS = 80;
	protected static const int LATE_MS = 400;

	protected int m_iFailures;

	//------------------------------------------------------------------------------------------------
	//! Run every check. Returns the number of failures.
	static int Run()
	{
		WP_ViewfinderTests tests = new WP_ViewfinderTests();
		tests.TestNoCapture();
		tests.TestWithCapture();
		tests.TestLateCapture();
		tests.TestHiddenWithoutShot();
		return tests.m_iFailures;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS viewfinder: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL viewfinder: " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! No image for the shot: black at once, for the full blackout.
	protected void TestNoCapture()
	{
		WP_ShutterBlackout blackout = new WP_ShutterBlackout();
		blackout.Fire(1000, BLACKOUT_MS);
		Check(blackout.IsDark(1000), "blackout starts at the shutter when there is no capture");
		Check(blackout.IsDark(1000 + BLACKOUT_MS - 1), "blackout lasts its full length with no capture");
		Check(!blackout.IsDark(1000 + BLACKOUT_MS), "blackout ends on time with no capture");
	}

	//------------------------------------------------------------------------------------------------
	//! Capture hides the overlay in the shutter's frame: no black until the grab is done, then a short flash.
	protected void TestWithCapture()
	{
		WP_ShutterBlackout blackout = new WP_ShutterBlackout();
		blackout.Fire(1000, BLACKOUT_MS);
		blackout.SetHiddenForCapture(true, 1000, AFTER_CAPTURE_MS, LATE_MS);
		Check(!blackout.IsDark(1000), "no blackout in the frame the capture hides the overlay");
		Check(!blackout.IsDark(1050), "no blackout while the screenshot is being taken");
		Check(blackout.IsWaitingForCapture(), "blackout waits for the capture");

		blackout.SetHiddenForCapture(false, 1090, AFTER_CAPTURE_MS, LATE_MS);
		Check(blackout.IsDark(1090), "blackout plays once the capture gives the screen back");
		Check(blackout.IsDark(1090 + AFTER_CAPTURE_MS - 1), "blackout after capture lasts its length");
		Check(!blackout.IsDark(1090 + AFTER_CAPTURE_MS), "blackout after capture ends on time");
		Check(!blackout.IsWaitingForCapture(), "nothing left waiting after the capture");
	}

	//------------------------------------------------------------------------------------------------
	//! A grab that held the screen too long drops the flash.
	protected void TestLateCapture()
	{
		WP_ShutterBlackout blackout = new WP_ShutterBlackout();
		blackout.Fire(1000, BLACKOUT_MS);
		blackout.SetHiddenForCapture(true, 1000, AFTER_CAPTURE_MS, LATE_MS);
		blackout.SetHiddenForCapture(false, 1000 + LATE_MS + 1, AFTER_CAPTURE_MS, LATE_MS);
		Check(!blackout.IsDark(1000 + LATE_MS + 1), "no late blackout after a slow capture");
	}

	//------------------------------------------------------------------------------------------------
	//! Hiding with no blackout due (or after it ended) never makes one.
	protected void TestHiddenWithoutShot()
	{
		WP_ShutterBlackout blackout = new WP_ShutterBlackout();
		blackout.SetHiddenForCapture(true, 1000, AFTER_CAPTURE_MS, LATE_MS);
		blackout.SetHiddenForCapture(false, 1050, AFTER_CAPTURE_MS, LATE_MS);
		Check(!blackout.IsDark(1050), "no blackout from a capture without a shutter");

		blackout.Fire(2000, BLACKOUT_MS);
		blackout.SetHiddenForCapture(true, 2000 + BLACKOUT_MS + 5, AFTER_CAPTURE_MS, LATE_MS);
		blackout.SetHiddenForCapture(false, 2000 + BLACKOUT_MS + 60, AFTER_CAPTURE_MS, LATE_MS);
		Check(!blackout.IsDark(2000 + BLACKOUT_MS + 60), "an ended blackout doesn't replay after a later capture");
	}
}
#endif
