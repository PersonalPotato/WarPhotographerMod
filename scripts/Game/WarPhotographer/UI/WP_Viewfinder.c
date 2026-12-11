// War Photographer: the SLR viewfinder overlay (plan: "Raise: aim-down-sights brings the viewfinder up with a framing
// overlay and meter needle").
// Owned by: UI. Client only.
//
// Replaces the binocular look while the camera is raised: the stock 2D optics HUD (round binocular mask, reticle,
// blur) is hidden and a clean, thin-line finder is drawn instead on one CanvasWidget (look agreed with Simon from a
// reference picture, 10 Dec 2026):
//   - a 3:2 film frame (2:3 while WP_CameraComponent.IsPortrait()) with a thin white border, between solid black
//     strips that carry the readouts; the rectangle comes from WP_FilmFrame, which Capture crops with too
//   - top bar inside the frame: mode (AUTO / A / S / M), shutter, aperture, ISO, and frames left at the right with a
//     film cassette mark; the value the adjust input changes is underlined, values the camera sets itself are dimmer
//   - large corner brackets around the middle of the frame and the small autofocus square (green once focus locks);
//     the square follows the locked subject while you reframe and goes back to the centre when the lock ends
//   - an exposure scale from -3 to +3 along the bottom with a marker (WP_LightMeter keeps the marker's motion smooth)
//   - a short blackout when the shutter fires (mirror slap) and short messages ("OUT OF FILM") above the scale. When
//     Capture takes a real image the blackout waits until the screenshot is done (WP_ShutterBlackout), so it is never
//     in the photo
// Everything is created from script, so there is no .layout file to keep in sync.
//
// Driven by the camera component's static invokers (Camera module): focus changed, shutter fired, state changed.
// WP_ViewfinderComponent on the camera prefab calls EnsureHooked() so the subscription exists before the first raise.

class WP_Viewfinder
{
	protected static const int SORT_ORDER = 50;

	// Colours (ARGB)
	protected static const int COLOR_MASK = 0xFF040404;
	protected static const int COLOR_LINE = 0xFFFFFFFF;
	protected static const int COLOR_TEXT = 0xFFFFFFFF;
	protected static const int COLOR_TEXT_DIM = 0x8CFFFFFF;
	protected static const int COLOR_GRID = 0x30FFFFFF;
	protected static const int COLOR_GOOD = 0xFF3CE05A;
	protected static const int COLOR_WARN = 0xFFFF5A3C;
	//! Dark edge under every line and text. Opaque on purpose: the photo look's exposure shift also reaches the UI
	//! overlay (PC test, 10 Dec 2026), and only a fully opaque black stays black once it is brightened.
	protected static const int COLOR_OUTLINE = 0xFF000000;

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

	protected ref WP_ShutterBlackout m_Blackout = new WP_ShutterBlackout();
	protected string m_sMessage;
	protected int m_iMessageColor;
	protected int m_iMessageUntil;

	protected SCR_InfoDisplay m_OpticsDisplay;

	//! Where the autofocus square is drawn, in canvas pixels; eased towards the tracked subject or the centre.
	protected float m_fAfX = -1;
	protected float m_fAfY = -1;

