// War Photographer: the SLR viewfinder overlay (plan: "Raise: aim-down-sights brings the viewfinder up with a framing
// overlay and meter needle").
// Owned by: UI. Client only.
//
// Replaces the binocular look while the camera is raised: the stock 2D optics HUD (round binocular mask, reticle,
// blur) is hidden and a 35mm viewfinder is drawn instead on one CanvasWidget:
//   - a 3:2 film frame at full screen height with black surround (about the 93% coverage of a real SLR finder)
//   - a split-image focusing circle and microprism ring in the centre, optional thirds grid
//   - left side: exposure mode, shutter speed, aperture, film speed, lens, frame counter and status lights
//   - right side: the match-needle light meter (WP_LightMeter)
//   - a short blackout when the shutter fires (mirror slap) and short refusal messages ("OUT OF FILM")
// Everything is created from script, so there is no .layout file to keep in sync.
//
// Driven by the camera component's static invokers (Camera module): focus changed, shutter fired, state changed.
// WP_ViewfinderComponent on the camera prefab calls EnsureHooked() so the subscription exists before the first raise.

class WP_Viewfinder
{
	protected static const int SORT_ORDER = 50;

	// Colours (ARGB)
	protected static const int COLOR_MASK = 0xFF040404;
	protected static const int COLOR_FRAME_LINE = 0x55FFFFFF;
	protected static const int COLOR_FOCUS = 0x99FFFFFF;
	protected static const int COLOR_FOCUS_FAINT = 0x44FFFFFF;
	protected static const int COLOR_GRID = 0x30FFFFFF;
	protected static const int COLOR_LED = 0xFFFFB13B;
	protected static const int COLOR_LED_DIM = 0x55FFB13B;
	protected static const int COLOR_SCALE = 0xFFAAAAAA;
	protected static const int COLOR_NEEDLE = 0xFFF4F4F4;
	protected static const int COLOR_GOOD = 0xFF79D279;
	protected static const int COLOR_WARN = 0xFFFF5A3C;

	protected static ref WP_Viewfinder s_Instance;

	protected BaseWorld m_World;
	protected bool m_bHooked;

	protected Widget m_wRoot;
	protected CanvasWidget m_wCanvas;
	protected ref array<ref CanvasWidgetCommand> m_aCommands = {};

	protected WP_CameraComponent m_Camera;
	protected IEntity m_LastCameraEntity;
	protected bool m_bShown;
	protected int m_iLastTick;

	protected ref WP_LightMeter m_Meter = new WP_LightMeter();

	//! Frames left as last reported by the server, -1 if not known yet on this client.
	protected int m_iFramesLeft = -1;

	protected int m_iBlackoutUntil;
	protected string m_sMessage;
	protected int m_iMessageColor;
	protected int m_iMessageUntil;

	protected SCR_InfoDisplay m_OpticsDisplay;

	// Layout in canvas pixels, recomputed when the screen size changes
	protected float m_fScreenW;
	protected float m_fScreenH;
	protected float m_fFrameX0;
	protected float m_fFrameY0;
	protected float m_fFrameX1;
	protected float m_fFrameY1;
	protected float m_fScale;	//!< screen height / 1080

