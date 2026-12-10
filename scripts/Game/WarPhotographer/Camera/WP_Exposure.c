// War Photographer: exposure maths and the exposure state of one camera (plan: "Exposure triangle", "Controls").
// Owned by: Camera. The UI module reads GetSceneEv / GetExposureError for the meter needle, Scoring reads GetSceneEv and
// GetCameraEv, so the needle, the photo look and the Technical score all agree.
//
// EV convention (same as WP_PhotoScorer): camera EV = log2(N^2 / t) - log2(ISO / 100), compared to the scene EV at
// ISO 100. Zero difference = correct exposure.

//! Which value the adjust input (mouse wheel, d-pad up/down) changes while the camera is raised. MODE is only selected
//! in Auto, where the camera sets both values itself.
enum WP_EExposureSetting
{
	MODE,
	SHUTTER,
	APERTURE
}

class WP_Exposure
{
	//! Shutter speeds in seconds, fastest first (1/8000 .. 1/8), like a late pro SLR. The fast end is what lets f/2
	//! work in full sun at ISO 100 (sunny 16: f/16 at 1/125 = f/2 at 1/8000).
	static const ref array<float> SHUTTER_STOPS = {0.000125, 0.00025, 0.0005, 0.001, 0.002, 0.004, 0.008, 0.016667, 0.033333, 0.066667, 0.125};

	//! Full f-stops, widest first.
	static const ref array<float> APERTURE_STOPS = {2, 2.8, 4, 5.6, 8, 11, 16};

	//------------------------------------------------------------------------------------------------
	//! Rough scene brightness in EV at ISO 100 from time of day (0-24, negative if unknown).
	//! Scoring uses this too. Weather and interiors come later.
	static float GetSceneEv(float timeOfDay)
	{
		if (timeOfDay < 0)
			return 14;

		if (timeOfDay >= 8 && timeOfDay <= 17)
			return 15;

		if (timeOfDay >= 6 && timeOfDay <= 19)
			return 11;

		if (timeOfDay >= 5 && timeOfDay <= 20)
			return 7;

		return 3;
	}

	//------------------------------------------------------------------------------------------------
	//! Scene EV right now, from the world's time of day. Works on clients.
	static float GetCurrentSceneEv()
	{
		return GetSceneEv(GetTimeOfDay());
	}

	//------------------------------------------------------------------------------------------------
	static float GetTimeOfDay()
	{
		ChimeraWorld world = ChimeraWorld.CastFrom(GetGame().GetWorld());
		if (!world)
			return -1;

		TimeAndWeatherManagerEntity weather = world.GetTimeAndWeatherManager();
		if (!weather)
			return -1;

		return weather.GetTimeOfTheDay();
	}

	//------------------------------------------------------------------------------------------------
	static float GetCameraEv(float aperture, float shutterSpeed, int iso)
	{
		float n = Math.Max(aperture, 1);
		return Math.Log2(n * n / Math.Max(shutterSpeed, 0.0001)) - Math.Log2(Math.Max(iso, 25) / 100.0);
	}

	//------------------------------------------------------------------------------------------------
	//! Aperture that exposes the scene correctly at this shutter speed, clamped to the lens.
	static float SolveAperture(float sceneEv, float shutterSpeed, int iso, float maxAperture, float minAperture)
	{
		float target = sceneEv + Math.Log2(Math.Max(iso, 25) / 100.0);
		float n = Math.Sqrt(shutterSpeed * Math.Pow(2, target));
		return Math.Clamp(n, maxAperture, minAperture);
	}

	//------------------------------------------------------------------------------------------------
	//! Shutter speed that exposes the scene correctly at this aperture, clamped to the shutter range.
	static float SolveShutter(float sceneEv, float aperture, int iso)
	{
		float target = sceneEv + Math.Log2(Math.Max(iso, 25) / 100.0);
		float t = aperture * aperture / Math.Pow(2, target);
		return Math.Clamp(t, SHUTTER_STOPS[0], SHUTTER_STOPS[SHUTTER_STOPS.Count() - 1]);
	}

	//------------------------------------------------------------------------------------------------
	//! Index of the stop closest to value (by ratio, so it works for both tables).
	static int FindNearestStop(notnull array<float> stops, float value)
	{
		int best;
		float bestDiff = float.MAX;
		foreach (int i, float stop : stops)
		{
			float diff = Math.AbsFloat(Math.Log2(stop / Math.Max(value, 0.00001)));
			if (diff < bestDiff)
			{
				bestDiff = diff;
				best = i;
			}
		}

		return best;
	}

	//------------------------------------------------------------------------------------------------
	//! Camera EV minus scene EV for this camera's settings in use, in stops (meter needle).
	//! Positive = underexposed, negative = overexposed.
	static float GetExposureError(WP_CameraComponent camera)
	{
		if (!camera)
			return 0;

		return GetCameraEv(camera.GetAperture(), camera.GetShutterSpeed(), camera.GetIso()) - GetCurrentSceneEv();
	}

