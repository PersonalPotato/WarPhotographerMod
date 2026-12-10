// War Photographer: lens figures (plan: "Lenses").
// Owned by: Camera. Scoring reads focal length and the proximity factor from here.

class WP_LensData
{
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
}
