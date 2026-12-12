// War Photographer: debug screen with every photo taken on this machine this session. F7 opens and closes it.
// Owned by: Debug (playtest tooling). Diag builds only.
//
// Shows the stored image of each shot straight after the shutter, filed or not, with its score breakdown. Nothing here
// touches filing or scoring. Arrow keys (or the d-pad) move between photos; F7, Esc or B close it.
//
// The network layer calls NoteShot() when the server answers a shutter press. Images come from WP_CaptureService, and
// one that is still being processed appears by itself when it is ready.

#ifdef ENABLE_DIAG
modded class SCR_BaseGameMode
{
	override void OnGameStart()
	{
		super.OnGameStart();

		if (!System.IsConsoleApp())
			WP_PhotoDebugMenu.Get().Listen();
	}
}

class WP_PhotoDebugShot
{
	int m_iShotId;
	int m_iPhotoId;
	string m_sBreakdown;
}

class WP_PhotoDebugMenu
{
	protected static const string ACTION_TOGGLE = "WP_DebugPhotos";
	protected static const string INPUT_CONTEXT = "WP_PhotoDebugContext";
	protected static const int SORT_ORDER = 950;
	protected static const int STRIP = 7;
	protected static const int TOGGLE_GUARD_MS = 250;

	protected static const int COLOR_BACKDROP = 0xF20D0D0E;
	protected static const int COLOR_FRAME = 0xFF1E1C19;
	protected static const int COLOR_TEXT = 0xFFE8E4DA;
	protected static const int COLOR_TEXT_SOFT = 0xFF9A958A;
	protected static const int COLOR_FOCUS = 0xFFD9A441;

	protected static ref WP_PhotoDebugMenu s_Instance;

	protected BaseWorld m_World;
	protected ref array<ref WP_PhotoDebugShot> m_aShots = {};
	protected int m_iFocused;
	protected int m_iShownReady;		//!< images ready when the screen was last drawn
	protected int m_iShownShots;
	protected int m_iToggledAt;
	protected Widget m_wRoot;
	protected IEntity m_LockedCharacter;

