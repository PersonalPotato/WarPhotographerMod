// War Photographer: the end-of-round newspaper front page on screen (plan: "The front page", open question answer:
// players should see what was taken and be able to vote for a favourite).
// Owned by: UI. Client only. Built from script widgets, no .layout file.
//
// When it shows:
//   - Single player and listen host: at SCR_BaseGameMode.GetOnGameModeEnd (fires on every machine), the authority
//     composes the page from WP_PhotoStore.Get().GetFiled() and shows it after a short delay, over the end screen.
//   - Dedicated server clients: need the game-mode layer to broadcast WP_FrontPage.ToWire() and call
//     ShowFromWire() on each client. Not built yet; see the PR notes.
//
// Controls (menu actions, so keyboard, mouse-less and controller all work the same):
//   MenuLeft / MenuRight  move between photos
//   MenuSelect            vote for the highlighted photo (local for now; GetOnVote() is the hook for networking it)
//   MenuBack              close the page
//
// No thumbnails yet: each photo is a captioned placeholder frame until image capture lands (research thread).

void WP_FrontPageVote(int photoId);
typedef func WP_FrontPageVote;

class WP_FrontPageUI
{
	protected static const int SORT_ORDER = 1000;

	protected static const int COLOR_BACKDROP = 0xE60B0B0B;
	protected static const int COLOR_PAPER = 0xFFEEE7D5;
	protected static const int COLOR_INK = 0xFF161616;
	protected static const int COLOR_INK_SOFT = 0xFF4A4740;
	protected static const int COLOR_PHOTO = 0xFF2A2A2A;
	protected static const int COLOR_PHOTO_TEXT = 0xFFD8D8D8;
	protected static const int COLOR_HIGHLIGHT = 0xFFB3121F;

	protected static ref WP_FrontPageUI s_Instance;
	protected static ref ScriptInvokerBase<WP_FrontPageVote> s_OnVote;

	protected BaseWorld m_World;
	protected SCR_BaseGameMode m_GameMode;

	protected ref WP_FrontPage m_Page;
	protected ref array<WP_FrontPageEntry> m_aEntries = {};

	protected Widget m_wRoot;
	protected ref array<Widget> m_aHighlights = {};
	protected ref array<Widget> m_aVoteMarks = {};
	protected TextWidget m_wHint;

	protected int m_iFocused;
	protected int m_iVotedPhotoId = -1;
	protected bool m_bListening;
	protected int m_iHookAttempts;

