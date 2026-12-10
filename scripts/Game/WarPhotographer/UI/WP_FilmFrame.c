// War Photographer: where the film frame sits on screen, for both orientations.
// Owned by: UI. Shared by the viewfinder (draws its frame lines from it) and Capture (crops the screenshot with it),
// so the photo and the frame lines can't drift apart (capture plan, "Capture moment").
//
// The frame is the largest 3:2 (landscape) or 2:3 (portrait) rectangle between the viewfinder's black info strips
// (WP_Settings.m_fViewfinderTopStrip / m_fViewfinderBottomStrip, in 1080p pixels, scaled with the screen height),
// centred. Simon chose an exact crop at the frame lines, with no extra SLR margin (10 Dec 2026).

class WP_FilmFrame
{
	//------------------------------------------------------------------------------------------------
	//! Film frame for a screen of screenW x screenH native pixels (what the screenshot has). Pure function: works
	//! with or without the viewfinder on screen.
	static void GetRect(bool portrait, int screenW, int screenH, out int x, out int y, out int w, out int h)
	{
		float fx, fy, fw, fh;
		GetRectF(portrait, screenW, screenH, fx, fy, fw, fh);
		x = Math.Round(fx);
		y = Math.Round(fy);
		w = Math.Round(fw);
		h = Math.Round(fh);
	}

	//------------------------------------------------------------------------------------------------
	//! Same as GetRect in floating point, for drawing.
	static void GetRectF(bool portrait, float screenW, float screenH, out float x, out float y, out float w, out float h)
	{
		WP_Settings settings = WP_Settings.Get();
		float scale = screenH / 1080;
		float topStrip = settings.m_fViewfinderTopStrip * scale;
		float bottomStrip = settings.m_fViewfinderBottomStrip * scale;
		float availH = Math.Max(screenH - topStrip - bottomStrip, 1);

		float aspect = GetAspect(portrait);
		h = availH;
		w = h * aspect;
		if (w > screenW)
		{
			w = screenW;
			h = w / aspect;
		}

		x = (screenW - w) * 0.5;
		y = topStrip + (availH - h) * 0.5;
	}

	//------------------------------------------------------------------------------------------------
	//! Width / height of the frame: 1.5 landscape (36 x 24 mm film), 2/3 portrait. Camera owns the number
	//! (WP_LensData.GetFrameAspect, PR 29); this only forwards it so UI and Capture have one place to ask.
	static float GetAspect(bool portrait)
	{
		return WP_LensData.GetFrameAspect(portrait);
	}
}