	//------------------------------------------------------------------------------------------------
	static WP_PhotoDebugMenu Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_Instance.m_World != world)
		{
			if (s_Instance)
				s_Instance.Shutdown();

			s_Instance = new WP_PhotoDebugMenu();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! Client: the server accepted a shot (photoId > 0). shotId is this machine's image for it, 0 or less if none.
	static void NoteShot(int photoId, int shotId, string breakdown)
	{
		if (photoId <= 0 || System.IsConsoleApp())
			return;

		WP_PhotoDebugShot shot = new WP_PhotoDebugShot();
		shot.m_iPhotoId = photoId;
		shot.m_iShotId = shotId;
		shot.m_sBreakdown = breakdown;
		Get().m_aShots.Insert(shot);
	}

	//------------------------------------------------------------------------------------------------
	void Listen()
	{
		InputManager input = GetGame().GetInputManager();
		if (!input)
			return;

		input.RemoveActionListener(ACTION_TOGGLE, EActionTrigger.DOWN, OnToggle);
		input.AddActionListener(ACTION_TOGGLE, EActionTrigger.DOWN, OnToggle);
		WP_Log.Info("Debug photo menu ready (F7).");
	}

	//------------------------------------------------------------------------------------------------
	protected void Shutdown()
	{
		Close();
		InputManager input = GetGame().GetInputManager();
		if (input)
			input.RemoveActionListener(ACTION_TOGGLE, EActionTrigger.DOWN, OnToggle);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnToggle(float value = 0, EActionTrigger reason = 0)
	{
		// Opening switches input context with the key still down; don't let that close it again
		int now = System.GetTickCount();
		if (now - m_iToggledAt < TOGGLE_GUARD_MS)
			return;

		m_iToggledAt = now;
		if (m_wRoot)
			Close();
		else
			Open();
	}

	//------------------------------------------------------------------------------------------------
	protected void Open()
	{
		if (WP_ContactSheetUI.IsOpen() || WP_FrontPageUI.IsOpen())
			return;

		m_iFocused = m_aShots.Count() - 1;
		if (m_iFocused < 0)
			m_iFocused = 0;

		Draw();
		if (!m_wRoot)
			return;

		LockControls(true);
		InputManager input = GetGame().GetInputManager();
		input.AddActionListener("MenuLeft", EActionTrigger.DOWN, OnLeft);
		input.AddActionListener("MenuRight", EActionTrigger.DOWN, OnRight);
		input.AddActionListener("MenuBack", EActionTrigger.DOWN, OnBack);
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
		WP_Log.Info(string.Format("Debug photo menu: %1 photos, %2 images", m_aShots.Count(), CountReady()));
	}

	//------------------------------------------------------------------------------------------------
	protected void Close()
	{
		if (!m_wRoot)
			return;

		m_wRoot.RemoveFromHierarchy();
		m_wRoot = null;
		LockControls(false);
		GetGame().GetCallqueue().Remove(Tick);
		InputManager input = GetGame().GetInputManager();
		if (!input)
			return;

		input.RemoveActionListener("MenuLeft", EActionTrigger.DOWN, OnLeft);
		input.RemoveActionListener("MenuRight", EActionTrigger.DOWN, OnRight);
		input.RemoveActionListener("MenuBack", EActionTrigger.DOWN, OnBack);
	}

	//------------------------------------------------------------------------------------------------
	protected void Tick()
	{
		IEntity controlled = SCR_PlayerController.GetLocalControlledEntity();
		if (WP_FrontPageUI.IsOpen() || (m_LockedCharacter && controlled != m_LockedCharacter))
		{
			Close();
			return;
		}

		// A context without the Overlay flag: the game's own keys stay off while this is up
		GetGame().GetInputManager().ActivateContext(INPUT_CONTEXT);

		if (m_aShots.Count() != m_iShownShots || CountReady() != m_iShownReady)
			Draw();
	}

	//------------------------------------------------------------------------------------------------
	protected int CountReady()
	{
		int ready;
		WP_CaptureService capture = WP_CaptureService.Get();
		foreach (WP_PhotoDebugShot shot : m_aShots)
		{
			if (!capture.GetImagePath(shot.m_iShotId).IsEmpty())
				ready++;
		}

		return ready;
	}

	//------------------------------------------------------------------------------------------------
	protected void MoveFocus(int delta)
	{
		if (m_aShots.IsEmpty())
			return;

		m_iFocused = Math.ClampInt(m_iFocused + delta, 0, m_aShots.Count() - 1);
		Draw();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnLeft(float value = 0, EActionTrigger reason = 0)
	{
		MoveFocus(-1);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnRight(float value = 0, EActionTrigger reason = 0)
	{
		MoveFocus(1);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnBack(float value = 0, EActionTrigger reason = 0)
	{
		Close();
	}

	//------------------------------------------------------------------------------------------------
	protected void Draw()
	{
		if (m_wRoot)
			m_wRoot.RemoveFromHierarchy();

		m_wRoot = null;
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace)
			return;

		m_wRoot = workspace.CreateWidgetInWorkspace(WidgetType.FrameWidgetTypeID, 0, 0, 100, 100, WidgetFlags.VISIBLE, Color.FromInt(Color.WHITE), SORT_ORDER);
		if (!m_wRoot)
			return;

		m_iShownShots = m_aShots.Count();
		m_iShownReady = CountReady();

		WP_UIHelper.FillParent(m_wRoot);
		m_wRoot.SetZOrder(SORT_ORDER);
		Widget backdrop = WP_UIHelper.CreateRect(m_wRoot, COLOR_BACKDROP);
		WP_UIHelper.FillParent(backdrop);

		float refW = workspace.DPIUnscale(workspace.GetWidth());
		float refH = workspace.DPIUnscale(workspace.GetHeight());
		float s = refH / 1080;
		float margin = 40 * s;
		float innerW = refW - 2 * margin;

		string title = string.Format("DEBUG: PHOTOS THIS SESSION   %1 / %2", m_iFocused + 1, m_iShownShots);
		if (m_iShownShots == 0)
			title = "DEBUG: PHOTOS THIS SESSION";

		TextWidget titleText = WP_UIHelper.CreateText(m_wRoot, title, WP_UIHelper.FONT_HEADLINE, 30 * s, COLOR_TEXT);
		WP_UIHelper.Place(titleText, margin, 24 * s, innerW * 0.6, 40 * s);

		TextWidget hint = WP_UIHelper.CreateText(m_wRoot, "LEFT / RIGHT: browse     F7 or ESC: close", WP_UIHelper.FONT_CONDENSED, 20 * s, COLOR_TEXT_SOFT);
		WP_UIHelper.Place(hint, margin + innerW * 0.6, 32 * s, innerW * 0.4, 28 * s);
		hint.SetFlags(WidgetFlags.RALIGN);

		float bigY = 76 * s;
		float bigH = 760 * s;
		if (m_iShownShots == 0)
		{
			TextWidget empty = WP_UIHelper.CreateText(m_wRoot, "No photos yet. Take one and it shows up here.", WP_UIHelper.FONT_BODY, 28 * s, COLOR_TEXT_SOFT);
			WP_UIHelper.Place(empty, margin, bigY + bigH * 0.5, innerW, 40 * s);
			empty.SetFlags(WidgetFlags.CENTER);
			return;
		}

		WP_PhotoDebugShot focused = m_aShots[m_iFocused];
		DrawPhoto(focused, margin, bigY, innerW, bigH, 26 * s, false);

		string breakdown = focused.m_sBreakdown;
		if (breakdown.IsEmpty())
			breakdown = "Photo #" + focused.m_iPhotoId.ToString();

		TextWidget scores = WP_UIHelper.CreateText(m_wRoot, breakdown, WP_UIHelper.FONT_CONDENSED, 19 * s, COLOR_TEXT, true);
		WP_UIHelper.Place(scores, margin, bigY + bigH + 10 * s, innerW, 54 * s);
		scores.SetFlags(WidgetFlags.CENTER);

		// The strip along the bottom, scrolled to keep the focused photo in view
		int first = Math.ClampInt(m_iFocused - STRIP / 2, 0, Math.Max(m_iShownShots - STRIP, 0));
		float gap = 14 * s;
		float cellH = 130 * s;
		float cellW = cellH * 1.5;
		float stripW = STRIP * cellW + (STRIP - 1) * gap;
		float stripX = (refW - stripW) * 0.5;
		float stripY = refH - cellH - 28 * s;
		for (int i = 0; i < STRIP; i++)
		{
			int index = first + i;
			if (index >= m_iShownShots)
				break;

			float cellX = stripX + i * (cellW + gap);
			if (index == m_iFocused)
			{
				Widget ring = WP_UIHelper.CreateRect(m_wRoot, COLOR_FOCUS);
				WP_UIHelper.Place(ring, cellX - 4 * s, stripY - 4 * s, cellW + 8 * s, cellH + 8 * s);
			}

			DrawPhoto(m_aShots[index], cellX, stripY, cellW, cellH, 13 * s, true);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! One photo fitted inside the box, whichever way up it was taken. backed draws the box behind it.
	protected void DrawPhoto(notnull WP_PhotoDebugShot shot, float x, float y, float w, float h, float textSize, bool backed)
	{
		if (backed)
		{
			Widget back = WP_UIHelper.CreateRect(m_wRoot, COLOR_FRAME);
			WP_UIHelper.Place(back, x, y, w, h);
		}

		WP_CaptureService capture = WP_CaptureService.Get();
		string path = capture.GetImagePath(shot.m_iShotId);
		string note = "No image";
		if (path.IsEmpty())
		{
			if (capture.IsShotInProgress(shot.m_iShotId))
				note = "Developing...";
		}
		else
		{
			ImageWidget image = WP_UIHelper.CreateRect(m_wRoot, 0xFFFFFFFF, 1);
			if (image && image.LoadImageTexture(0, path, false, true) && image.SetImage(0))
			{
				int imageW;
				int imageH;
				image.GetImageSize(0, imageW, imageH);
				float aspect = 1.5;
				if (imageW > 0 && imageH > 0)
				{
					aspect = imageW;
					aspect = aspect / imageH;
				}

				float fitW = Math.Min(w, h * aspect);
				float fitH = fitW / aspect;
				WP_UIHelper.Place(image, x + (w - fitW) * 0.5, y + (h - fitH) * 0.5, fitW, fitH);
				return;
			}

			if (image)
				image.RemoveFromHierarchy();

			note = "Image failed to load";
		}

		TextWidget text = WP_UIHelper.CreateText(m_wRoot, note, WP_UIHelper.FONT_BODY, textSize, COLOR_TEXT_SOFT, false, 2);
		WP_UIHelper.Place(text, x, y + h * 0.5 - textSize, w, textSize * 2);
		text.SetFlags(WidgetFlags.CENTER);
	}

	//------------------------------------------------------------------------------------------------
	protected void LockControls(bool lock)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(m_LockedCharacter);
		if (lock)
			character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());

		m_LockedCharacter = null;
		if (!character || !character.GetCharacterController())
			return;

		CharacterControllerComponent controller = character.GetCharacterController();
		controller.SetDisableMovementControls(lock);
		controller.SetDisableWeaponControls(lock);
		controller.SetDisableViewControls(lock);
		if (lock)
			m_LockedCharacter = character;
	}
}
#endif
