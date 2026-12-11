// War Photographer: timing of the viewfinder's shutter blackout (the mirror going up), kept out of the real photo.
// Owned by: UI. Client only.
//
// The shutter fires the blackout. When Capture takes a real image for that shot it hides the viewfinder in the same
// frame (WP_Viewfinder.SetHiddenForCapture), because the screenshot grabs the screen: a black finder there would be a
// black photo. So the blackout waits while the overlay is hidden and plays once Capture gives the screen back:
//   press -> overlay hidden for the grab (4 to 6 frames, the clean view) -> short black flash -> finder back
// With no capture for the shot (capture off, a console, a grab already running) the blackout plays straight away.
// A grab that held the screen longer than m_iViewfinderBlackoutLateMs drops its blackout: a flash that late reads as
// a hitch, not as the shutter.
// Pure timing with no widgets, so the self-test can drive it with made-up clock values (WP_ViewfinderTests).

class WP_ShutterBlackout
{
	protected int m_iUntil;
	protected bool m_bWaitingForCapture;
	protected int m_iHiddenAt;
	protected bool m_bHidden;

	//------------------------------------------------------------------------------------------------
	//! The shutter fired at now: black for durationMs, unless a capture hides the overlay first.
	void Fire(int now, int durationMs)
	{
		m_iUntil = now + durationMs;
		m_bWaitingForCapture = false;
		if (m_bHidden)
		{
			// Already hidden for a grab (shouldn't happen: the shutter fires before Capture hides). Play it after.
			m_bWaitingForCapture = true;
			m_iHiddenAt = now;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Capture hid the overlay (true) or gave it back (false) at now. A blackout that was due moves to after the grab.
	void SetHiddenForCapture(bool hidden, int now, int afterCaptureMs, int lateMs)
	{
		if (hidden == m_bHidden)
			return;

		m_bHidden = hidden;
		if (hidden)
		{
			if (now < m_iUntil)
			{
				m_bWaitingForCapture = true;
				m_iHiddenAt = now;
			}

			m_iUntil = 0;
			return;
		}

		if (!m_bWaitingForCapture)
			return;

		m_bWaitingForCapture = false;
		if (now - m_iHiddenAt > lateMs)
			return;

		m_iUntil = now + afterCaptureMs;
	}

	//------------------------------------------------------------------------------------------------
	//! True while the finder should be black at now. Never while the overlay is hidden for a grab, so the blackout
	//! can't be in the photo.
	bool IsDark(int now)
	{
		return !m_bHidden && now < m_iUntil;
	}

	//------------------------------------------------------------------------------------------------
	//! True between a capture hiding the overlay and giving it back, while a blackout waits to play.
	bool IsWaitingForCapture()
	{
		return m_bWaitingForCapture;
	}

	//------------------------------------------------------------------------------------------------
	//! Forget any blackout (the camera was lowered).
	void Reset()
	{
		m_iUntil = 0;
		m_bWaitingForCapture = false;
	}
}