	//------------------------------------------------------------------------------------------------
	static WP_Viewfinder Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_Instance.m_World != world)
		{
			if (s_Instance)
				s_Instance.Unhook();

			s_Instance = new WP_Viewfinder();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! Subscribe to the camera events. Safe to call any number of times.
	static void EnsureHooked()
	{
		WP_Viewfinder viewfinder = Get();
		if (viewfinder.m_bHooked)
			return;

		WP_CameraComponent.GetOnFocusChanged().Insert(viewfinder.OnFocusChanged);
		WP_CameraComponent.GetOnShutterFired().Insert(viewfinder.OnShutterFired);
		WP_CameraComponent.GetOnCameraStateChanged().Insert(viewfinder.OnCameraStateChanged);
		viewfinder.m_bHooked = true;
	}

	//------------------------------------------------------------------------------------------------
	//! True while the viewfinder is on screen. WP_PhotoFeedback uses it to route messages.
	static bool IsShown()
	{
		return s_Instance && s_Instance.m_bShown;
	}

	//------------------------------------------------------------------------------------------------
	//! Server told us how many frames are left (WP_PhotoFeedback, after each accepted shot).
	static void SetFramesLeft(int framesLeft)
	{
		Get().m_iFramesLeft = framesLeft;
	}

	//------------------------------------------------------------------------------------------------
	//! Short message inside the frame, e.g. a refused shot. Shown for durationMs.
	static void ShowMessage(string text, bool warning, int durationMs = 2000)
	{
		WP_Viewfinder viewfinder = Get();
		viewfinder.m_sMessage = text;
		viewfinder.m_iMessageUntil = System.GetTickCount() + durationMs;
		if (warning)
			viewfinder.m_iMessageColor = COLOR_WARN;
		else
			viewfinder.m_iMessageColor = COLOR_LED;
	}

	//------------------------------------------------------------------------------------------------
	protected void Unhook()
	{
		Hide();

		if (m_bHooked)
		{
			WP_CameraComponent.GetOnFocusChanged().Remove(OnFocusChanged);
			WP_CameraComponent.GetOnShutterFired().Remove(OnShutterFired);
			WP_CameraComponent.GetOnCameraStateChanged().Remove(OnCameraStateChanged);
			m_bHooked = false;
		}

		if (m_wRoot)
			m_wRoot.RemoveFromHierarchy();

		m_wRoot = null;
		m_wCanvas = null;
	}

	//------------------------------------------------------------------------------------------------
	// Camera events
	//------------------------------------------------------------------------------------------------
	protected void OnFocusChanged(WP_CameraComponent camera, bool focused)
	{
		if (focused)
			Show(camera);
		else if (camera == m_Camera)
			Hide();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnShutterFired(WP_CameraComponent camera)
	{
		if (camera != m_Camera)
			return;

		m_iBlackoutUntil = System.GetTickCount() + WP_Settings.Get().m_iViewfinderBlackoutMs;

		// Optimistic count so the number ticks down with the click; the server's answer corrects it.
		if (m_iFramesLeft > 0)
			m_iFramesLeft--;
	}

	//------------------------------------------------------------------------------------------------
	protected void OnCameraStateChanged(WP_CameraComponent camera)
	{
		// Everything is redrawn every frame while shown; nothing to cache yet.
	}

	//------------------------------------------------------------------------------------------------
	// Show / hide
	//------------------------------------------------------------------------------------------------
	protected void Show(WP_CameraComponent camera)
	{
		if (!camera)
			return;

		// A different camera body means a different roll: forget the old count until the server answers.
		if (camera.GetOwner() != m_LastCameraEntity)
			m_iFramesLeft = -1;

		m_Camera = camera;
		m_LastCameraEntity = camera.GetOwner();

		if (!CreateWidgets())
			return;

		m_Meter.Reset(GetExposureError());
		m_iLastTick = System.GetTickCount();
		m_wRoot.SetVisible(true);
		m_bShown = true;

		ScriptCallQueue queue = GetGame().GetCallqueue();
		queue.Remove(Tick);
		queue.CallLater(Tick, 0, true);
		Tick();
	}

	//------------------------------------------------------------------------------------------------
	protected void Hide()
	{
		GetGame().GetCallqueue().Remove(Tick);
		m_bShown = false;
		m_Camera = null;

		if (m_wRoot)
			m_wRoot.SetVisible(false);
	}

	//------------------------------------------------------------------------------------------------
	protected bool CreateWidgets()
	{
		if (m_wRoot)
			return true;

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace)
			return false;

		m_wRoot = workspace.CreateWidgetInWorkspace(WidgetType.FrameWidgetTypeID, 0, 0, 100, 100, WidgetFlags.VISIBLE | WidgetFlags.IGNORE_CURSOR | WidgetFlags.NOFOCUS, Color.FromInt(Color.WHITE), SORT_ORDER);
		if (!m_wRoot)
			return false;

		WP_UIHelper.FillParent(m_wRoot);

		m_wCanvas = CanvasWidget.Cast(workspace.CreateWidget(WidgetType.CanvasWidgetTypeID, WidgetFlags.VISIBLE | WidgetFlags.IGNORE_CURSOR | WidgetFlags.NOFOCUS | WidgetFlags.BLEND, Color.FromInt(Color.WHITE), 0, m_wRoot));
		if (!m_wCanvas)
		{
			WP_Log.Error("Viewfinder: could not create the canvas widget.");
			m_wRoot.RemoveFromHierarchy();
			m_wRoot = null;
			return false;
		}

		WP_UIHelper.FillParent(m_wCanvas);
		m_fScreenW = 0;
		m_fScreenH = 0;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Every frame while the camera is raised.
	protected void Tick()
	{
		if (!m_Camera || !m_Camera.m_bFocused || !m_Camera.IsHeld())
		{
			Hide();
			return;
		}

		int now = System.GetTickCount();
		float dt = (now - m_iLastTick) * 0.001;
		m_iLastTick = now;

		m_Meter.Update(GetExposureError(), dt);
		HideBinocularOptics();

		// Step aside for the pause menu and other full-screen menus opened while the camera is still raised
		MenuManager menus = GetGame().GetMenuManager();
		bool menuOpen = menus && (menus.IsAnyMenuOpen() || menus.IsAnyDialogOpen());
		m_wRoot.SetVisible(!menuOpen);
		if (menuOpen)
			return;

		Draw(now);
	}

	//------------------------------------------------------------------------------------------------
	//! Meter reading in stops, positive = over-exposed (needle towards +).
	//! WP_Exposure uses the opposite sign (camera EV minus scene EV, positive = under-exposed).
	protected float GetExposureError()
	{
		if (!m_Camera)
			return 0;

		return -WP_Exposure.GetExposureError(m_Camera);
	}

	//------------------------------------------------------------------------------------------------
	//! The camera is built on the binoculars, so the stock 2D optics HUD (binocular mask, reticle, blur) activates
	//! with it. That HUD re-shows itself on every activation and animates its opacity, so hide it each frame while
	//! the viewfinder is up; it deactivates by itself when the camera is lowered.
	protected void HideBinocularOptics()
	{
		if (!m_OpticsDisplay)
		{
			SCR_HUDManagerComponent hud = GetGame().GetHUDManager();
			if (hud)
				m_OpticsDisplay = hud.FindInfoDisplay(SCR_2DOpticsDisplay);
		}

		if (!m_OpticsDisplay)
			return;

		Widget opticsRoot = m_OpticsDisplay.GetRootWidget();
		if (opticsRoot && opticsRoot.IsVisible())
			opticsRoot.SetVisible(false);
	}

	//------------------------------------------------------------------------------------------------
	// Drawing
	//------------------------------------------------------------------------------------------------
	protected void UpdateLayout()
	{
		float w, h;
		m_wCanvas.GetScreenSize(w, h);
		if (w <= 0 || h <= 0)
		{
			// Before the first layout pass the canvas reports 0; fall back to the render target size.
			WorkspaceWidget workspace = GetGame().GetWorkspace();
			w = workspace.GetWidth();
			h = workspace.GetHeight();
		}

		if (w == m_fScreenW && h == m_fScreenH)
			return;

		m_fScreenW = w;
		m_fScreenH = h;
		m_fScale = h / 1080;

		// Largest 3:2 frame (WP_LensData.FRAME_ASPECT, the aspect the camera reports to the server) at full height, but always leave side bars wide enough for the readouts and the meter.
		float minBar = 0.11 * h;
		float frameH = h;
		float frameW = frameH * WP_LensData.FRAME_ASPECT;
		if (w - frameW < 2 * minBar)
		{
			frameW = w - 2 * minBar;
			frameH = frameW / WP_LensData.FRAME_ASPECT;
		}

		m_fFrameX0 = (w - frameW) * 0.5;
		m_fFrameX1 = m_fFrameX0 + frameW;
		m_fFrameY0 = (h - frameH) * 0.5;
		m_fFrameY1 = m_fFrameY0 + frameH;
	}

	//------------------------------------------------------------------------------------------------
	protected void Draw(int now)
	{
		if (!m_wCanvas)
			return;

		UpdateLayout();
		m_aCommands.Clear();

		float w = m_fScreenW;
		float h = m_fScreenH;
		float s = m_fScale;

		// Mirror blackout covers everything
		if (now < m_iBlackoutUntil)
		{
			AddRect(0, 0, w, h, COLOR_MASK);
			m_wCanvas.SetDrawCommands(m_aCommands);
			return;
		}

		// Surround
		AddRect(0, 0, m_fFrameX0, h, COLOR_MASK);
		AddRect(m_fFrameX1, 0, w, h, COLOR_MASK);
		if (m_fFrameY0 > 0)
		{
			AddRect(m_fFrameX0, 0, m_fFrameX1, m_fFrameY0, COLOR_MASK);
			AddRect(m_fFrameX0, m_fFrameY1, m_fFrameX1, h, COLOR_MASK);
		}

		AddLine({m_fFrameX0, m_fFrameY0, m_fFrameX1, m_fFrameY0, m_fFrameX1, m_fFrameY1, m_fFrameX0, m_fFrameY1}, COLOR_FRAME_LINE, 1.5 * s, true);

		DrawFocusingScreen();
		DrawReadouts(now);
		DrawMeter();
		DrawMessage(now);

		m_wCanvas.SetDrawCommands(m_aCommands);
	}

	//------------------------------------------------------------------------------------------------
	//! Split-image rangefinder spot, microprism collar and the optional thirds grid.
	protected void DrawFocusingScreen()
	{
		float s = m_fScale;
		float cx = (m_fFrameX0 + m_fFrameX1) * 0.5;
		float cy = (m_fFrameY0 + m_fFrameY1) * 0.5;
		float frameH = m_fFrameY1 - m_fFrameY0;

		if (WP_Settings.Get().m_bViewfinderGrid)
		{
			float frameW = m_fFrameX1 - m_fFrameX0;
			for (int i = 1; i <= 2; i++)
			{
				float gx = m_fFrameX0 + frameW * i / 3;
				float gy = m_fFrameY0 + frameH * i / 3;
				AddLine({gx, m_fFrameY0, gx, m_fFrameY1}, COLOR_GRID, 1 * s, false);
				AddLine({m_fFrameX0, gy, m_fFrameX1, gy}, COLOR_GRID, 1 * s, false);
			}
		}

		float splitR = frameH * 0.045;
		float prismR = frameH * 0.085;

		AddCircle(cx, cy, splitR, COLOR_FOCUS, 1.5 * s);
		AddLine({cx - splitR, cy, cx + splitR, cy}, COLOR_FOCUS, 1 * s, false);
		AddCircle(cx, cy, prismR, COLOR_FOCUS_FAINT, 1 * s);

		DrawFocusPoint(cx, cy, frameH);
	}

	//------------------------------------------------------------------------------------------------
	//! Autofocus point: corner brackets around the area the camera focuses on (Camera module, WP_Autofocus).
	//! Faint while the focus is held where it was, white while autofocus hunts, green once it locks.
	protected void DrawFocusPoint(float cx, float cy, float frameH)
	{
		if (!m_Camera)
			return;

		float s = m_fScale;
		float half = frameH * 0.5 * WP_Autofocus.FOCUS_AREA;
		float arm = half * 0.4;
		int color = COLOR_FOCUS_FAINT;
		float width = 1.5 * s;
		if (m_Camera.IsFocusLocked())
		{
			color = COLOR_GOOD;
			width = 2 * s;
		}
		else if (m_Camera.IsAutofocusing())
		{
			color = COLOR_FOCUS;
		}

		float x0 = cx - half;
		float x1 = cx + half;
		float y0 = cy - half;
		float y1 = cy + half;
		AddLine({x0, y0 + arm, x0, y0, x0 + arm, y0}, color, width, false);
		AddLine({x1 - arm, y0, x1, y0, x1, y0 + arm}, color, width, false);
		AddLine({x1, y1 - arm, x1, y1, x1 - arm, y1}, color, width, false);
		AddLine({x0 + arm, y1, x0, y1, x0, y1 - arm}, color, width, false);
	}

	//------------------------------------------------------------------------------------------------
	//! Left side bar: what the camera is set to.
	protected void DrawReadouts(int now)
	{
		float s = m_fScale;
		float barW = m_fFrameX0;
		float x = barW * 0.22;
		float y = m_fScreenH * 0.5 - 150 * s;

		bool blinkOn = (now / 350) % 2 == 0;

		// The value the adjust input (wheel, d-pad up/down) changes gets an underline; values the camera sets itself
		// (both in Auto, the shutter in Aperture priority, the aperture in Shutter priority) are drawn dimmer.
		WP_EExposureSetting selected = m_Camera.GetSelectedSetting();
		WP_EExposureMode mode = m_Camera.GetExposureMode();

		// Mode
		AddText(GetModeLabel(mode), x, y, 22 * s, COLOR_LED);
		if (selected == WP_EExposureSetting.MODE)
			AddUnderline(x, y + 26 * s, 60 * s);
		y += 40 * s;

		// Shutter speed and aperture, the two numbers that matter
		int shutterColor = COLOR_LED;
		if (!WP_Exposure.PlayerSetsShutter(mode))
			shutterColor = COLOR_LED_DIM;

		AddText(FormatShutter(m_Camera.GetShutterSpeed()), x, y, 40 * s, shutterColor);
		if (selected == WP_EExposureSetting.SHUTTER)
			AddUnderline(x, y + 44 * s, 80 * s);
		y += 52 * s;

		int apertureColor = COLOR_LED;
		if (!WP_Exposure.PlayerSetsAperture(mode))
			apertureColor = COLOR_LED_DIM;

		AddText(FormatAperture(m_Camera.GetAperture()), x, y, 40 * s, apertureColor);
		if (selected == WP_EExposureSetting.APERTURE)
			AddUnderline(x, y + 44 * s, 80 * s);
		y += 56 * s;

		AddText(string.Format("ISO %1", m_Camera.GetIso()), x, y, 20 * s, COLOR_LED_DIM);
		y += 28 * s;
		AddText(WP_LensData.GetName(m_Camera.GetLens()), x, y, 20 * s, COLOR_LED_DIM);
		y += 52 * s;

		// Frame counter: blinks when the roll is nearly out. The loaded roll item is the source of truth; the
		// count from the last shutter result covers the moment before the roll's replicated count catches up.
		int framesLeft = m_Camera.GetFramesLeftClient();
		if (framesLeft < 0)
			framesLeft = m_iFramesLeft;

		string frames = "--";
		int framesColor = COLOR_LED;
		if (framesLeft == 0)
		{
			frames = "E";
			framesColor = COLOR_WARN;
		}
		else if (framesLeft > 0)
		{
			frames = framesLeft.ToString();
			if (framesLeft <= WP_Settings.Get().m_iViewfinderLowFrames && !blinkOn)
				framesColor = COLOR_LED_DIM;
		}

		AddText(frames, x, y, 40 * s, framesColor);
		AddText("FR", x + 64 * s, y + 16 * s, 18 * s, COLOR_LED_DIM);
		y += 64 * s;

		// Status lights
		if (m_Camera.IsChangingRoll())
		{
			if (blinkOn)
				AddText("FILM", x, y, 22 * s, COLOR_WARN);
		}
		else if (m_Camera.IsSwappingLens())
		{
			if (blinkOn)
				AddText("LENS", x, y, 22 * s, COLOR_WARN);
		}
		else if (!m_Camera.IsFilmAdvanced())
		{
			AddText("ADV", x, y, 22 * s, COLOR_LED_DIM);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Right side bar: a swinging match needle between + and -, with a notch for correct exposure.
	protected void DrawMeter()
	{
		float s = m_fScale;
		float barW = m_fScreenW - m_fFrameX1;
		float pivotX = m_fScreenW - barW * 0.16;
		float pivotY = m_fScreenH * 0.5;
		float length = Math.Min(barW * 0.62, 170 * s);
		float maxAngle = 30 * Math.DEG2RAD;

		// Scale ticks at -2, -1, 0, +1, +2 stops (or whatever m_fMeterRangeEv says)
		for (int i = -2; i <= 2; i++)
		{
			float a = maxAngle * i / 2;
			float inner = length * 0.9;
			float outer = length * 1.0;
			if (i == 0)
				inner = length * 0.84;

			AddLine({pivotX - inner * Math.Cos(a), pivotY - inner * Math.Sin(a), pivotX - outer * Math.Cos(a), pivotY - outer * Math.Sin(a)}, COLOR_SCALE, 2 * s, false);
		}

		// Correct-exposure notch around the 0 tick
		int notchColor = COLOR_SCALE;
		if (m_Meter.IsCorrect())
			notchColor = COLOR_GOOD;

		float band = maxAngle * WP_Settings.Get().m_fMeterCorrectBandEv / WP_Settings.Get().m_fMeterRangeEv;
		float notchR = length * 1.06;
		AddLine({pivotX - notchR * Math.Cos(band), pivotY - notchR * Math.Sin(band), pivotX - notchR * Math.Cos(-band), pivotY - notchR * Math.Sin(-band)}, notchColor, 3 * s, false);

		// + over the top, - under the bottom
		float labelR = length * 1.08;
		AddText("+", pivotX - labelR * Math.Cos(maxAngle) - 10 * s, pivotY - labelR * Math.Sin(maxAngle) - 34 * s, 28 * s, COLOR_SCALE);
		AddText("-", pivotX - labelR * Math.Cos(maxAngle) - 7 * s, pivotY + labelR * Math.Sin(maxAngle) + 2 * s, 28 * s, COLOR_SCALE);

		// Needle
		float needleAngle = maxAngle * m_Meter.GetDeflection();
		float tip = length * 0.97;
		AddLine({pivotX, pivotY, pivotX - tip * Math.Cos(needleAngle), pivotY - tip * Math.Sin(needleAngle)}, COLOR_NEEDLE, 2.5 * s, false);
		AddDisc(pivotX, pivotY, 5 * s, COLOR_NEEDLE);
	}

	//------------------------------------------------------------------------------------------------
	protected void DrawMessage(int now)
	{
		if (m_sMessage.IsEmpty() || now > m_iMessageUntil)
			return;

		float s = m_fScale;
		float size = 26 * s;
		float cx = (m_fFrameX0 + m_fFrameX1) * 0.5;
		// Rough centring: the system font is close to 0.55 em per character in capitals
		float textW = m_sMessage.Length() * size * 0.55;
		AddText(m_sMessage, cx - textW * 0.5, m_fFrameY1 - 70 * s, size, m_iMessageColor);
	}

	//------------------------------------------------------------------------------------------------
	// Draw helpers
	//------------------------------------------------------------------------------------------------
	protected void AddRect(float x0, float y0, float x1, float y1, int color)
	{
		PolygonDrawCommand cmd = new PolygonDrawCommand();
		cmd.m_iColor = color;
		cmd.m_Vertices = {x0, y0, x1, y0, x1, y1, x0, y1};
		m_aCommands.Insert(cmd);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddLine(array<float> vertices, int color, float width, bool closed)
	{
		LineDrawCommand cmd = new LineDrawCommand();
		cmd.m_iColor = color;
		cmd.m_Vertices = vertices;
		cmd.m_fWidth = width;
		cmd.m_bShouldEnclose = closed;
		m_aCommands.Insert(cmd);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddCircle(float cx, float cy, float radius, int color, float width)
	{
		array<float> vertices = {};
		m_wCanvas.TessellateCircle(Vector(cx, cy, 0), radius, 48, vertices);
		AddLine(vertices, color, width, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddDisc(float cx, float cy, float radius, int color)
	{
		PolygonDrawCommand cmd = new PolygonDrawCommand();
		cmd.m_iColor = color;
		cmd.m_Vertices = {};
		m_wCanvas.TessellateCircle(Vector(cx, cy, 0), radius, 16, cmd.m_Vertices);
		m_aCommands.Insert(cmd);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddUnderline(float x, float y, float width)
	{
		AddLine({x, y, x + width, y}, COLOR_LED, 2 * m_fScale, false);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddText(string text, float x, float y, float size, int color)
	{
		TextDrawCommand cmd = new TextDrawCommand();
		cmd.m_iColor = color;
		cmd.m_sText = text;
		cmd.m_Position = Vector(x, y, 0);
		cmd.m_fSize = size;
		cmd.m_iFontPropertiesId = -1; // system font
		m_aCommands.Insert(cmd);
	}

	//------------------------------------------------------------------------------------------------
	// Formatting
	//------------------------------------------------------------------------------------------------
	//! Shutter speed the way a camera shows it: 250 for 1/250 s, 2" for two seconds.
	static string FormatShutter(float seconds)
	{
		if (seconds <= 0)
			return "--";

		if (seconds >= 0.7)
		{
			int wholeSeconds = Math.Round(seconds);
			return string.Format("%1\"", wholeSeconds);
		}

		// Snap to the nearest marked speed so odd auto values still read like a dial
		array<int> marked = {2, 4, 8, 15, 30, 60, 125, 250, 500, 1000, 2000};
		float denom = 1 / seconds;
		int best = marked[0];
		float bestDiff = float.MAX;
		foreach (int m : marked)
		{
			float diff = Math.AbsFloat(Math.Log2(m / denom));
			if (diff < bestDiff)
			{
				bestDiff = diff;
				best = m;
			}
		}

		return best.ToString();
	}

	//------------------------------------------------------------------------------------------------
	static string FormatAperture(float fNumber)
	{
		if (fNumber <= 0)
			return "f--";

		if (fNumber >= 10)
		{
			int whole = Math.Round(fNumber);
			return "f" + whole.ToString();
		}

		return "f" + fNumber.ToString(-1, 1);
	}

	//------------------------------------------------------------------------------------------------
	static string GetModeLabel(WP_EExposureMode mode)
	{
		switch (mode)
		{
			case WP_EExposureMode.AUTO: return "AUTO";
			case WP_EExposureMode.APERTURE_PRIORITY: return "A";
			case WP_EExposureMode.SHUTTER_PRIORITY: return "S";
			case WP_EExposureMode.MANUAL: return "M";
		}

		return string.Empty;
	}
}
