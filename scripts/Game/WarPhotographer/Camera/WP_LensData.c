// War Photographer: lens figures (plan: "Lenses").
// Owned by: Camera. Scoring reads focal length and the proximity factor from here.

class WP_LensData
{
	//! Visible frame aspect: a 36 x 24 mm film frame. The viewfinder masks to this, and the shutter request sends it.
	static const float FRAME_ASPECT = 1.5;

	//! Lenses in swap order. Used when a camera has no carried-lens list set.
	static const ref array<WP_ELens> ALL_LENSES = {WP_ELens.WIDE_28, WP_ELens.STANDARD_50, WP_ELens.TELE_200};

	//------------------------------------------------------------------------------------------------
	static float GetFocalLength(WP_ELens lens)
	{
		switch (lens)
		{
			case WP_ELens.WIDE_28: return 28;
			case WP_ELens.STANDARD_50: return 50;
			case WP_ELens.TELE_200: return 200;
		}

		return 50;
	}

	//------------------------------------------------------------------------------------------------
	//! Vertical field of view in degrees on a 35mm frame.
	static float GetVerticalFov(WP_ELens lens)
	{
		float f = GetFocalLength(lens);
		return 2 * Math.Atan2(WP_Const.FILM_FRAME_HEIGHT_MM * 0.5, f) * Math.RAD2DEG;
	}

	//------------------------------------------------------------------------------------------------
	//! Width / height of the frame as it sits on screen: 3:2 (1.5) held level, 2:3 turned to portrait.
	static float GetFrameAspect(bool portrait)
	{
		if (portrait)
			return 1 / FRAME_ASPECT;

		return FRAME_ASPECT;
	}

	//------------------------------------------------------------------------------------------------
	//! Vertical field of view in degrees of the frame as held. Level: the 24 mm side. Portrait: the 36 mm side is
	//! vertical, so the view is 1.5x as tall (in frame size; about 1.4-1.5x in degrees) and the long side still covers
	//! the lens's full angle. The camera renders this, and the server checks a portrait shutter request against it.
	static float GetFrameVerticalFov(WP_ELens lens, bool portrait)
	{
		if (!portrait)
			return GetVerticalFov(lens);

		float f = GetFocalLength(lens);
		return 2 * Math.Atan2(WP_Const.FILM_FRAME_HEIGHT_MM * FRAME_ASPECT * 0.5, f) * Math.RAD2DEG;
	}

	//------------------------------------------------------------------------------------------------
	//! Multiplier on the Proximity score: telephoto shots from safety earn less (plan: 200mm trade-off).
	static float GetProximityFactor(WP_ELens lens)
	{
		switch (lens)
		{
			case WP_ELens.WIDE_28: return 1.0;
			case WP_ELens.STANDARD_50: return 0.85;
			case WP_ELens.TELE_200: return 0.5;
		}

		return 1.0;
	}

	//------------------------------------------------------------------------------------------------
	static string GetName(WP_ELens lens)
	{
		return string.Format("%1mm", GetFocalLength(lens));
	}

	//------------------------------------------------------------------------------------------------
	//! Widest aperture (smallest f-number) of the lens.
	static float GetMaxAperture(WP_ELens lens)
	{
		switch (lens)
		{
			case WP_ELens.WIDE_28: return 2.8;
			case WP_ELens.STANDARD_50: return 2;
			case WP_ELens.TELE_200: return 4;
		}

		return 2.8;
	}

	//------------------------------------------------------------------------------------------------
	//! Narrowest aperture (largest f-number) of the lens.
	static float GetMinAperture(WP_ELens lens)
	{
		return 16;
	}

	//------------------------------------------------------------------------------------------------
	//! Extra sway from the weight of the lens, on top of the angular magnification a narrow FOV already gives.
	//! Plan: the 200mm has "heavy sway".
	static float GetSwayFactor(WP_ELens lens)
	{
		switch (lens)
		{
			case WP_ELens.WIDE_28: return 0.8;
			case WP_ELens.STANDARD_50: return 1.0;
			case WP_ELens.TELE_200: return 1.6;
		}

		return 1.0;
	}

	//------------------------------------------------------------------------------------------------
	//! Seconds after raising the camera before the shutter can fire. Plan: the 200mm is "slow to raise".
	static float GetRaiseDelay(WP_ELens lens)
	{
		switch (lens)
		{
			case WP_ELens.TELE_200: return 0.6;
		}

		return 0;
	}
}
