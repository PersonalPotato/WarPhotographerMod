// War Photographer: the contact sheet screen at the press point. After filing, the photographer looks through what
// they shot and picks their selects (the photos they send to the desk). Only selects can make the front page.
// Owned by: UI. Client only. Built from script widgets, no .layout file.
//
// When it shows: the server (WP_PictureDesk) sends the sheet after a filing, or when the player uses "Review contact
// sheet" at a press point. It arrives in parts (WP_ContactSheet) and opens when the last part is in.
//
// Layout: the sheet on the left (frames in shot order, a page at a time), the focused frame large on the right with
// its caption, story tag and score breakdown.
//
// Controls (menu actions, so keyboard and controller work the same; no mouse needed):
//   MenuLeft / MenuRight / MenuUp / MenuDown   move between frames
//   MenuTabLeft / MenuTabRight                 previous / next page
//   MenuSelect                                 pick the frame as a select, or drop it
//   MenuRefresh                                write a caption for the frame (keyboard; console virtual keyboard
//                                              via EditBoxWidget.ActivateWriteMode). Leaving write mode keeps it;
//                                              an empty caption goes back to the automatic one.
//   MenuBack                                   done
//
// Picks are server-authoritative: the screen asks the server (SCR_PlayerController.WP_SendSelect) and only marks a
// frame once the server answers (OnSelectResult). While the sheet is open the character's movement, weapon and view
// controls are off.

class WP_ContactSheetUI
{
	protected static const int SORT_ORDER = 900;
	protected static const int COLUMNS = 6;
	protected static const int MESSAGE_TIME_MS = 4000;

	protected static const int COLOR_BACKDROP = 0xF20D0D0E;
	protected static const int COLOR_FILM = 0xFF15120F;
	protected static const int COLOR_EDGE = 0xFFD9A441;
	protected static const int COLOR_TEXT = 0xFFE8E4DA;
	protected static const int COLOR_TEXT_SOFT = 0xFF9A958A;
	protected static const int COLOR_FOCUS = 0xFFF2F2F2;
	protected static const int COLOR_SELECT = 0xFFD7262E;
	protected static const int COLOR_TAKEN = 0xFF8A8A8A;
	protected static const int COLOR_DIM = 0xB4000000;
	protected static const int COLOR_BAR_BACK = 0xFF2E2B27;
	protected static const int COLOR_RULE = 0xFF3A3631;

	protected static ref WP_ContactSheetUI s_Instance;

	protected BaseWorld m_World;

	// Parts of the sheet the server is sending
	protected int m_iIncomingSheetId = -1;
	protected ref array<string> m_aIncomingParts = {};
	protected int m_iPartsReceived;

	protected ref WP_ContactSheet m_Sheet;
	protected int m_iLocalPlayerId;
	protected int m_iFocused;
	protected int m_iPendingPhotoId = -1;	//!< asked the server, no answer yet
	protected string m_sMessage;
	protected int m_iMessageColor = COLOR_TEXT;

	// Widgets
	protected Widget m_wRoot;
	protected FrameWidget m_wGrid;
	protected FrameWidget m_wDetail;
	protected TextWidget m_wCounter;
	protected TextWidget m_wPage;
	protected TextWidget m_wHint;
	protected TextWidget m_wMessage;

	// Layout, in reference units (set in Build)
	protected float m_fScale;
	protected float m_fGridW;
	protected float m_fGridH;
	protected float m_fDetailW;
	protected float m_fDetailH;
	protected int m_iRows = 1;

	protected bool m_bListening;
	protected IEntity m_LockedCharacter;

	// Writing a caption
	protected EditBoxWidget m_wEditBox;		//!< nearly invisible; takes the typing, m_wCaptionText shows it
	protected TextWidget m_wCaptionText;
	protected int m_iEditingPhotoId = -1;
	protected bool m_bEditSeenWriteMode;
	protected int m_iEditTicks;
	protected int m_iPendingCaptionPhotoId = -1;