	//------------------------------------------------------------------------------------------------
	static string FormatShutter(float shutterSpeed)
	{
		if (shutterSpeed >= 1)
			return string.Format("%1s", Math.Round(shutterSpeed));

		return string.Format("1/%1", Math.Round(1 / Math.Max(shutterSpeed, 0.0001)));
	}

	//------------------------------------------------------------------------------------------------
	static string FormatAperture(float aperture)
	{
		return "f/" + aperture.ToString(-1, 1);
	}

	//------------------------------------------------------------------------------------------------
	//! Order the mode button cycles through: Auto, Aperture priority, Shutter priority, Manual, then back to Auto.
	//! (The enum keeps its old order because shared enums only grow at the end.)
	static const ref array<WP_EExposureMode> MODE_ORDER = {WP_EExposureMode.AUTO, WP_EExposureMode.APERTURE_PRIORITY, WP_EExposureMode.SHUTTER_PRIORITY, WP_EExposureMode.MANUAL};

	//------------------------------------------------------------------------------------------------
	//! Is this a mode the camera has? (Server check on what a client sent.)
	static bool IsValidMode(int mode)
	{
		foreach (WP_EExposureMode known : MODE_ORDER)
		{
			if (known == mode)
				return true;
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Does the photographer choose the shutter speed in this mode?
	static bool PlayerSetsShutter(WP_EExposureMode mode)
	{
		return mode == WP_EExposureMode.SHUTTER_PRIORITY || mode == WP_EExposureMode.MANUAL;
	}

	//------------------------------------------------------------------------------------------------
	//! Does the photographer choose the aperture in this mode?
	static bool PlayerSetsAperture(WP_EExposureMode mode)
	{
		return mode == WP_EExposureMode.APERTURE_PRIORITY || mode == WP_EExposureMode.MANUAL;
	}

	//------------------------------------------------------------------------------------------------
	static string FormatMode(WP_EExposureMode mode)
	{
		switch (mode)
		{
			case WP_EExposureMode.AUTO: return "Auto";
			case WP_EExposureMode.APERTURE_PRIORITY: return "Aperture priority";
			case WP_EExposureMode.SHUTTER_PRIORITY: return "Shutter priority";
			case WP_EExposureMode.MANUAL: return "Manual";
		}

		return "?";
	}
}

//! Exposure settings of one camera. Resolves the automatic values for Auto, Aperture priority and Shutter priority.
//! The server builds one from the shutter request to re-derive the values itself.
class WP_ExposureState
{
	WP_EExposureMode m_eMode = WP_EExposureMode.AUTO;
	WP_EExposureSetting m_eSelected = WP_EExposureSetting.MODE;

	//! Values the player set: both in Manual, the shutter in Shutter priority, the aperture in Aperture priority.
	int m_iShutterIndex = 5;	//!< 1/250
	int m_iApertureIndex = 3;	//!< f/5.6
	int m_iIso = 400;

	//------------------------------------------------------------------------------------------------
	void SetFromValues(WP_EExposureMode mode, float aperture, float shutterSpeed, int iso)
	{
		m_eMode = mode;
		m_iApertureIndex = WP_Exposure.FindNearestStop(WP_Exposure.APERTURE_STOPS, aperture);
		m_iShutterIndex = WP_Exposure.FindNearestStop(WP_Exposure.SHUTTER_STOPS, shutterSpeed);
		m_iIso = iso;
		SelectDefaultSetting();
	}

	//------------------------------------------------------------------------------------------------
	//! Shutter speed in use, in seconds.
	float GetShutterSpeed(WP_ELens lens)
	{
		if (WP_Exposure.PlayerSetsShutter(m_eMode))
			return WP_Exposure.SHUTTER_STOPS[m_iShutterIndex];

		// Aperture priority: the shutter speed that exposes the scene at the chosen aperture.
		if (m_eMode == WP_EExposureMode.APERTURE_PRIORITY)
			return WP_Exposure.SolveShutter(WP_Exposure.GetCurrentSceneEv(), GetPlayerAperture(lens), m_iIso);

		// Program mode: hand-holdable shutter (1 / focal length, never slower than 1/60), rest from the aperture.
		float handHeld = Math.Min(1 / WP_LensData.GetFocalLength(lens), 1.0 / 60.0);
		float sceneEv = WP_Exposure.GetCurrentSceneEv();
		float aperture = WP_Exposure.SolveAperture(sceneEv, handHeld, m_iIso, WP_LensData.GetMaxAperture(lens), WP_LensData.GetMinAperture(lens));
		return WP_Exposure.SolveShutter(sceneEv, aperture, m_iIso);
	}

	//------------------------------------------------------------------------------------------------
	//! Aperture in use (f-number).
	float GetAperture(WP_ELens lens)
	{
		float maxAperture = WP_LensData.GetMaxAperture(lens);
		float minAperture = WP_LensData.GetMinAperture(lens);

		if (WP_Exposure.PlayerSetsAperture(m_eMode))
			return GetPlayerAperture(lens);

		return WP_Exposure.SolveAperture(WP_Exposure.GetCurrentSceneEv(), GetShutterSpeed(lens), m_iIso, maxAperture, minAperture);
	}

	//------------------------------------------------------------------------------------------------
	//! The aperture stop the player set, limited to what the lens can do.
	protected float GetPlayerAperture(WP_ELens lens)
	{
		return Math.Clamp(WP_Exposure.APERTURE_STOPS[m_iApertureIndex], WP_LensData.GetMaxAperture(lens), WP_LensData.GetMinAperture(lens));
	}

	//------------------------------------------------------------------------------------------------
	//! Camera EV minus scene EV, in stops. Positive = underexposed (too little light), negative = overexposed.
	float GetExposureError(WP_ELens lens)
	{
		return WP_Exposure.GetCameraEv(GetAperture(lens), GetShutterSpeed(lens), m_iIso) - WP_Exposure.GetCurrentSceneEv();
	}

	//------------------------------------------------------------------------------------------------
	//! Is this setting adjustable in the current mode?
	bool IsEditable(WP_EExposureSetting setting)
	{
		switch (setting)
		{
			case WP_EExposureSetting.MODE: return m_eMode == WP_EExposureMode.AUTO;
			case WP_EExposureSetting.SHUTTER: return WP_Exposure.PlayerSetsShutter(m_eMode);
			case WP_EExposureSetting.APERTURE: return WP_Exposure.PlayerSetsAperture(m_eMode);
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Move the selection to the next editable setting (wraps). Only Manual has two to choose from.
	void SelectNext()
	{
		for (int i = 1; i <= 3; i++)
		{
			WP_EExposureSetting next = (m_eSelected + i) % 3;
			if (IsEditable(next))
			{
				m_eSelected = next;
				return;
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Step the selected setting. direction +1 = "up" (faster shutter, smaller aperture, next mode).
	//! Returns true if something changed.
	bool Step(int direction, WP_ELens lens)
	{
		switch (m_eSelected)
		{
			case WP_EExposureSetting.MODE:
				return StepMode(direction, lens);

			case WP_EExposureSetting.SHUTTER:
			{
				// "Up" = faster = lower index
				int shutterIndex = Math.ClampInt(m_iShutterIndex - direction, 0, WP_Exposure.SHUTTER_STOPS.Count() - 1);
				if (shutterIndex == m_iShutterIndex)
					return false;

				m_iShutterIndex = shutterIndex;
				return true;
			}

			case WP_EExposureSetting.APERTURE:
			{
				int minIndex = WP_Exposure.FindNearestStop(WP_Exposure.APERTURE_STOPS, WP_LensData.GetMaxAperture(lens));
				int apertureIndex = Math.ClampInt(m_iApertureIndex + direction, minIndex, WP_Exposure.APERTURE_STOPS.Count() - 1);
				if (apertureIndex == m_iApertureIndex)
					return false;

				m_iApertureIndex = apertureIndex;
				return true;
			}
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Mode button: next mode in WP_Exposure.MODE_ORDER (wraps).
	void CycleMode(WP_ELens lens)
	{
		StepMode(1, lens, true);
	}

	//------------------------------------------------------------------------------------------------
	//! Move through WP_Exposure.MODE_ORDER. Carries the values in use over, so switching mode doesn't jump the exposure,
	//! and selects the value the new mode lets the player set. Returns true if the mode changed.
	bool StepMode(int direction, WP_ELens lens, bool wrap = false)
	{
		int count = WP_Exposure.MODE_ORDER.Count();
		int index = WP_Exposure.MODE_ORDER.Find(m_eMode);
		if (index < 0)
			index = 0;

		int next = index + direction;
		if (wrap)
		{
			if (next >= count)
				next = 0;
			else if (next < 0)
				next = count - 1;
		}
		else
		{
			next = Math.ClampInt(next, 0, count - 1);
		}

		if (next == index)
			return false;

		float shutter = GetShutterSpeed(lens);
		float aperture = GetAperture(lens);
		m_eMode = WP_Exposure.MODE_ORDER[next];
		m_iShutterIndex = WP_Exposure.FindNearestStop(WP_Exposure.SHUTTER_STOPS, shutter);
		m_iApertureIndex = WP_Exposure.FindNearestStop(WP_Exposure.APERTURE_STOPS, aperture);
		SelectDefaultSetting();
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Point the adjust input at the value this mode lets the player set (Manual keeps its choice).
	void SelectDefaultSetting()
	{
		switch (m_eMode)
		{
			case WP_EExposureMode.AUTO: m_eSelected = WP_EExposureSetting.MODE; return;
			case WP_EExposureMode.APERTURE_PRIORITY: m_eSelected = WP_EExposureSetting.APERTURE; return;
			case WP_EExposureMode.SHUTTER_PRIORITY: m_eSelected = WP_EExposureSetting.SHUTTER; return;
		}

		if (!IsEditable(m_eSelected))
			m_eSelected = WP_EExposureSetting.SHUTTER;
	}
}