	//------------------------------------------------------------------------------------------------
	static WP_FrontPageUI Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_Instance.m_World != world)
		{
			if (s_Instance)
				s_Instance.Release();

			s_Instance = new WP_FrontPageUI();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! Listen for the end of the round. Safe to call any number of times.
	static void EnsureHooked()
	{
		WP_FrontPageUI ui = Get();
		if (ui.m_GameMode)
			return;

		ui.m_GameMode = SCR_BaseGameMode.Cast(GetGame().GetGameMode());
		if (ui.m_GameMode)
		{
			ui.m_GameMode.GetOnGameModeEnd().Insert(ui.OnGameModeEnd);
			return;
		}

		// Cameras placed in the world can initialise before the game mode does; try again shortly.
		ui.m_iHookAttempts++;
		if (ui.m_iHookAttempts > 30)
			return;

		ScriptCallQueue queue = GetGame().GetCallqueue();
		queue.Remove(EnsureHooked);
		queue.CallLater(EnsureHooked, 1000);
	}

	//------------------------------------------------------------------------------------------------
	//! Invoked with the photo id when the local player votes. Networking the vote is not built yet.
	static ScriptInvokerBase<WP_FrontPageVote> GetOnVote()
	{
		if (!s_OnVote)
			s_OnVote = new ScriptInvokerBase<WP_FrontPageVote>();

		return s_OnVote;
	}

	//------------------------------------------------------------------------------------------------
	//! Client entry point for a broadcast page (see WP_FrontPage.ToWire).
	static void ShowFromWire(string wire)
	{
		if (System.IsConsoleApp())
			return;

		Get().Show(WP_FrontPage.FromWire(wire));
	}

	//------------------------------------------------------------------------------------------------
	//! Compose from this machine's filed photos and show. Authority only (single player, listen host); also handy
	//! from the Workbench script console for testing the layout: WP_FrontPageUI.ShowLocal();
	static void ShowLocal()
	{
		WP_FrontPage page = WP_FrontPage.Compose(WP_PhotoStore.Get().GetFiled(), WP_Settings.Get().m_iFrontPageSupporting);
		WP_Log.Info(string.Format("Front page: %1 | %2 photos filed", page.GetHeadline(), page.m_iPhotosFiled));
		Get().Show(page);
	}

	//------------------------------------------------------------------------------------------------
	static bool IsOpen()
	{
		return s_Instance && s_Instance.m_wRoot;
	}

	//------------------------------------------------------------------------------------------------
	protected void OnGameModeEnd(SCR_GameModeEndData endData)
	{
		if (Replication.IsRunning() && !Replication.IsServer())
			return; // clients wait for the broadcast

		// Let the stock end screen open first so the page lands on top of it.
		GetGame().GetCallqueue().CallLater(ShowLocal, 1500);
	}

	//------------------------------------------------------------------------------------------------
	protected void Release()
	{
		Close();
		if (m_GameMode)
			m_GameMode.GetOnGameModeEnd().Remove(OnGameModeEnd);

		m_GameMode = null;
	}

	//------------------------------------------------------------------------------------------------
	// Building the page
	//------------------------------------------------------------------------------------------------
	protected void Show(WP_FrontPage page)
	{
		Close();

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace || !page)
			return;

		m_Page = page;
		m_Page.GetEntries(m_aEntries);
		m_iFocused = 0;
		m_iVotedPhotoId = -1;

		m_wRoot = workspace.CreateWidgetInWorkspace(WidgetType.FrameWidgetTypeID, 0, 0, 100, 100, WidgetFlags.VISIBLE, Color.FromInt(Color.WHITE), SORT_ORDER);
		if (!m_wRoot)
			return;

		WP_UIHelper.FillParent(m_wRoot);
		m_wRoot.SetZOrder(SORT_ORDER);

		Widget backdrop = WP_UIHelper.CreateRect(m_wRoot, COLOR_BACKDROP);
		WP_UIHelper.FillParent(backdrop);

		// Sizes in reference units (the UI's 1080p-relative space)
		float refW = workspace.DPIUnscale(workspace.GetWidth());
		float refH = workspace.DPIUnscale(workspace.GetHeight());

		float paperH = refH * 0.94;
		float paperW = Math.Min(refW * 0.94, paperH * 1.45);
		float paperX = (refW - paperW) * 0.5;
		float paperY = (refH - paperH) * 0.5;

		FrameWidget paper = WP_UIHelper.CreateFrame(m_wRoot);
		WP_UIHelper.Place(paper, paperX, paperY, paperW, paperH);
		Widget paperFill = WP_UIHelper.CreateRect(paper, COLOR_PAPER);
		WP_UIHelper.FillParent(paperFill);

		float k = paperH / 1000; // type scale
		float pad = 32 * k;
		float x = pad;
		float y = pad * 0.6;
		float contentW = paperW - 2 * pad;

		// Masthead
		AddCenteredText(paper, WP_Settings.Get().m_sFrontPageMasthead, WP_UIHelper.FONT_HEADLINE, 76 * k, COLOR_INK, x, y, contentW, 88 * k);
		y += 92 * k;

		AddRule(paper, x, y, contentW, 3 * k);
		y += 8 * k;
		string dateline = string.Format("FINAL EDITION   |   %1 PHOTOGRAPHS FILED   |   PRICE 25 CENTS", m_Page.m_iPhotosFiled);
		AddCenteredText(paper, dateline, WP_UIHelper.FONT_CONDENSED, 18 * k, COLOR_INK_SOFT, x, y, contentW, 24 * k);
		y += 28 * k;
		AddRule(paper, x, y, contentW, 1.5 * k);
		y += 14 * k;

		// Headline
		TextWidget headline = WP_UIHelper.CreateText(paper, m_Page.GetHeadline(), WP_UIHelper.FONT_HEADLINE, 54 * k, COLOR_INK, true);
		WP_UIHelper.Place(headline, x, y, contentW, 64 * k);
		y += 74 * k;

		float footerH = 40 * k;
		float bodyH = paperH - y - footerH - pad * 0.5;

		if (m_aEntries.IsEmpty())
		{
			TextWidget empty = WP_UIHelper.CreateText(paper, "No photographs were filed this round. Get the film home.", WP_UIHelper.FONT_BODY, 28 * k, COLOR_INK_SOFT, true);
			WP_UIHelper.Place(empty, x, y + 40 * k, contentW, 80 * k);
		}
		else
		{
			BuildPhotos(paper, x, y, contentW, bodyH, k);
		}

		// Footer: controls
		AddRule(paper, x, paperH - footerH - pad * 0.4, contentW, 1.5 * k);
		m_wHint = WP_UIHelper.CreateText(paper, string.Empty, WP_UIHelper.FONT_CONDENSED, 18 * k, COLOR_INK_SOFT);
		WP_UIHelper.Place(m_wHint, x, paperH - footerH - pad * 0.2, contentW, footerH);
		UpdateHint();

		RefreshSelection();
		StartListening();
	}

	//------------------------------------------------------------------------------------------------
	//! Lead on the left, supporting shots in a 2-column grid on the right.
	protected void BuildPhotos(Widget paper, float x, float y, float width, float height, float k)
	{
		float gap = 24 * k;
		float captionH = 58 * k;
		bool hasSupporting = m_aEntries.Count() > 1;

		float leadW = width;
		if (hasSupporting)
			leadW = width * 0.6 - gap * 0.5;

		float leadH = leadW / WP_LensData.FRAME_ASPECT;
		if (leadH > height - captionH)
		{
			leadH = height - captionH;
			leadW = leadH * WP_LensData.FRAME_ASPECT;
		}

		BuildPhoto(paper, m_aEntries[0], x, y, leadW, leadH, captionH, 20 * k, k, true);

		if (!hasSupporting)
			return;

		float colX = x + width * 0.6 + gap * 0.5;
		float colW = width - (colX - x);
		float cellW = (colW - gap) * 0.5;
		float cellH = cellW / WP_LensData.FRAME_ASPECT;
		float smallCaptionH = 64 * k;
		float rowH = cellH + smallCaptionH + gap * 0.5;

		for (int i = 1; i < m_aEntries.Count(); i++)
		{
			int cell = i - 1;
			int column = cell - (cell / 2) * 2;
			float cx = colX + column * (cellW + gap);
			float cy = y + (cell / 2) * rowH;
			if (cy + cellH + smallCaptionH > y + height)
				break;

			BuildPhoto(paper, m_aEntries[i], cx, cy, cellW, cellH, smallCaptionH, 15 * k, k, false);
		}

		// Photos that did not fit have no widgets; keep the arrays aligned with the entries.
		while (m_aHighlights.Count() < m_aEntries.Count())
		{
			m_aEntries.Remove(m_aEntries.Count() - 1);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void BuildPhoto(Widget paper, WP_FrontPageEntry entry, float x, float y, float w, float h, float captionH, float captionSize, float k, bool lead)
	{
		// Selection frame sits behind the photo, a little larger
		float border = 5 * k;
		Widget highlight = WP_UIHelper.CreateRect(paper, COLOR_HIGHLIGHT);
		WP_UIHelper.Place(highlight, x - border, y - border, w + 2 * border, h + 2 * border);
		highlight.SetVisible(false);
		m_aHighlights.Insert(highlight);

		FrameWidget photo = WP_UIHelper.CreateFrame(paper);
		WP_UIHelper.Place(photo, x, y, w, h);
		Widget fill = WP_UIHelper.CreateRect(photo, COLOR_PHOTO);
		WP_UIHelper.FillParent(fill);

		float inset = 12 * k;
		float labelSize = 16 * k;
		if (lead)
			labelSize = 20 * k;

		TextWidget tag = WP_UIHelper.CreateText(photo, entry.GetTagLabel(), WP_UIHelper.FONT_HEADLINE, labelSize, COLOR_PHOTO_TEXT);
		WP_UIHelper.Place(tag, inset, inset, w * 0.6, labelSize * 1.4);

		int rating = Math.Round(entry.m_fTotal);
		TextWidget score = WP_UIHelper.CreateText(photo, string.Format("RATED %1", rating), WP_UIHelper.FONT_CONDENSED, labelSize, COLOR_PHOTO_TEXT);
		WP_UIHelper.Place(score, w * 0.55, inset, w * 0.45 - inset, labelSize * 1.4);
		score.SetFlags(WidgetFlags.RALIGN);

		// Placeholder until thumbnails exist: what is in the picture
		string subject = entry.m_sSubject;
		if (subject.IsEmpty())
			subject = "Untitled";

		TextWidget what = WP_UIHelper.CreateText(photo, subject, WP_UIHelper.FONT_BODY, labelSize * 1.2, COLOR_PHOTO_TEXT, true);
		WP_UIHelper.Place(what, inset, h * 0.42, w - 2 * inset, h * 0.3);
		what.SetFlags(WidgetFlags.CENTER);

		Widget voteMark = WP_UIHelper.CreateText(photo, "YOUR PICK", WP_UIHelper.FONT_HEADLINE, labelSize, COLOR_HIGHLIGHT);
		WP_UIHelper.Place(voteMark, inset, h - inset - labelSize * 1.4, w * 0.5, labelSize * 1.4);
		voteMark.SetVisible(false);
		m_aVoteMarks.Insert(voteMark);

		TextWidget caption = WP_UIHelper.CreateText(paper, entry.GetCaption(), WP_UIHelper.FONT_BODY, captionSize, COLOR_INK, true);
		WP_UIHelper.Place(caption, x, y + h + 6 * k, w, captionH - 6 * k);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddCenteredText(Widget parent, string text, ResourceName font, float size, int color, float x, float y, float w, float h)
	{
		TextWidget t = WP_UIHelper.CreateText(parent, text, font, size, color);
		WP_UIHelper.Place(t, x, y, w, h);
		t.SetFlags(WidgetFlags.CENTER);
	}

	//------------------------------------------------------------------------------------------------
	protected void AddRule(Widget parent, float x, float y, float w, float thickness)
	{
		Widget rule = WP_UIHelper.CreateRect(parent, COLOR_INK);
		WP_UIHelper.Place(rule, x, y, w, Math.Max(thickness, 1));
	}

	//------------------------------------------------------------------------------------------------
	// Input and selection
	//------------------------------------------------------------------------------------------------
	protected void StartListening()
	{
		if (m_bListening)
			return;

		InputManager input = GetGame().GetInputManager();
		input.AddActionListener("MenuLeft", EActionTrigger.DOWN, OnPrevious);
		input.AddActionListener("MenuRight", EActionTrigger.DOWN, OnNext);
		input.AddActionListener("MenuSelect", EActionTrigger.DOWN, OnSelect);
		input.AddActionListener("MenuBack", EActionTrigger.DOWN, OnBack);
		m_bListening = true;

		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void StopListening()
	{
		GetGame().GetCallqueue().Remove(Tick);
		if (!m_bListening)
			return;

		InputManager input = GetGame().GetInputManager();
		if (input)
		{
			input.RemoveActionListener("MenuLeft", EActionTrigger.DOWN, OnPrevious);
			input.RemoveActionListener("MenuRight", EActionTrigger.DOWN, OnNext);
			input.RemoveActionListener("MenuSelect", EActionTrigger.DOWN, OnSelect);
			input.RemoveActionListener("MenuBack", EActionTrigger.DOWN, OnBack);
		}

		m_bListening = false;
	}

	//------------------------------------------------------------------------------------------------
	//! Menu actions only fire while a menu context is active; the end screen usually provides one, this makes sure.
	protected void Tick()
	{
		GetGame().GetInputManager().ActivateContext("MenuContext");
		UpdateHint();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnPrevious(float value = 0, EActionTrigger reason = 0)
	{
		MoveFocus(-1);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnNext(float value = 0, EActionTrigger reason = 0)
	{
		MoveFocus(1);
	}

	//------------------------------------------------------------------------------------------------
	protected void MoveFocus(int direction)
	{
		int count = m_aHighlights.Count();
		if (count == 0)
			return;

		m_iFocused = (m_iFocused + direction + count) % count;
		RefreshSelection();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnSelect(float value = 0, EActionTrigger reason = 0)
	{
		if (!m_aEntries.IsIndexValid(m_iFocused))
			return;

		m_iVotedPhotoId = m_aEntries[m_iFocused].m_iPhotoId;
		RefreshSelection();
		GetOnVote().Invoke(m_iVotedPhotoId);
		WP_Log.Info(string.Format("Front page: voted for photo #%1", m_iVotedPhotoId));
	}

	//------------------------------------------------------------------------------------------------
	protected void OnBack(float value = 0, EActionTrigger reason = 0)
	{
		Close();
	}

	//------------------------------------------------------------------------------------------------
	protected void RefreshSelection()
	{
		foreach (int i, Widget highlight : m_aHighlights)
		{
			highlight.SetVisible(i == m_iFocused);
		}

		foreach (int j, Widget mark : m_aVoteMarks)
		{
			mark.SetVisible(m_aEntries.IsIndexValid(j) && m_aEntries[j].m_iPhotoId == m_iVotedPhotoId);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Wording follows the device in use; Reforger's menu actions map to these on each.
	protected void UpdateHint()
	{
		if (!m_wHint)
			return;

		string hint;
		bool hasPhotos = !m_aHighlights.IsEmpty();
		if (GetGame().GetInputManager().IsUsingMouseAndKeyboard())
		{
			if (hasPhotos)
				hint = "LEFT / RIGHT: browse     ENTER: vote for your favourite     ESC: close";
			else
				hint = "ESC: close";
		}
		else
		{
			if (hasPhotos)
				hint = "D-PAD: browse     CONFIRM: vote for your favourite     BACK: close";
			else
				hint = "BACK: close";
		}

		m_wHint.SetText(hint);
	}

	//------------------------------------------------------------------------------------------------
	protected void Close()
	{
		StopListening();

		if (m_wRoot)
			m_wRoot.RemoveFromHierarchy();

		m_wRoot = null;
		m_wHint = null;
		m_aHighlights.Clear();
		m_aVoteMarks.Clear();
		m_aEntries.Clear();
	}
}