	//------------------------------------------------------------------------------------------------
	static WP_ContactSheetUI Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_Instance.m_World != world)
		{
			if (s_Instance)
				s_Instance.Close(false);

			s_Instance = new WP_ContactSheetUI();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	static bool IsOpen()
	{
		return s_Instance && s_Instance.m_wRoot;
	}

	//------------------------------------------------------------------------------------------------
	//! Client: one part of a sheet from the server (see WP_ContactSheet.ToWireParts). Opens the sheet once every
	//! part of it is in. A newer sheet replaces a half-received older one.
	static void ReceivePart(int sheetId, int part, int partCount, string data)
	{
		if (System.IsConsoleApp() || partCount <= 0 || part < 0 || part >= partCount)
			return;

		WP_ContactSheetUI ui = Get();
		if (sheetId != ui.m_iIncomingSheetId)
		{
			ui.m_iIncomingSheetId = sheetId;
			ui.m_aIncomingParts.Clear();
			for (int i = 0; i < partCount; i++)
			{
				ui.m_aIncomingParts.Insert(string.Empty);
			}

			ui.m_iPartsReceived = 0;
		}

		if (!ui.m_aIncomingParts.IsIndexValid(part) || !ui.m_aIncomingParts[part].IsEmpty())
			return;

		ui.m_aIncomingParts[part] = data;
		ui.m_iPartsReceived++;
		if (ui.m_iPartsReceived < ui.m_aIncomingParts.Count())
			return;

		WP_ContactSheet sheet = WP_ContactSheet.FromWireParts(ui.m_aIncomingParts);
		ui.m_aIncomingParts.Clear();
		ui.m_iIncomingSheetId = -1;
		if (sheet)
			ui.Show(sheet);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: a short message from the picture desk, e.g. nothing filed yet.
	static void ShowNotice(string text)
	{
		if (System.IsConsoleApp())
			return;

		SCR_HintManagerComponent.ShowCustomHint(text, "Contact sheet", 6);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: the server's answer to a pick or drop. selectedById is who holds the frame now (0 = nobody),
	//! selectsUsed how many selects this player has.
	static void OnSelectResult(int photoId, int selectedById, int result, int selectsUsed)
	{
		if (!s_Instance || !s_Instance.m_Sheet)
			return;

		s_Instance.ApplySelectResult(photoId, selectedById, result, selectsUsed);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: the server's answer to a caption. caption is the player's caption now stored (empty = automatic).
	static void OnCaptionResult(int photoId, string caption, int result)
	{
		if (!s_Instance || !s_Instance.m_Sheet)
			return;

		s_Instance.ApplyCaptionResult(photoId, caption, result);
	}

	//------------------------------------------------------------------------------------------------
	//! Open a sheet. lockControls false leaves the character's controls alone (self-test screenshots).
	void Show(notnull WP_ContactSheet sheet, bool lockControls = true)
	{
		Close(false);

		// A carried roll's images and captions typed by someone this player blocked (or no UGC privilege) don't show
		WP_UgcFilter.ApplyToSheet(sheet);

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace)
			return;

		m_Sheet = sheet;
		m_iPendingPhotoId = -1;
		m_iPendingCaptionPhotoId = -1;
		m_sMessage = string.Empty;

		PlayerController local = GetGame().GetPlayerController();
		if (local)
			m_iLocalPlayerId = local.GetPlayerId();

		// Start on the first frame from this filing, or the first frame
		m_iFocused = 0;
		foreach (int i, WP_ContactFrame frame : m_Sheet.m_aFrames)
		{
			if (frame.m_bNew)
			{
				m_iFocused = i;
				break;
			}
		}

		Build(workspace);
		if (lockControls)
			LockControls(true);

		StartListening();
		// Pictures that arrive while the sheet is open (a teammate's frames from a roll you filed) swap in
		WP_PhotoThumbnail.GetOnRegistered().Remove(OnPhotoRegistered);
		WP_PhotoThumbnail.GetOnRegistered().Insert(OnPhotoRegistered);
		Refresh();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnPhotoRegistered(int photoId, string path)
	{
		if (!m_Sheet)
			return;

		foreach (WP_ContactFrame frame : m_Sheet.m_aFrames)
		{
			if (frame.m_iPhotoId == photoId)
			{
				// A roll's thumbnails come in a stream: redraw once they settle, not from inside the invoker
				GetGame().GetCallqueue().Remove(Refresh);
				GetGame().GetCallqueue().CallLater(Refresh, 250);
				return;
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Put the sheet away. notify tells the player how many selects they have with the desk.
	void Close(bool notify = true)
	{
		WP_PhotoThumbnail.GetOnRegistered().Remove(OnPhotoRegistered);
		GetGame().GetCallqueue().Remove(Refresh);
		StopListening();
		LockControls(false);
		GetGame().GetCallqueue().Remove(ClearMessage);
		EndEditBox();

		bool wasOpen = m_wRoot != null;
		if (m_wRoot)
			m_wRoot.RemoveFromHierarchy();

		m_wRoot = null;
		m_wGrid = null;
		m_wDetail = null;
		m_wCounter = null;
		m_wPage = null;
		m_wHint = null;
		m_wMessage = null;
		m_wCaptionText = null;

		if (wasOpen && notify && m_Sheet)
		{
			string text = string.Format("%1 of %2 selects with the desk. Only selects can make the front page; swap them at any press point before the round ends.", m_Sheet.m_iSelectsUsed, m_Sheet.m_iMaxSelects);
			if (m_Sheet.m_iSelectsUsed == 0)
				text = "No selects sent. Only selects can make the front page: use \"Review contact sheet\" at any press point to pick some.";

			ShowNotice(text);
		}

		m_Sheet = null;
	}

	//------------------------------------------------------------------------------------------------
	// Building
	//------------------------------------------------------------------------------------------------
	protected void Build(notnull WorkspaceWidget workspace)
	{
		m_wRoot = workspace.CreateWidgetInWorkspace(WidgetType.FrameWidgetTypeID, 0, 0, 100, 100, WidgetFlags.VISIBLE, Color.FromInt(Color.WHITE), SORT_ORDER);
		if (!m_wRoot)
			return;

		WP_UIHelper.FillParent(m_wRoot);
		m_wRoot.SetZOrder(SORT_ORDER);

		Widget backdrop = WP_UIHelper.CreateRect(m_wRoot, COLOR_BACKDROP);
		WP_UIHelper.FillParent(backdrop);

		float refW = workspace.DPIUnscale(workspace.GetWidth());
		float refH = workspace.DPIUnscale(workspace.GetHeight());
		float s = refH / 1080;
		m_fScale = s;

		float margin = 40 * s;
		float headerH = 96 * s;
		float footerH = 56 * s;
		float bodyY = margin + headerH;
		float bodyH = refH - bodyY - footerH - margin;

		m_fGridW = (refW - 3 * margin) * 0.6;
		m_fGridH = bodyH;
		m_fDetailW = refW - 3 * margin - m_fGridW;
		m_fDetailH = bodyH;

		// Header: title, whose sheet, counter
		TextWidget title = WP_UIHelper.CreateText(m_wRoot, "CONTACT SHEET", WP_UIHelper.FONT_HEADLINE, 46 * s, COLOR_TEXT);
		WP_UIHelper.Place(title, margin, margin, m_fGridW, 54 * s);

		int frames = m_Sheet.m_aFrames.Count();
		string sub = string.Format("%1   |   %2 frames, %3 new   |   Pick up to %4 for the desk. Only selects can make the front page.",
			m_Sheet.m_sOwnerName, frames, m_Sheet.CountNew(), m_Sheet.m_iMaxSelects);
		TextWidget subline = WP_UIHelper.CreateText(m_wRoot, sub, WP_UIHelper.FONT_CONDENSED, 20 * s, COLOR_TEXT_SOFT);
		WP_UIHelper.Place(subline, margin, margin + 56 * s, refW - 2 * margin, 28 * s);

		m_wCounter = WP_UIHelper.CreateText(m_wRoot, string.Empty, WP_UIHelper.FONT_HEADLINE, 40 * s, COLOR_TEXT);
		WP_UIHelper.Place(m_wCounter, refW - margin - 420 * s, margin + 6 * s, 420 * s, 48 * s);
		m_wCounter.SetFlags(WidgetFlags.RALIGN);

		// The sheet (film base) and the detail panel
		Widget film = WP_UIHelper.CreateRect(m_wRoot, COLOR_FILM);
		WP_UIHelper.Place(film, margin - 12 * s, bodyY - 12 * s, m_fGridW + 24 * s, bodyH + 24 * s);

		m_wGrid = WP_UIHelper.CreateFrame(m_wRoot);
		WP_UIHelper.Place(m_wGrid, margin, bodyY, m_fGridW, m_fGridH);

		m_wDetail = WP_UIHelper.CreateFrame(m_wRoot);
		WP_UIHelper.Place(m_wDetail, 2 * margin + m_fGridW, bodyY, m_fDetailW, m_fDetailH);

		// Rows that fit, leaving a line for the page indicator
		float cellW = (m_fGridW - (COLUMNS - 1) * GridGap()) / COLUMNS;
		float rowH = cellW / WP_LensData.FRAME_ASPECT + LabelH() + GridGap();
		m_iRows = Math.Max(Math.Floor((m_fGridH - 30 * s) / rowH), 1);

		m_wPage = WP_UIHelper.CreateText(m_wRoot, string.Empty, WP_UIHelper.FONT_CONDENSED, 18 * s, COLOR_EDGE);
		WP_UIHelper.Place(m_wPage, margin, bodyY + bodyH - 24 * s, m_fGridW, 24 * s);

		// Footer
		Widget rule = WP_UIHelper.CreateRect(m_wRoot, COLOR_RULE);
		WP_UIHelper.Place(rule, margin, refH - margin - footerH + 8 * s, refW - 2 * margin, Math.Max(1.5 * s, 1));

		m_wMessage = WP_UIHelper.CreateText(m_wRoot, string.Empty, WP_UIHelper.FONT_CONDENSED, 20 * s, COLOR_TEXT);
		WP_UIHelper.Place(m_wMessage, margin, refH - margin - footerH + 18 * s, (refW - 2 * margin) * 0.5, 28 * s);

		m_wHint = WP_UIHelper.CreateText(m_wRoot, string.Empty, WP_UIHelper.FONT_CONDENSED, 20 * s, COLOR_TEXT_SOFT);
		WP_UIHelper.Place(m_wHint, refW * 0.5, refH - margin - footerH + 18 * s, refW * 0.5 - margin, 28 * s);
		m_wHint.SetFlags(WidgetFlags.RALIGN);
	}

	//------------------------------------------------------------------------------------------------
	protected float GridGap()
	{
		return 14 * m_fScale;
	}

	//------------------------------------------------------------------------------------------------
	protected float LabelH()
	{
		return 24 * m_fScale;
	}

	//------------------------------------------------------------------------------------------------
	protected int PerPage()
	{
		return COLUMNS * m_iRows;
	}

	//------------------------------------------------------------------------------------------------
	//! Rebuild the visible page and the detail panel. Cheap enough for a page of frames, and keeps one code path.
	protected void Refresh()
	{
		if (!m_wRoot || !m_Sheet)
			return;

		ClearChildren(m_wGrid);
		ClearChildren(m_wDetail);

		BuildPage();
		BuildDetail();
		UpdateCounter();
		UpdateHint();
		if (m_wMessage)
		{
			m_wMessage.SetText(m_sMessage);
			m_wMessage.SetColor(Color.FromInt(m_iMessageColor));
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void ClearChildren(Widget parent)
	{
		if (!parent)
			return;

		Widget child = parent.GetChildren();
		while (child)
		{
			Widget next = child.GetSibling();
			child.RemoveFromHierarchy();
			child = next;
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void BuildPage()
	{
		int frames = m_Sheet.m_aFrames.Count();
		if (frames == 0)
		{
			TextWidget empty = WP_UIHelper.CreateText(m_wGrid, "Nothing filed yet.", WP_UIHelper.FONT_BODY, 26 * m_fScale, COLOR_TEXT_SOFT);
			WP_UIHelper.Place(empty, 0, 0, m_fGridW, 40 * m_fScale);
			return;
		}

		int perPage = PerPage();
		int page = m_iFocused / perPage;
		int pages = (frames + perPage - 1) / perPage;
		int first = page * perPage;
		int last = Math.Min(first + perPage, frames) - 1;

		float gap = GridGap();
		float cellW = (m_fGridW - (COLUMNS - 1) * gap) / COLUMNS;
		float cellH = cellW / WP_LensData.FRAME_ASPECT;
		float rowH = cellH + LabelH() + gap;

		for (int i = first; i <= last; i++)
		{
			int cell = i - first;
			int column = cell % COLUMNS;
			int row = cell / COLUMNS;
			BuildCell(m_Sheet.m_aFrames[i], i, column * (cellW + gap), row * rowH, cellW, cellH);
		}

		if (m_wPage)
			m_wPage.SetText(string.Format("PAGE %1 / %2      FRAMES %3-%4 OF %5", page + 1, pages, first + 1, last + 1, frames));
	}

	//------------------------------------------------------------------------------------------------
	protected void BuildCell(WP_ContactFrame frame, int index, float x, float y, float w, float h)
	{
		float s = m_fScale;
		bool focused = index == m_iFocused;

		if (focused)
			AddBorder(m_wGrid, x - 5 * s, y - 5 * s, w + 10 * s, h + 10 * s, 3 * s, COLOR_FOCUS);

		FrameWidget photo = WP_PhotoThumbnail.Create(m_wGrid, frame.m_iPhotoId, frame.m_sSubject, x, y, w, h, 12 * s, null, !frame.m_bHideImage);
		if (!photo)
			return;

		float inset = 5 * s;
		TextWidget tag = WP_UIHelper.CreateText(photo, frame.GetTagLabel(), WP_UIHelper.FONT_HEADLINE, 12 * s, COLOR_TEXT_SOFT);
		WP_UIHelper.Place(tag, inset, inset, w * 0.6, 16 * s);

		if (frame.m_bNew)
		{
			TextWidget badge = WP_UIHelper.CreateText(photo, "NEW", WP_UIHelper.FONT_HEADLINE, 12 * s, COLOR_EDGE);
			WP_UIHelper.Place(badge, w * 0.6, inset, w * 0.4 - inset, 16 * s);
			badge.SetFlags(WidgetFlags.RALIGN);
		}

		if (frame.m_bRepeat)
		{
			Widget dim = WP_UIHelper.CreateRect(photo, COLOR_DIM, 2);
			WP_UIHelper.FillParent(dim);
			TextWidget repeatText = WP_UIHelper.CreateText(photo, "REPEAT", WP_UIHelper.FONT_HEADLINE, 14 * s, COLOR_TEXT_SOFT, false, 3);
			WP_UIHelper.Place(repeatText, 0, h - 22 * s, w, 18 * s);
			repeatText.SetFlags(WidgetFlags.CENTER);
		}

		// Grease pencil: a red box round your selects, grey round frames someone else picked
		if (frame.m_iSelectedById != 0)
		{
			int color = COLOR_TAKEN;
			string mark = "PICKED";
			if (frame.m_iSelectedById == m_iLocalPlayerId)
			{
				color = COLOR_SELECT;
				mark = "SELECT";
			}

			AddBorder(photo, 0, 0, w, h, 4 * s, color);
			TextWidget stamp = WP_UIHelper.CreateText(photo, mark, WP_UIHelper.FONT_HEADLINE, 15 * s, color, false, 3);
			WP_UIHelper.Place(stamp, inset + 2 * s, h - 24 * s, w * 0.6, 18 * s);
		}
		else if (frame.m_iPhotoId == m_iPendingPhotoId)
		{
			TextWidget sending = WP_UIHelper.CreateText(photo, "SENDING...", WP_UIHelper.FONT_HEADLINE, 13 * s, COLOR_EDGE, false, 3);
			WP_UIHelper.Place(sending, inset, h - 22 * s, w, 18 * s);
		}

		// Edge print under the frame: frame number and rating, like the numbers on a strip of film
		int frameNumber = index + 1;
		string label = frameNumber.ToString();
		if (m_Sheet.m_bShowScores)
			label += string.Format("   %1", Math.Round(frame.m_fTotal));

		TextWidget edge = WP_UIHelper.CreateText(m_wGrid, label, WP_UIHelper.FONT_CONDENSED, 15 * s, COLOR_EDGE);
		WP_UIHelper.Place(edge, x, y + h + 3 * s, w, LabelH() - 3 * s);
	}

	//------------------------------------------------------------------------------------------------
	protected void BuildDetail()
	{
		if (!m_Sheet.m_aFrames.IsIndexValid(m_iFocused))
			return;

		WP_ContactFrame frame = m_Sheet.m_aFrames[m_iFocused];
		float s = m_fScale;
		float w = m_fDetailW;
		float y = 0;

		// The picture
		float picH = w / WP_LensData.FRAME_ASPECT;
		FrameWidget photo = WP_PhotoThumbnail.Create(m_wDetail, frame.m_iPhotoId, frame.GetCaptionText(), 0, y, w, picH, 26 * s, null, !frame.m_bHideImage);
		if (photo)
		{
			TextWidget tag = WP_UIHelper.CreateText(photo, frame.GetTagLabel(), WP_UIHelper.FONT_HEADLINE, 20 * s, COLOR_TEXT);
			WP_UIHelper.Place(tag, 12 * s, 10 * s, w * 0.6, 26 * s);

			if (m_Sheet.m_bShowScores)
			{
				TextWidget rated = WP_UIHelper.CreateText(photo, string.Format("RATED %1", Math.Round(frame.m_fTotal)), WP_UIHelper.FONT_HEADLINE, 20 * s, COLOR_TEXT);
				WP_UIHelper.Place(rated, w * 0.5, 10 * s, w * 0.5 - 12 * s, 26 * s);
				rated.SetFlags(WidgetFlags.RALIGN);
			}

			if (frame.m_iSelectedById == m_iLocalPlayerId && m_iLocalPlayerId != 0)
				AddBorder(photo, 0, 0, w, picH, 5 * s, COLOR_SELECT);
		}

		y += picH + 12 * s;

		// Caption: whose it is, then the line as the front page would print it (or what is being typed)
		string captionLabel = "CAPTION (AUTOMATIC, FROM WHAT WAS IN FRAME)";
		if (!frame.m_sCaption.IsEmpty())
			captionLabel = "CAPTION (YOURS)";

		if (frame.m_iPhotoId == m_iEditingPhotoId)
			captionLabel = string.Format("WRITING A CAPTION (UP TO %1 CHARACTERS). ENTER TO KEEP, EMPTY FOR AUTOMATIC", m_Sheet.m_iMaxCaptionLength);
		else if (frame.m_iPhotoId == m_iPendingCaptionPhotoId)
			captionLabel = "SENDING CAPTION...";

		TextWidget captionHead = WP_UIHelper.CreateText(m_wDetail, captionLabel, WP_UIHelper.FONT_CONDENSED, 15 * s, COLOR_EDGE);
		WP_UIHelper.Place(captionHead, 0, y, w, 20 * s);
		y += 22 * s;

		string captionLine = frame.GetCaption();
		int captionColor = COLOR_TEXT;
		if (frame.m_iPhotoId == m_iEditingPhotoId)
		{
			captionLine = EditDisplayText();
			captionColor = COLOR_EDGE;
		}

		m_wCaptionText = WP_UIHelper.CreateText(m_wDetail, captionLine, WP_UIHelper.FONT_BODY, 19 * s, captionColor, true);
		WP_UIHelper.Place(m_wCaptionText, 0, y, w, 50 * s);
		y += 54 * s;

		string facts = string.Format("Frame %1 of %2   |   %3", m_iFocused + 1, m_Sheet.m_aFrames.Count(), WP_LensData.GetName(frame.m_eLens));
		if (!frame.m_sFiledByName.IsEmpty() && frame.m_sFiledByName != frame.m_sPhotographerName)
			facts += string.Format("   |   Carried in by %1", frame.m_sFiledByName);

		TextWidget factsText = WP_UIHelper.CreateText(m_wDetail, facts, WP_UIHelper.FONT_CONDENSED, 17 * s, COLOR_TEXT_SOFT);
		WP_UIHelper.Place(factsText, 0, y, w, 24 * s);
		y += 34 * s;

		// Score breakdown
		if (m_Sheet.m_bShowScores)
		{
			y = AddBar("SUBJECT", frame.m_fSubject, y);
			y = AddBar("MOMENT", frame.m_fMoment, y);
			y = AddBar("TECHNICAL", frame.m_fTechnical, y);
			y = AddBar("COMPOSITION", frame.m_fComposition, y);
			y = AddBar("PROXIMITY", frame.m_fProximity, y);

			if (!frame.m_sNotes.IsEmpty())
			{
				string notes = string.Format("Rated %1 before the desk's rules: %2", Math.Round(frame.m_fBaseTotal), frame.m_sNotes);
				TextWidget notesText = WP_UIHelper.CreateText(m_wDetail, notes, WP_UIHelper.FONT_CONDENSED, 16 * s, COLOR_EDGE, true);
				WP_UIHelper.Place(notesText, 0, y + 2 * s, w, 44 * s);
				y += 48 * s;
			}
		}

		// What CONFIRM does on this frame
		TextWidget action = WP_UIHelper.CreateText(m_wDetail, DescribeAction(frame), WP_UIHelper.FONT_HEADLINE, 22 * s, COLOR_TEXT);
		WP_UIHelper.Place(action, 0, Math.Max(y + 6 * s, m_fDetailH - 34 * s), w, 30 * s);
	}

	//------------------------------------------------------------------------------------------------
	//! One row of the breakdown: label, bar, number. Returns the y of the next row.
	protected float AddBar(string label, float value, float y)
	{
		float s = m_fScale;
		float rowH = 26 * s;
		float labelW = 150 * s;
		float numberW = 50 * s;
		float barW = m_fDetailW - labelW - numberW - 12 * s;
		float fraction = Math.Clamp(value / 100, 0, 1);

		TextWidget name = WP_UIHelper.CreateText(m_wDetail, label, WP_UIHelper.FONT_CONDENSED, 16 * s, COLOR_TEXT_SOFT);
		WP_UIHelper.Place(name, 0, y, labelW, rowH);

		Widget back = WP_UIHelper.CreateRect(m_wDetail, COLOR_BAR_BACK);
		WP_UIHelper.Place(back, labelW, y + 6 * s, barW, rowH - 12 * s);

		if (fraction > 0)
		{
			Widget fill = WP_UIHelper.CreateRect(m_wDetail, COLOR_TEXT, 1);
			WP_UIHelper.Place(fill, labelW, y + 6 * s, barW * fraction, rowH - 12 * s);
		}

		int rounded = Math.Round(value);
		TextWidget number = WP_UIHelper.CreateText(m_wDetail, rounded.ToString(), WP_UIHelper.FONT_CONDENSED, 16 * s, COLOR_TEXT);
		WP_UIHelper.Place(number, labelW + barW + 12 * s, y, numberW, rowH);
		return y + rowH + 2 * s;
	}

	//------------------------------------------------------------------------------------------------
	protected string DescribeAction(WP_ContactFrame frame)
	{
		if (frame.m_iPhotoId == m_iPendingPhotoId)
			return "Sending to the desk...";

		if (frame.m_iSelectedById == m_iLocalPlayerId && m_iLocalPlayerId != 0)
			return "SELECT. Confirm again to drop it.";

		if (frame.m_iSelectedById != 0)
			return string.Format("Picked by %1", GetGame().GetPlayerManager().GetPlayerName(frame.m_iSelectedById));

		if (frame.m_bRepeat && !WP_Settings.Get().m_bAllowRepeatSelects)
			return "Repeat frame of a burst: the desk won't take it.";

		if (m_Sheet.m_iSelectsUsed >= m_Sheet.m_iMaxSelects)
			return string.Format("All %1 selects used. Drop one to pick this.", m_Sheet.m_iMaxSelects);

		return "Confirm to pick this for the desk.";
	}

	//------------------------------------------------------------------------------------------------
	protected void AddBorder(Widget parent, float x, float y, float w, float h, float t, int color)
	{
		t = Math.Max(t, 1);
		Widget top = WP_UIHelper.CreateRect(parent, color, 4);
		WP_UIHelper.Place(top, x, y, w, t);
		Widget bottom = WP_UIHelper.CreateRect(parent, color, 4);
		WP_UIHelper.Place(bottom, x, y + h - t, w, t);
		Widget left = WP_UIHelper.CreateRect(parent, color, 4);
		WP_UIHelper.Place(left, x, y, t, h);
		Widget right = WP_UIHelper.CreateRect(parent, color, 4);
		WP_UIHelper.Place(right, x + w - t, y, t, h);
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateCounter()
	{
		if (!m_wCounter)
			return;

		m_wCounter.SetText(string.Format("SELECTS %1 / %2", m_Sheet.m_iSelectsUsed, m_Sheet.m_iMaxSelects));
		int color = COLOR_TEXT;
		if (m_Sheet.m_iSelectsUsed >= m_Sheet.m_iMaxSelects)
			color = COLOR_SELECT;

		m_wCounter.SetColor(Color.FromInt(color));
	}

	//------------------------------------------------------------------------------------------------
	//! Wording follows the device in use; Reforger's menu actions map to these on each.
	protected void UpdateHint()
	{
		if (!m_wHint)
			return;

		bool keyboard = GetGame().GetInputManager().IsUsingMouseAndKeyboard();
		if (m_iEditingPhotoId != -1)
		{
			if (keyboard)
				m_wHint.SetText("TYPE YOUR CAPTION     ENTER: keep it");
			else
				m_wHint.SetText("TYPE YOUR CAPTION     CONFIRM: keep it");

			return;
		}

		string caption;
		if (m_Sheet && m_Sheet.m_bPlayerCaptions)
		{
			if (keyboard)
				caption = "     R: caption";
			else
				caption = "     X: caption";
		}

		if (keyboard)
			m_wHint.SetText("ARROWS: browse     Q / E: page     ENTER: pick or drop" + caption + "     ESC: done");
		else
			m_wHint.SetText("D-PAD: browse     LB / RB: page     CONFIRM: pick or drop" + caption + "     BACK: done");
	}

	//------------------------------------------------------------------------------------------------
	protected void SetMessage(string text, int color = COLOR_TEXT)
	{
		m_sMessage = text;
		m_iMessageColor = color;

		ScriptCallQueue queue = GetGame().GetCallqueue();
		queue.Remove(ClearMessage);
		if (!text.IsEmpty())
			queue.CallLater(ClearMessage, MESSAGE_TIME_MS);
	}

	//------------------------------------------------------------------------------------------------
	protected void ClearMessage()
	{
		m_sMessage = string.Empty;
		if (m_wMessage)
			m_wMessage.SetText(string.Empty);
	}

	//------------------------------------------------------------------------------------------------
	// Picking
	//------------------------------------------------------------------------------------------------
	//! Pick the focused frame, or drop it if it is already one of ours. Public for the self-test.
	void ToggleFocused()
	{
		if (!m_Sheet || !m_Sheet.m_aFrames.IsIndexValid(m_iFocused) || m_iPendingPhotoId != -1)
			return;

		WP_ContactFrame frame = m_Sheet.m_aFrames[m_iFocused];
		bool pick = frame.m_iSelectedById != m_iLocalPlayerId || m_iLocalPlayerId == 0;

		// Say no straight away where the answer is obvious; the server checks everything again.
		if (pick)
		{
			if (frame.m_iSelectedById != 0 && frame.m_iSelectedById != m_iLocalPlayerId)
			{
				SetMessage(DescribeAction(frame), COLOR_TAKEN);
				Refresh();
				return;
			}

			if (frame.m_bRepeat && !WP_Settings.Get().m_bAllowRepeatSelects)
			{
				SetMessage("That's a repeat frame of a burst. Pick the best frame of it instead.", COLOR_EDGE);
				Refresh();
				return;
			}

			if (m_Sheet.m_iSelectsUsed >= m_Sheet.m_iMaxSelects)
			{
				SetMessage(string.Format("The desk takes %1 selects. Drop one first.", m_Sheet.m_iMaxSelects), COLOR_SELECT);
				Refresh();
				return;
			}
		}

		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!controller)
			return;

		m_iPendingPhotoId = frame.m_iPhotoId;
		Refresh();
		controller.WP_SendSelect(frame.m_iPhotoId, pick);
	}

	//------------------------------------------------------------------------------------------------
	protected void ApplySelectResult(int photoId, int selectedById, int result, int selectsUsed)
	{
		if (photoId == m_iPendingPhotoId)
			m_iPendingPhotoId = -1;

		m_Sheet.m_iSelectsUsed = selectsUsed;
		int index = m_Sheet.FindFrame(photoId);
		if (index >= 0)
			m_Sheet.m_aFrames[index].m_iSelectedById = selectedById;

		if (result != WP_ESelectResult.OK)
			SetMessage(WP_PictureDesk.DescribeResult(result, m_Sheet.m_iMaxSelects), COLOR_SELECT);
		else if (selectedById == m_iLocalPlayerId && selectedById != 0)
			SetMessage(string.Format("Frame %1 sent to the desk.", index + 1), COLOR_TEXT);
		else
			SetMessage(string.Format("Frame %1 dropped.", index + 1), COLOR_TEXT_SOFT);

		Refresh();
	}

	//------------------------------------------------------------------------------------------------
	// Input
	//------------------------------------------------------------------------------------------------
	protected void StartListening()
	{
		if (m_bListening)
			return;

		InputManager input = GetGame().GetInputManager();
		input.AddActionListener("MenuLeft", EActionTrigger.DOWN, OnLeft);
		input.AddActionListener("MenuRight", EActionTrigger.DOWN, OnRight);
		input.AddActionListener("MenuUp", EActionTrigger.DOWN, OnUp);
		input.AddActionListener("MenuDown", EActionTrigger.DOWN, OnDown);
		input.AddActionListener("MenuTabLeft", EActionTrigger.DOWN, OnPageBack);
		input.AddActionListener("MenuTabRight", EActionTrigger.DOWN, OnPageForward);
		input.AddActionListener("MenuSelect", EActionTrigger.DOWN, OnSelect);
		input.AddActionListener("MenuBack", EActionTrigger.DOWN, OnBack);
		input.AddActionListener("MenuRefresh", EActionTrigger.DOWN, OnCaption);
		m_bListening = true;

		ScriptCallQueue queue = GetGame().GetCallqueue();
		queue.Remove(Tick);
		queue.CallLater(Tick, 0, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void StopListening(bool keepTicking = false)
	{
		if (!keepTicking)
			GetGame().GetCallqueue().Remove(Tick);

		if (!m_bListening)
			return;

		InputManager input = GetGame().GetInputManager();
		if (input)
		{
			input.RemoveActionListener("MenuLeft", EActionTrigger.DOWN, OnLeft);
			input.RemoveActionListener("MenuRight", EActionTrigger.DOWN, OnRight);
			input.RemoveActionListener("MenuUp", EActionTrigger.DOWN, OnUp);
			input.RemoveActionListener("MenuDown", EActionTrigger.DOWN, OnDown);
			input.RemoveActionListener("MenuTabLeft", EActionTrigger.DOWN, OnPageBack);
			input.RemoveActionListener("MenuTabRight", EActionTrigger.DOWN, OnPageForward);
			input.RemoveActionListener("MenuSelect", EActionTrigger.DOWN, OnSelect);
			input.RemoveActionListener("MenuBack", EActionTrigger.DOWN, OnBack);
			input.RemoveActionListener("MenuRefresh", EActionTrigger.DOWN, OnCaption);
		}

		m_bListening = false;
	}

	//------------------------------------------------------------------------------------------------
	protected void Tick()
	{
		// The round ended (front page is up) or the photographer died or changed body: put the sheet away.
		if (WP_FrontPageUI.IsOpen())
		{
			Close(false);
			return;
		}

		IEntity controlled = SCR_PlayerController.GetLocalControlledEntity();
		if (m_LockedCharacter && controlled != m_LockedCharacter)
		{
			Close();
			return;
		}

		ChimeraCharacter character = ChimeraCharacter.Cast(controlled);
		if (character && character.GetCharacterController() && character.GetCharacterController().IsDead())
		{
			Close();
			return;
		}

		if (m_iEditingPhotoId != -1)
		{
			TickEditing();
			return;
		}

		// Menu actions only fire while a menu context is active
		GetGame().GetInputManager().ActivateContext("MenuContext");
		UpdateHint();
	}

	//------------------------------------------------------------------------------------------------
	protected void LockControls(bool lock)
	{
		ChimeraCharacter character;
		if (lock)
			character = ChimeraCharacter.Cast(SCR_PlayerController.GetLocalControlledEntity());
		else
			character = ChimeraCharacter.Cast(m_LockedCharacter);

		if (!lock)
			m_LockedCharacter = null;

		if (!character)
			return;

		CharacterControllerComponent controller = character.GetCharacterController();
		if (!controller)
			return;

		controller.SetDisableMovementControls(lock);
		controller.SetDisableWeaponControls(lock);
		controller.SetDisableViewControls(lock);

		if (lock)
			m_LockedCharacter = character;
	}

	//------------------------------------------------------------------------------------------------
	//! Move the focus by delta frames, clamped to the sheet. Public for the self-test.
	void MoveFocus(int delta)
	{
		if (!m_Sheet)
			return;

		int count = m_Sheet.m_aFrames.Count();
		if (count == 0)
			return;

		m_iFocused = Math.ClampInt(m_iFocused + delta, 0, count - 1);
		Refresh();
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
	protected void OnUp(float value = 0, EActionTrigger reason = 0)
	{
		MoveFocus(-COLUMNS);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnDown(float value = 0, EActionTrigger reason = 0)
	{
		MoveFocus(COLUMNS);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnPageBack(float value = 0, EActionTrigger reason = 0)
	{
		MoveFocus(-PerPage());
	}

	//------------------------------------------------------------------------------------------------
	protected void OnPageForward(float value = 0, EActionTrigger reason = 0)
	{
		MoveFocus(PerPage());
	}

	//------------------------------------------------------------------------------------------------
	protected void OnSelect(float value = 0, EActionTrigger reason = 0)
	{
		ToggleFocused();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnBack(float value = 0, EActionTrigger reason = 0)
	{
		Close();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnCaption(float value = 0, EActionTrigger reason = 0)
	{
		StartCaption();
	}

	//------------------------------------------------------------------------------------------------
	// Captions
	//------------------------------------------------------------------------------------------------
	//! Start writing a caption for the focused frame. Public for the self-test.
	void StartCaption()
	{
		if (!m_Sheet || !m_wRoot || !m_Sheet.m_aFrames.IsIndexValid(m_iFocused) || m_iEditingPhotoId != -1 || m_iPendingCaptionPhotoId != -1)
			return;

		if (!m_Sheet.m_bPlayerCaptions)
		{
			SetMessage(WP_PictureDesk.DescribeResult(WP_ESelectResult.CAPTIONS_OFF, m_Sheet.m_iMaxSelects), COLOR_TEXT_SOFT);
			Refresh();
			return;
		}

		WP_ContactFrame frame = m_Sheet.m_aFrames[m_iFocused];

		// The edit box takes the typing (and opens the console keyboard); it is almost transparent, and the caption
		// area of the detail panel shows the text instead, so its look doesn't depend on a layout.
		m_wEditBox = EditBoxWidget.Cast(GetGame().GetWorkspace().CreateWidget(WidgetType.EditBoxWidgetTypeID, WidgetFlags.VISIBLE, Color.FromInt(0x02FFFFFF), 10, m_wRoot));
		if (!m_wEditBox)
		{
			SetMessage("Typing a caption isn't available here.", COLOR_SELECT);
			Refresh();
			return;
		}

		WP_UIHelper.Place(m_wEditBox, 0, 0, 4, 4);
		m_wEditBox.SetText(frame.m_sCaption);
		m_wEditBox.SetVirtualKeyboardTitle("Caption");
		m_wEditBox.SetVirtualKeyboardDesc(string.Format("Up to %1 characters. Leave empty for the automatic caption.", m_Sheet.m_iMaxCaptionLength));

		m_iEditingPhotoId = frame.m_iPhotoId;
		m_bEditSeenWriteMode = false;
		m_iEditTicks = 0;

		// Arrows, Q/E and Enter belong to the text while typing
		StopListening(true);
		GetGame().GetWorkspace().SetFocusedWidget(m_wEditBox);
		m_wEditBox.ActivateWriteMode();
		Refresh();
	}

	//------------------------------------------------------------------------------------------------
	//! Typed text so far, with a cursor.
	protected string EditDisplayText()
	{
		string text;
		if (m_wEditBox)
			text = m_wEditBox.GetText();

		return text + "_";
	}

	//------------------------------------------------------------------------------------------------
	protected void TickEditing()
	{
		GetGame().GetInputManager().ActivateContext("MenuTextEditContext");
		UpdateHint();

		if (!m_wEditBox)
		{
			FinishCaption(false);
			return;
		}

		// Keep within the limit as the player types
		string text = m_wEditBox.GetText();
		if (m_Sheet.m_iMaxCaptionLength > 0 && text.Length() > m_Sheet.m_iMaxCaptionLength)
		{
			text = text.Substring(0, m_Sheet.m_iMaxCaptionLength);
			m_wEditBox.SetText(text);
		}

		if (m_wCaptionText)
			m_wCaptionText.SetText(EditDisplayText());

		m_iEditTicks++;
		if (m_wEditBox.IsInWriteMode())
		{
			m_bEditSeenWriteMode = true;
			return;
		}

		// Enter or Esc (or the console keyboard closing) ends write mode: keep what was typed.
		if (m_bEditSeenWriteMode)
		{
			FinishCaption(true);
			return;
		}

		// Write mode never started (no keyboard focus): give up rather than leave the sheet stuck.
		if (m_iEditTicks > 30)
		{
			SetMessage("Typing a caption isn't available here.", COLOR_SELECT);
			FinishCaption(false);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Stop writing; send the caption to the server if send is true.
	protected void FinishCaption(bool send)
	{
		int photoId = m_iEditingPhotoId;
		string text;
		if (m_wEditBox)
			text = m_wEditBox.GetText();

		EndEditBox();
		StartListening();

		if (send && photoId != -1)
			SendCaption(photoId, text);

		Refresh();
	}

	//------------------------------------------------------------------------------------------------
	//! Ask the server to store text as the caption of photoId. Public for the self-test.
	void SendCaption(int photoId, string text)
	{
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!controller)
			return;

		m_iPendingCaptionPhotoId = photoId;
		Refresh();
		controller.WP_SendCaption(photoId, text);
	}

	//------------------------------------------------------------------------------------------------
	protected void EndEditBox()
	{
		m_iEditingPhotoId = -1;
		if (!m_wEditBox)
			return;

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (workspace && workspace.GetFocusedWidget() == m_wEditBox)
			workspace.SetFocusedWidget(null);

		m_wEditBox.RemoveFromHierarchy();
		m_wEditBox = null;
	}

	//------------------------------------------------------------------------------------------------
	protected void ApplyCaptionResult(int photoId, string caption, int result)
	{
		if (photoId == m_iPendingCaptionPhotoId)
			m_iPendingCaptionPhotoId = -1;

		int index = m_Sheet.FindFrame(photoId);
		if (result != WP_ESelectResult.OK)
		{
			SetMessage(WP_PictureDesk.DescribeResult(result, m_Sheet.m_iMaxSelects), COLOR_SELECT);
		}
		else if (index >= 0)
		{
			m_Sheet.m_aFrames[index].m_sCaption = caption;
			if (caption.IsEmpty())
				SetMessage(string.Format("Frame %1 uses the automatic caption.", index + 1), COLOR_TEXT_SOFT);
			else
				SetMessage(string.Format("Caption saved for frame %1.", index + 1), COLOR_TEXT);
		}

		Refresh();
	}

	//------------------------------------------------------------------------------------------------
	//! For the self-test.
	WP_ContactSheet GetSheet()
	{
		return m_Sheet;
	}

	//------------------------------------------------------------------------------------------------
	int GetFocused()
	{
		return m_iFocused;
	}
}