	// Layout in canvas pixels, recomputed when the screen size changes
	protected float m_fScreenW;
	protected float m_fScreenH;
	protected float m_fFrameX0;
	protected float m_fFrameY0;
	protected float m_fFrameX1;
	protected float m_fFrameY1;
	protected float m_fScale;	//!< screen height / 1080
	protected bool m_bPortrait;	//!< orientation the layout was built for
	//! Width the readouts are spread over: the landscape frame's, so they don't move when the camera turns portrait.
	protected float m_fBarX0;
	protected float m_fBarX1;
	protected bool m_bHiddenForCapture;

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
	//! For Capture: hide the overlay (frame lines, readouts and black strips) for the frames of a screenshot, so the
	//! photo is the clean view with the photo look still on. Call with false once the file exists. The stock
	//! binocular HUD stays hidden either way. Safe to call while the viewfinder is down.
	static void SetHiddenForCapture(bool hidden)
	{
		WP_Viewfinder viewfinder = Get();
		viewfinder.m_bHiddenForCapture = hidden;
		if (viewfinder.m_wRoot && hidden)
			viewfinder.m_wRoot.SetVisible(false);

		// A blackout due now waits for the grab to finish, then flashes: black in the finder would be black in the photo
		WP_Settings settings = WP_Settings.Get();
		int now = System.GetTickCount();
		bool waited = viewfinder.m_Blackout.IsWaitingForCapture();
		viewfinder.m_Blackout.SetHiddenForCapture(hidden, now, settings.m_iViewfinderBlackoutAfterCaptureMs, settings.m_iViewfinderBlackoutLateMs);
		if (!hidden && waited)
			WP_Log.Debug(string.Format("Viewfinder: shutter blackout after capture: %1", viewfinder.m_Blackout.IsDark(now)));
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
			viewfinder.m_iMessageColor = COLOR_TEXT;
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

		// Capture() runs right after this event in the same frame; if it takes an image, the blackout moves to after it
		m_Blackout.Fire(System.GetTickCount(), WP_Settings.Get().m_iViewfinderBlackoutMs);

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
		m_fAfX = -1;
		m_fAfY = -1;
		m_Blackout.Reset();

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
		bool hide = menuOpen || m_bHiddenForCapture;
		m_wRoot.SetVisible(!hide);
		if (hide)
			return;

		Draw(now, dt);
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

		bool portrait = m_Camera && m_Camera.IsPortrait();
		if (w == m_fScreenW && h == m_fScreenH && portrait == m_bPortrait)
			return;

		m_fScreenW = w;
		m_fScreenH = h;
		m_fScale = h / 1080;
		m_bPortrait = portrait;

		// 3:2 or 2:3 image between solid black strips for the readouts, like the data display under a real finder
		// image. The readouts sit on opaque black, which the exposure shift can't brighten, so they read at any
		// exposure. WP_FilmFrame is the one place the rectangle is worked out; Capture crops with the same call.
		float fx, fy, fw, fh;
		WP_FilmFrame.GetRectF(portrait, w, h, fx, fy, fw, fh);
		m_fFrameX0 = fx;
		m_fFrameX1 = fx + fw;
		m_fFrameY0 = fy;
		m_fFrameY1 = fy + fh;

		WP_FilmFrame.GetRectF(false, w, h, fx, fy, fw, fh);
		m_fBarX0 = fx;
		m_fBarX1 = fx + fw;

		m_fAfX = -1;
		m_fAfY = -1;
	}

	//------------------------------------------------------------------------------------------------
	protected void Draw(int now, float dt)
	{
		if (!m_wCanvas)
			return;

		UpdateLayout();
		m_aCommands.Clear();

		float w = m_fScreenW;
		float h = m_fScreenH;
		float s = m_fScale;

		// Mirror blackout covers everything (never while hidden for a capture; Tick doesn't draw then either)
		if (m_Blackout.IsDark(now))
		{
			AddRect(0, 0, w, h, COLOR_MASK);
			m_wCanvas.SetDrawCommands(m_aCommands);
			return;
		}

		// Outside the film frame
		if (m_fFrameX0 > 0)
		{
			AddRect(0, 0, m_fFrameX0, h, COLOR_MASK);
			AddRect(m_fFrameX1, 0, w, h, COLOR_MASK);
		}

		if (m_fFrameY0 > 0)
		{
			AddRect(m_fFrameX0, 0, m_fFrameX1, m_fFrameY0, COLOR_MASK);
			AddRect(m_fFrameX0, m_fFrameY1, m_fFrameX1, h, COLOR_MASK);
		}

		// Thin border, inset a little so it is never clipped by the screen edge
		float inset = 3 * s;
		AddLine({m_fFrameX0 + inset, m_fFrameY0 + inset, m_fFrameX1 - inset, m_fFrameY0 + inset, m_fFrameX1 - inset, m_fFrameY1 - inset, m_fFrameX0 + inset, m_fFrameY1 - inset}, COLOR_LINE, 2 * s, true);

		DrawGrid();
		DrawBrackets();
		DrawFocusPoint(dt);
		DrawTopBar(now);
		DrawExposureScale(now);
		DrawMessage(now);

		m_wCanvas.SetDrawCommands(m_aCommands);
	}

	//------------------------------------------------------------------------------------------------
	//! Optional rule-of-thirds grid (WP_Settings.m_bViewfinderGrid).
	protected void DrawGrid()
	{
		if (!WP_Settings.Get().m_bViewfinderGrid)
			return;

		float s = m_fScale;
		float frameW = m_fFrameX1 - m_fFrameX0;
		float frameH = m_fFrameY1 - m_fFrameY0;
		for (int i = 1; i <= 2; i++)
		{
			float gx = m_fFrameX0 + frameW * i / 3;
			float gy = m_fFrameY0 + frameH * i / 3;
			AddLine({gx, m_fFrameY0, gx, m_fFrameY1}, COLOR_GRID, 1 * s, false);
			AddLine({m_fFrameX0, gy, m_fFrameX1, gy}, COLOR_GRID, 1 * s, false);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Large corner brackets marking the middle of the frame.
	protected void DrawBrackets()
	{
		float s = m_fScale;
		float frameW = m_fFrameX1 - m_fFrameX0;
		float frameH = m_fFrameY1 - m_fFrameY0;
		float cx = (m_fFrameX0 + m_fFrameX1) * 0.5;
		float cy = (m_fFrameY0 + m_fFrameY1) * 0.5;

		WP_Settings settings = WP_Settings.Get();
		float halfW = frameW * settings.m_fViewfinderBracketWidth * 0.5;
		float halfH = frameH * settings.m_fViewfinderBracketHeight * 0.5;
		if (m_bPortrait)
		{
			// Same shape of box as in landscape, turned with the frame
			halfW = frameW * settings.m_fViewfinderBracketHeight * 0.5;
			halfH = frameH * settings.m_fViewfinderBracketWidth * 0.5;
		}
		float arm = Math.Min(halfW, halfH) * 0.25;
		float width = 3 * s;

		float x0 = cx - halfW;
		float x1 = cx + halfW;
		float y0 = cy - halfH;
		float y1 = cy + halfH;
		AddLine({x0, y0 + arm, x0, y0, x0 + arm, y0}, COLOR_LINE, width, false);
		AddLine({x1 - arm, y0, x1, y0, x1, y0 + arm}, COLOR_LINE, width, false);
		AddLine({x1, y1 - arm, x1, y1, x1 - arm, y1}, COLOR_LINE, width, false);
		AddLine({x0 + arm, y1, x0, y1, x0, y1 - arm}, COLOR_LINE, width, false);
	}

	//------------------------------------------------------------------------------------------------
	//! Autofocus square, the size of the area the camera focuses on (WP_Autofocus.FOCUS_AREA).
	//! White, green once autofocus locks.
	//! While the camera holds focus on a subject, the square sits on that subject on screen.
	protected void DrawFocusPoint(float dt)
	{
		if (!m_Camera)
			return;

		float s = m_fScale;
		float frameH = m_fFrameY1 - m_fFrameY0;
		float half = frameH * 0.5 * WP_Autofocus.FOCUS_AREA;

		float targetX = (m_fFrameX0 + m_fFrameX1) * 0.5;
		float targetY = (m_fFrameY0 + m_fFrameY1) * 0.5;
		float subjectX, subjectY;
		if (GetTrackedSubjectOnScreen(half, subjectX, subjectY))
		{
			targetX = subjectX;
			targetY = subjectY;
		}

		// Ease so projection jitter and the jump back to centre don't look jumpy
		if (m_fAfX < 0)
		{
			m_fAfX = targetX;
			m_fAfY = targetY;
		}
		else
		{
			float blend = 1 - Math.Pow(2, -dt * WP_Settings.Get().m_fViewfinderTrackRate);
			m_fAfX = Math.Lerp(m_fAfX, targetX, blend);
			m_fAfY = Math.Lerp(m_fAfY, targetY, blend);
		}

		// White, green once focus locks (Simon, 10 Dec 2026)
		int color = COLOR_LINE;
		float width = 2.5 * s;
		if (m_Camera.IsFocusLocked() || m_Camera.GetFocusSubject())
		{
			color = COLOR_GOOD;
			width = 3 * s;
		}

		AddLine({m_fAfX - half, m_fAfY - half, m_fAfX + half, m_fAfY - half, m_fAfX + half, m_fAfY + half, m_fAfX - half, m_fAfY + half}, color, width, true);
	}

	//------------------------------------------------------------------------------------------------
	//! Screen position of the subject the camera holds focus on, if there is one and it is inside the frame.
	protected bool GetTrackedSubjectOnScreen(float margin, out float x, out float y)
	{
		if (!WP_Settings.Get().m_bViewfinderTrackSubject)
			return false;

		IEntity subject = m_Camera.GetFocusSubject();
		if (!subject)
			return false;

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace)
			return false;

		vector screen = workspace.ProjWorldToScreenNative(m_Camera.GetFocusSubjectPoint(), GetGame().GetWorld());
		if (screen[2] <= 0)
			return false; // behind the camera

		x = screen[0];
		y = screen[1];
		return x > m_fFrameX0 + margin && x < m_fFrameX1 - margin && y > m_fFrameY0 + margin && y < m_fFrameY1 - margin;
	}

	//------------------------------------------------------------------------------------------------
	//! Top bar in the black strip above the image: mode, shutter, aperture, ISO, and frames left at the right.
	protected void DrawTopBar(int now)
	{
		float s = m_fScale;
		float barW = m_fBarX1 - m_fBarX0;
		float y = m_fFrameY0 - 52 * s;
		float size = 34 * s;
		bool blinkOn = (now / 350) % 2 == 0;

		// The value the adjust input (wheel, d-pad up/down) changes gets an underline; values the camera sets itself
		// (both in Auto, the shutter in Aperture priority, the aperture in Shutter priority) are drawn dimmer.
		WP_EExposureSetting selected = m_Camera.GetSelectedSetting();
		WP_EExposureMode mode = m_Camera.GetExposureMode();

		// Mode: large, at the left
		float modeX = m_fBarX0 + barW * 0.035;
		string modeLabel = GetModeLabel(mode);
		AddText(modeLabel, modeX, y - 6 * s, 40 * s, COLOR_TEXT);
		if (selected == WP_EExposureSetting.MODE)
			AddUnderline(modeX, y + 40 * s, EstimateTextWidth(modeLabel, 40 * s));

		// Shutter speed
		int shutterColor = COLOR_TEXT;
		if (!WP_Exposure.PlayerSetsShutter(mode))
			shutterColor = COLOR_TEXT_DIM;

		float shutterX = m_fBarX0 + barW * 0.24;
		string shutter = FormatShutter(m_Camera.GetShutterSpeed());
		AddText(shutter, shutterX, y, size, shutterColor);
		if (selected == WP_EExposureSetting.SHUTTER)
			AddUnderline(shutterX, y + 40 * s, EstimateTextWidth(shutter, size));

		// Aperture
		int apertureColor = COLOR_TEXT;
		if (!WP_Exposure.PlayerSetsAperture(mode))
			apertureColor = COLOR_TEXT_DIM;

		float apertureX = m_fBarX0 + barW * 0.42;
		string aperture = FormatAperture(m_Camera.GetAperture());
		AddText(aperture, apertureX, y, size, apertureColor);
		if (selected == WP_EExposureSetting.APERTURE)
			AddUnderline(apertureX, y + 40 * s, EstimateTextWidth(aperture, size));

		// Film speed (fixed per roll)
		AddText(string.Format("ISO %1", m_Camera.GetIso()), m_fBarX0 + barW * 0.59, y, size, COLOR_TEXT);

		// Frames left, with a film cassette mark where a digital camera shows its battery. Blinks when nearly out.
		// The loaded roll is the source of truth; the last shutter result covers the moment before it replicates.
		int framesLeft = m_Camera.GetFramesLeftClient();
		if (framesLeft < 0)
			framesLeft = m_iFramesLeft;

		string frames = "--";
		int framesColor = COLOR_TEXT;
		if (framesLeft == 0)
		{
			frames = "E";
			framesColor = COLOR_WARN;
		}
		else if (framesLeft > 0)
		{
			frames = framesLeft.ToString();
			if (framesLeft <= WP_Settings.Get().m_iViewfinderLowFrames)
			{
				framesColor = COLOR_WARN;
				if (!blinkOn)
					framesColor = COLOR_TEXT_DIM;
			}
		}

		float cassetteX = m_fBarX0 + barW * 0.80;
		DrawCassette(cassetteX, y + 6 * s, framesColor);
		AddText(frames, cassetteX + 62 * s, y, size, framesColor);

		// Status left of the frame counter: changing film, changing lens, film not wound on
		string status;
		int statusColor = COLOR_WARN;
		if (m_Camera.IsChangingRoll())
			status = "FILM";
		else if (m_Camera.IsSwappingLens())
			status = "LENS";
		else if (!m_Camera.IsFilmAdvanced())
		{
			status = "ADV";
			statusColor = COLOR_TEXT_DIM;
		}

		if (!status.IsEmpty() && (blinkOn || statusColor == COLOR_TEXT_DIM))
			AddText(status, cassetteX - 80 * s, y + 6 * s, 24 * s, statusColor);
	}

	//------------------------------------------------------------------------------------------------
	//! Small outline of a 35mm film cassette: the body and the spool end sticking out on the left.
	protected void DrawCassette(float x, float y, int color)
	{
		float s = m_fScale;
		float width = 2 * s;
		float bodyX = x + 8 * s;
		AddLine({bodyX, y, bodyX + 42 * s, y, bodyX + 42 * s, y + 24 * s, bodyX, y + 24 * s}, color, width, true);
		AddLine({x, y + 6 * s, bodyX, y + 6 * s, bodyX, y + 18 * s, x, y + 18 * s}, color, width, true);
		// Film leader out of the slot
		AddRect(bodyX + 30 * s, y + 4 * s, bodyX + 38 * s, y + 20 * s, color);
	}

	//------------------------------------------------------------------------------------------------
	//! Exposure scale under the image: -3 .. +3 stops with ticks, and a marker under the reading.
	protected void DrawExposureScale(int now)
	{
		float s = m_fScale;
		float barW = m_fBarX1 - m_fBarX0;
		float cx = (m_fBarX0 + m_fBarX1) * 0.5;
		float halfSpan = barW * 0.29;
		int stops = Math.Round(WP_Settings.Get().m_fMeterRangeEv);
		if (stops < 1)
			stops = 1;

		// In the black strip under the image
		float labelY = m_fFrameY1 + 8 * s;
		float tickY0 = m_fFrameY1 + 46 * s;
		float tickY1 = m_fFrameY1 + 58 * s;
		float markerY = m_fFrameY1 + 64 * s;
		float labelSize = 28 * s;

		for (int i = -stops; i <= stops; i++)
		{
			float tx = cx + halfSpan * i / stops;
			string label = i.ToString();
			if (i > 0)
				label = "+" + label;

			AddText(label, tx - EstimateTextWidth(label, labelSize) * 0.5, labelY, labelSize, COLOR_TEXT);
			AddLine({tx, tickY0, tx, tickY1}, COLOR_TEXT, 2 * s, false);
		}

		// Marker: past the end of the scale it sits on the end mark and blinks
		float deflection = m_Meter.GetDeflection();
		bool offScale = Math.AbsFloat(deflection) > 1;
		deflection = Math.Clamp(deflection, -1, 1);
		if (offScale && (now / 250) % 2 == 1)
			return;

		float mx = cx + halfSpan * deflection;
		float half = 5 * s;
		int markerColor = COLOR_TEXT;
		if (m_Meter.IsCorrect())
			markerColor = COLOR_GOOD;

		AddRect(mx - half, markerY, mx + half, markerY + 2 * half, markerColor);
	}

	//------------------------------------------------------------------------------------------------
	protected void DrawMessage(int now)
	{
		if (m_sMessage.IsEmpty() || now > m_iMessageUntil)
			return;

		float s = m_fScale;
		float size = 30 * s;
		float cx = (m_fFrameX0 + m_fFrameX1) * 0.5;
		AddText(m_sMessage, cx - EstimateTextWidth(m_sMessage, size) * 0.5, m_fFrameY1 - 70 * s, size, m_iMessageColor);
	}

	//------------------------------------------------------------------------------------------------
	//! Rough text width for centring and underlines: the system font is close to 0.55 em per character.
	protected float EstimateTextWidth(string text, float size)
	{
		return text.Length() * size * 0.55;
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
		float outline = WP_Settings.Get().m_fViewfinderOutline * m_fScale;
		if (outline > 0)
		{
			LineDrawCommand under = new LineDrawCommand();
			under.m_iColor = COLOR_OUTLINE;
			under.m_Vertices = vertices;
			under.m_fWidth = width + 2 * outline;
			under.m_fOutlineWidth = 0;
			under.m_bShouldEnclose = closed;
			m_aCommands.Insert(under);
		}

		LineDrawCommand cmd = new LineDrawCommand();
		cmd.m_iColor = color;
		cmd.m_Vertices = vertices;
		cmd.m_fWidth = width;
		cmd.m_fOutlineWidth = 0;
		cmd.m_bShouldEnclose = closed;
		m_aCommands.Insert(cmd);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddUnderline(float x, float y, float width)
	{
		AddLine({x, y, x + width, y}, COLOR_TEXT, 2 * m_fScale, false);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddText(string text, float x, float y, float size, int color)
	{
		// Dark copy underneath, offset a little, as a drop shadow (TextDrawCommand has no outline of its own)
		float offset = Math.Max(1, WP_Settings.Get().m_fViewfinderOutline * m_fScale);
		TextDrawCommand shadow = new TextDrawCommand();
		shadow.m_iColor = COLOR_OUTLINE;
		shadow.m_sText = text;
		shadow.m_Position = Vector(x + offset, y + offset, 0);
		shadow.m_fSize = size;
		shadow.m_iFontPropertiesId = -1;
		m_aCommands.Insert(shadow);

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
	//! Shutter speed as a fraction, 1/250, snapped to the nearest marked speed; whole seconds as 2".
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
		array<int> marked = {2, 4, 8, 15, 30, 60, 125, 250, 500, 1000, 2000, 4000, 8000};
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

		return "1/" + best.ToString();
	}

	//------------------------------------------------------------------------------------------------
	//! Aperture as F5.6, whole numbers from F10 up (F11, F16).
	static string FormatAperture(float fNumber)
	{
		if (fNumber <= 0)
			return "F--";

		if (fNumber >= 10)
		{
			int whole = Math.Round(fNumber);
			return "F" + whole.ToString();
		}

		return "F" + fNumber.ToString(-1, 1);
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
