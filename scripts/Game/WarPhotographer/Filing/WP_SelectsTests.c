// War Photographer: checks for the contact sheet and selects (picture desk rules, the sheet's wire format, front page
// candidates, the screen opening and closing) and captions (automatic captions from a snapshot, player captions).
// Diag builds only; WP_SelfTest runs them right after its filing step.
// Owned by: Filing.
//
// Adds a few made-up records to the gallery for the rule checks and takes them out again at the end, so a playtest
// that carries on afterwards (-wpSelfTestStay) doesn't see them on the contact sheet or the front page.
//
// With -wpSelfTestSheet it also opens a made-up 20-frame sheet for two screenshots
// ($profile:WarPhotographer/selftest_sheet.bmp and selftest_sheet_focus.bmp), without locking the character.

#ifdef ENABLE_DIAG
class WP_SelectsTests
{
	protected static const int OTHER_PLAYER = 990003;
	protected static const int FAKE_ID_BASE = 880000;

	protected int m_iFailures;
	protected ref array<ref WP_PhotoRecord> m_aFakes = {};

	//------------------------------------------------------------------------------------------------
	//! Run every check for playerId, whose character stands near a press point and has just filed.
	//! Returns the number of failures.
	static int Run(int playerId, IEntity character)
	{
		WP_SelectsTests tests = new WP_SelectsTests();
		tests.TestSheetOpenedOnFiling();
		tests.AddFakes(playerId);
		tests.TestRules(playerId, character);
		tests.TestWire(playerId);
		tests.TestFrontPage(playerId, character);
		tests.TestPlayerCaptions(playerId, character);
		tests.TestAutoCaptions(character);
		tests.TestScreen(playerId);
		tests.RemoveFakes();

		if (System.IsCLIParam("wpSelfTestSheet"))
			GetGame().GetCallqueue().CallLater(ShowDemoSheet, 500);

		return tests.m_iFailures;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS selects: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL selects: " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Filing should have opened the sheet; close it again so the rest of the self-test has its controls back.
	protected void TestSheetOpenedOnFiling()
	{
		if (!WP_Settings.Get().m_bOpenContactSheetOnFiling || System.IsConsoleApp())
			return;

		Check(WP_ContactSheetUI.IsOpen(), "filing opened the contact sheet");
		WP_ContactSheet sheet = WP_ContactSheetUI.Get().GetSheet();
		Check(sheet && sheet.CountNew() > 0, "the frames just filed are marked new");
		WP_ContactSheetUI.Get().Close(false);
		Check(!WP_ContactSheetUI.IsOpen(), "contact sheet closes");
	}

	//------------------------------------------------------------------------------------------------
	protected WP_PhotoRecord MakeRecord(int id, int photographerId, float total, WP_EStoryTag tag, string subject)
	{
		WP_PhotoRecord record = new WP_PhotoRecord();
		record.m_iPhotoId = id;
		record.m_iPhotographerId = photographerId;
		record.m_sPhotographerName = "Test photographer";
		record.m_iFiledById = photographerId;
		record.m_sFiledByName = "Test photographer";
		record.m_bFiled = true;
		record.m_fTotal = total;
		record.m_fBaseTotal = total;
		record.m_fSubject = total;
		record.m_fMoment = total * 0.5;
		record.m_fTechnical = 60;
		record.m_fComposition = 40;
		record.m_fProximity = 70;
		record.m_eStoryTag = tag;
		record.m_eLens = WP_ELens.STANDARD_50;
		record.m_sMainSubject = subject;
		record.m_sAutoCaption = "Auto caption for " + subject;
		record.m_fTimeOfDay = 14.5;
		return record;
	}

	//------------------------------------------------------------------------------------------------
	protected void AddFakes(int playerId)
	{
		array<ref WP_PhotoRecord> gallery = WP_GalleryManager.Get().GetPhotos();

		m_aFakes.Insert(MakeRecord(FAKE_ID_BASE + 1, playerId, 55, WP_EStoryTag.HUMAN, "Medic|at work"));
		m_aFakes.Insert(MakeRecord(FAKE_ID_BASE + 2, playerId, 95, WP_EStoryTag.ACTION, "Squad under fire"));

		WP_PhotoRecord repeatRecord = MakeRecord(FAKE_ID_BASE + 3, playerId, 0, WP_EStoryTag.ACTION, "Squad under fire again");
		repeatRecord.m_bRepeat = true;
		m_aFakes.Insert(repeatRecord);

		// Shot by our player, carried in by someone else: on both sheets
		WP_PhotoRecord carried = MakeRecord(FAKE_ID_BASE + 4, playerId, 70, WP_EStoryTag.MACHINE, "BTR at the crossroads");
		carried.m_iFiledById = OTHER_PLAYER;
		m_aFakes.Insert(carried);

		// Someone else's photo entirely
		m_aFakes.Insert(MakeRecord(FAKE_ID_BASE + 5, OTHER_PLAYER, 80, WP_EStoryTag.AFTERMATH, "Burnt-out truck"));

		foreach (WP_PhotoRecord fake : m_aFakes)
		{
			gallery.Insert(fake);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void RemoveFakes()
	{
		array<ref WP_PhotoRecord> gallery = WP_GalleryManager.Get().GetPhotos();
		foreach (WP_PhotoRecord fake : m_aFakes)
		{
			gallery.RemoveItemOrdered(fake);
		}

		m_aFakes.Clear();
		WP_GalleryManager.Get().Save();
	}

	//------------------------------------------------------------------------------------------------
	protected void TestRules(int playerId, IEntity character)
	{
		WP_PictureDesk desk = WP_PictureDesk.Get();
		WP_Settings settings = WP_Settings.Get();

		array<WP_PhotoRecord> sheet = {};
		desk.GetSheetRecords(playerId, sheet);
		Check(sheet.Count() >= 4, string.Format("sheet holds the player's filed photos (%1)", sheet.Count()));
		Check(!sheet.Contains(m_aFakes[4]), "sheet leaves out other photographers' photos");
		bool ordered = true;
		for (int i = 1; i < sheet.Count(); i++)
		{
			if (sheet[i - 1].m_iPhotoId > sheet[i].m_iPhotoId)
				ordered = false;
		}

		Check(ordered, "sheet is in shot order");

		Check(character && WP_PressPointComponent.FindNear(character.GetOrigin(), settings.m_fContactSheetRange) != null, "the photographer counts as near the press point");
		Check(WP_PressPointComponent.FindNear(character.GetOrigin() + "2000 0 2000", settings.m_fContactSheetRange) == null, "2 km away is not near a press point");

		int before = desk.CountSelects(playerId);
		Check(desk.ApplySelect(playerId, m_aFakes[0].m_iPhotoId, true, character) == WP_ESelectResult.OK, "pick a frame");
		Check(desk.CountSelects(playerId) == before + 1 && m_aFakes[0].m_iSelectedById == playerId, "the pick is stored on the record");
		Check(desk.ApplySelect(playerId, m_aFakes[0].m_iPhotoId, true, character) == WP_ESelectResult.OK && desk.CountSelects(playerId) == before + 1, "picking the same frame twice counts once");

		Check(desk.ApplySelect(playerId, m_aFakes[0].m_iPhotoId, true, null) == WP_ESelectResult.NOT_AT_PRESS_POINT || settings.m_fContactSheetRange <= 0, "no picks without being at a press point");
		Check(desk.ApplySelect(playerId, FAKE_ID_BASE + 99, true, character) == WP_ESelectResult.NOT_FOUND, "unknown photo id is refused");
		Check(desk.ApplySelect(playerId, m_aFakes[4].m_iPhotoId, true, character) == WP_ESelectResult.NOT_YOURS, "can't pick another photographer's photo");
		Check(desk.ApplySelect(OTHER_PLAYER, m_aFakes[0].m_iPhotoId, false, character) == WP_ESelectResult.NOT_YOURS, "can't drop someone else's pick");
		Check(m_aFakes[0].m_iSelectedById == playerId, "someone else's drop left the pick alone");

		if (!settings.m_bAllowRepeatSelects)
			Check(desk.ApplySelect(playerId, m_aFakes[2].m_iPhotoId, true, character) == WP_ESelectResult.REPEAT, "repeat frames can't be picked");

		// A roll carried in by a teammate: whoever picks first holds it
		Check(desk.ApplySelect(OTHER_PLAYER, m_aFakes[3].m_iPhotoId, true, character) == WP_ESelectResult.OK, "the carrier can pick a photo they carried in");
		Check(desk.ApplySelect(playerId, m_aFakes[3].m_iPhotoId, true, character) == WP_ESelectResult.TAKEN, "a frame someone else picked is taken");
		Check(desk.ApplySelect(OTHER_PLAYER, m_aFakes[3].m_iPhotoId, false, character) == WP_ESelectResult.OK && m_aFakes[3].m_iSelectedById == 0, "the carrier can drop it again");

		// The limit
		int savedMax = settings.m_iMaxSelects;
		settings.m_iMaxSelects = desk.CountSelects(playerId);
		Check(desk.ApplySelect(playerId, m_aFakes[1].m_iPhotoId, true, character) == WP_ESelectResult.LIMIT_REACHED, "no more picks than the limit");
		settings.m_iMaxSelects = savedMax;

		Check(desk.ApplySelect(playerId, m_aFakes[0].m_iPhotoId, false, character) == WP_ESelectResult.OK && m_aFakes[0].m_iSelectedById == 0, "drop a pick");
		Check(desk.CountSelects(playerId) == before, "dropping gives the pick back");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestWire(int playerId)
	{
		WP_PictureDesk desk = WP_PictureDesk.Get();
		m_aFakes[1].m_iSelectedById = playerId;

		array<int> newIds = {m_aFakes[0].m_iPhotoId};
		WP_ContactSheet sheet = desk.BuildSheet(playerId, newIds);

		array<string> parts = {};
		sheet.ToWireParts(2, parts);
		int expectedParts = Math.Max((sheet.m_aFrames.Count() + 1) / 2, 1);
		Check(parts.Count() == expectedParts, string.Format("sheet splits into parts of 2 frames (%1 frames, %2 parts)", sheet.m_aFrames.Count(), parts.Count()));

		WP_ContactSheet back = WP_ContactSheet.FromWireParts(parts);
		Check(back != null && back.m_aFrames.Count() == sheet.m_aFrames.Count(), "sheet survives the wire");
		if (!back)
			return;

		Check(back.m_iMaxSelects == sheet.m_iMaxSelects && back.m_iSelectsUsed == sheet.m_iSelectsUsed, "header survives the wire");

		int medic = back.FindFrame(m_aFakes[0].m_iPhotoId);
		Check(medic >= 0 && back.m_aFrames[medic].m_bNew, "the new frame is marked new");
		Check(medic >= 0 && back.m_aFrames[medic].m_sSubject == "Medic/at work", "separators in text are cleaned");

		int squad = back.FindFrame(m_aFakes[1].m_iPhotoId);
		Check(squad >= 0 && back.m_aFrames[squad].m_iSelectedById == playerId && Math.Round(back.m_aFrames[squad].m_fTotal) == 95, "score and pick survive the wire");
		Check(squad >= 0 && !back.m_aFrames[squad].m_bNew, "older frames are not marked new");

		Check(medic >= 0 && back.m_aFrames[medic].m_sAutoCaption == "Auto caption for Medic/at work" && back.m_aFrames[medic].m_sCaption.IsEmpty(), "automatic caption survives the wire");

		int repeatIndex = back.FindFrame(m_aFakes[2].m_iPhotoId);
		Check(repeatIndex >= 0 && back.m_aFrames[repeatIndex].m_bRepeat, "repeat flag survives the wire");

		array<string> badParts = {"garbage"};
		Check(WP_ContactSheet.FromWireParts(badParts) == null, "a bad header is refused");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestFrontPage(int playerId, IEntity character)
	{
		array<ref WP_PhotoRecord> filed = WP_PhotoStore.Get().GetFiled();
		array<ref WP_PhotoRecord> candidates = {};

		// m_aFakes[1] is picked (TestWire)
		WP_PictureDesk.GetFrontPageCandidates(filed, candidates);
		bool onlySelects = !candidates.IsEmpty();
		foreach (WP_PhotoRecord candidate : candidates)
		{
			if (candidate.m_iSelectedById == 0)
				onlySelects = false;
		}

		if (WP_Settings.Get().m_bFrontPageSelectsOnly)
			Check(onlySelects, string.Format("front page runs only selects (%1 candidates)", candidates.Count()));

		WP_FrontPage page = WP_FrontPage.Compose(candidates, WP_Settings.Get().m_iFrontPageSupporting);
		Check(page.m_Lead && page.m_Lead.m_iPhotoId == m_aFakes[1].m_iPhotoId, "the best select leads the page");

		m_aFakes[1].m_iSelectedById = 0;
		WP_PictureDesk.GetFrontPageCandidates(filed, candidates);
		Check(candidates.Count() == filed.Count(), "with no selects at all, every filed photo can run");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestPlayerCaptions(int playerId, IEntity character)
	{
		WP_PictureDesk desk = WP_PictureDesk.Get();
		WP_Settings settings = WP_Settings.Get();
		WP_PhotoRecord squad = m_aFakes[1];

		Check(WP_PictureDesk.CleanCaption("  Squad at dawn..  ", 100) == "Squad at dawn", "caption is trimmed and loses its full stop");
		Check(WP_PictureDesk.CleanCaption("a|b\nc", 100) == "a/b c", "caption is one line without separators");
		Check(WP_PictureDesk.CleanCaption("abcdefghij", 4) == "abcd", "caption is cut to the limit");

		Check(squad.GetCaptionText() == squad.m_sAutoCaption, "with no caption written, the automatic one prints");
		Check(desk.ApplyCaption(playerId, squad.m_iPhotoId, "Pinned down at the bridge.", character) == WP_ESelectResult.OK, "write a caption");
		Check(squad.m_sCaption == "Pinned down at the bridge" && squad.GetCaptionText() == "Pinned down at the bridge", "the player's caption prints instead");

		WP_FrontPageEntry entry = WP_FrontPageEntry.FromRecord(squad);
		Check(entry.GetCaption().IndexOf("Pinned down at the bridge") == 0, "front page caption line starts with the player's caption");

		WP_FrontPage page = new WP_FrontPage();
		page.m_Lead = entry;
		WP_FrontPage pageBack = WP_FrontPage.FromWire(page.ToWire());
		Check(pageBack.m_Lead && pageBack.m_Lead.m_sCaption == "Pinned down at the bridge", "caption survives the front page wire");

		WP_ContactSheet sheet = desk.BuildSheet(playerId);
		array<string> parts = {};
		sheet.ToWireParts(50, parts);
		WP_ContactSheet back = WP_ContactSheet.FromWireParts(parts);
		int index = -1;
		if (back)
			index = back.FindFrame(squad.m_iPhotoId);

		Check(index >= 0 && back.m_aFrames[index].GetCaptionText() == "Pinned down at the bridge", "player caption survives the contact sheet wire");

		Check(desk.ApplyCaption(playerId, m_aFakes[4].m_iPhotoId, "Not mine", character) == WP_ESelectResult.NOT_YOURS, "can't caption another photographer's photo");
		Check(desk.ApplyCaption(playerId, squad.m_iPhotoId, "Elsewhere", null) == WP_ESelectResult.NOT_AT_PRESS_POINT || settings.m_fContactSheetRange <= 0, "no captions away from a press point");

		bool saved = settings.m_bPlayerCaptions;
		settings.m_bPlayerCaptions = false;
		Check(desk.ApplyCaption(playerId, squad.m_iPhotoId, "Off", character) == WP_ESelectResult.CAPTIONS_OFF, "a server can turn player captions off");
		settings.m_bPlayerCaptions = saved;

		Check(desk.ApplyCaption(playerId, squad.m_iPhotoId, "   ", character) == WP_ESelectResult.OK && squad.GetCaptionText() == squad.m_sAutoCaption, "an empty caption goes back to the automatic one");
	}

	//------------------------------------------------------------------------------------------------
	protected WP_SnapshotSubject MakeSubject(IEntity entity, string faction, float frameHeight, float distance)
	{
		WP_SnapshotSubject subject = new WP_SnapshotSubject();
		subject.m_Entity = entity;
		subject.m_bIsCharacter = true;
		subject.m_sFactionKey = faction;
		subject.m_fDistance = distance;
		subject.m_fFrameHeight = frameHeight;
		subject.m_iPointsTested = 3;
		subject.m_iPointsInFrame = 3;
		subject.m_iPointsVisible = 3;
		subject.m_bFacingCamera = true;
		return subject;
	}

	//------------------------------------------------------------------------------------------------
	protected string AutoCaption(WP_Snapshot snapshot, float timeOfDay)
	{
		WP_PhotoRecord record = new WP_PhotoRecord();
		record.m_fTimeOfDay = timeOfDay;
		string caption = WP_CaptionWriter.Write(snapshot, record);
		Print("[WarPhotographer] SELFTEST caption: \"" + caption + "\"", LogLevel.NORMAL);
		return caption;
	}

	//------------------------------------------------------------------------------------------------
	//! Automatic captions from made-up snapshots. The stand-in entity's role labels decide its noun, so these
	//! check the parts that don't depend on it.
	protected void TestAutoCaptions(IEntity entity)
	{
		if (!entity)
		{
			Check(false, "a character to stand in for caption subjects");
			return;
		}

		WP_Snapshot empty = new WP_Snapshot();
		Check(AutoCaption(empty, 12) == "An empty stretch of the front", "a photo of nothing says so");

		WP_Snapshot portrait = new WP_Snapshot();
		portrait.m_aSubjects.Insert(MakeSubject(entity, "USSR", 0.6, 5));
		string text = AutoCaption(portrait, 12);
		Check(text.IndexOf("Soviet") == 0 && text.IndexOf("looks into the lens") > 0, "close portrait: side and a look into the lens");

		WP_Snapshot dawn = new WP_Snapshot();
		dawn.m_aSubjects.Insert(MakeSubject(entity, "US", 0.6, 5));
		Check(AutoCaption(dawn, 6).IndexOf("at dawn") > 0, "early light reads as dawn");
		Check(AutoCaption(dawn, 22).IndexOf("at night") > 0, "late hours read as night");

		WP_Snapshot fallen = new WP_Snapshot();
		WP_SnapshotSubject dead = MakeSubject(entity, "FIA", 0.4, 12);
		dead.m_bDead = true;
		fallen.m_aSubjects.Insert(dead);
		Check(AutoCaption(fallen, 12).IndexOf("A fallen FIA") == 0, "a dead subject is written as fallen, not gore");

		WP_Snapshot squad = new WP_Snapshot();
		squad.m_aSubjects.Insert(MakeSubject(entity, "US", 0.6, 20));
		squad.m_aSubjects.Insert(MakeSubject(null, "US", 0.2, 25));
		squad.m_aSubjects.Insert(MakeSubject(null, "US", 0.2, 30));
		squad.m_iIncomingFireNearby = 2;
		string squadText = AutoCaption(squad, 12);
		Check(squadText.IndexOf("3 in frame") > 0 && squadText.IndexOf("under fire") > 0, "a group under fire is counted and says so");

		WP_Snapshot firing = new WP_Snapshot();
		firing.m_aSubjects.Insert(MakeSubject(entity, "USSR", 0.6, 20));
		WP_Event shot = new WP_Event();
		shot.m_eType = WP_EEventType.SHOT;
		shot.m_SubjectId = entity.GetID();
		firing.m_aEventsInFrame.Insert(shot);
		Check(AutoCaption(firing, 12).IndexOf("opens fire") > 0, "a subject that fires opens fire");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestScreen(int playerId)
	{
		if (System.IsConsoleApp())
			return;

		WP_ContactSheet sheet = WP_PictureDesk.Get().BuildSheet(playerId);
		WP_ContactSheetUI ui = WP_ContactSheetUI.Get();
		ui.Show(sheet, false);
		Check(WP_ContactSheetUI.IsOpen(), "contact sheet screen opens");
		if (sheet.m_aFrames.Count() > 1)
		{
			ui.MoveFocus(1);
			Check(ui.GetFocused() == 1, "focus moves to the next frame");
			ui.MoveFocus(-100);
			Check(ui.GetFocused() == 0, "focus stops at the first frame");
		}

		ui.Close(false);
		Check(!WP_ContactSheetUI.IsOpen(), "contact sheet screen closes");
	}

	//------------------------------------------------------------------------------------------------
	//! A made-up 20-frame sheet with a spread of tags and scores, two selects, one repeat and one picked by a
	//! teammate, for screenshots of the layout. Nothing here touches the gallery.
	protected static void ShowDemoSheet()
	{
		PlayerController local = GetGame().GetPlayerController();
		int me;
		if (local)
			me = local.GetPlayerId();

		WP_ContactSheet sheet = new WP_ContactSheet();
		sheet.m_sOwnerName = "Self-test photographer";
		sheet.m_iMaxSelects = WP_Settings.Get().m_iMaxSelects;
		sheet.m_bShowScores = true;

		array<string> subjects = {"US rifleman, 42 m", "Medic treating a wounded man", "BTR-70 at the crossroads", "Burnt-out Ural", "Squad crossing the road", "Soldiers resting by a wall"};
		array<WP_EStoryTag> tags = {WP_EStoryTag.ACTION, WP_EStoryTag.HUMAN, WP_EStoryTag.MACHINE, WP_EStoryTag.AFTERMATH, WP_EStoryTag.ACTION, WP_EStoryTag.HUMAN};
		array<string> captions = {"US soldier returns fire", "US medic at work under fire", "Soviet APC on the move", "A destroyed Soviet truck after the fighting", "US soldiers move up, 4 in frame", "FIA soldiers take a moment's rest at dusk"};
		for (int i = 0; i < 20; i++)
		{
			WP_ContactFrame frame = new WP_ContactFrame();
			frame.m_iPhotoId = FAKE_ID_BASE + 100 + i;
			frame.m_sPhotographerName = "Self-test photographer";
			frame.m_sSubject = subjects[i % subjects.Count()];
			frame.m_eStoryTag = tags[i % tags.Count()];
			frame.m_sAutoCaption = captions[i % captions.Count()];
			frame.m_eLens = WP_ELens.STANDARD_50;
			// The remainders are worked out as whole numbers first: the compiler refuses % inside a decimal sum
			int spreadTotal = (i * 37) % 75;
			frame.m_fTotal = 20 + spreadTotal;
			frame.m_fBaseTotal = frame.m_fTotal;
			int spreadSubject = (i * 13) % 70;
			frame.m_fSubject = 30 + spreadSubject;
			int spreadMoment = (i * 29) % 90;
			frame.m_fMoment = 10 + spreadMoment;
			int spreadTechnical = (i * 7) % 60;
			frame.m_fTechnical = 40 + spreadTechnical;
			int spreadComposition = (i * 17) % 80;
			frame.m_fComposition = 20 + spreadComposition;
			int spreadProximity = (i * 23) % 85;
			frame.m_fProximity = 15 + spreadProximity;
			frame.m_sGrid = "047 063";
			frame.m_fTimeOfDay = 9 + i * 0.25;
			frame.m_bNew = i >= 8;
			frame.m_bRepeat = i == 5;
			if (i == 5)
				frame.m_sNotes = "repeat of the frame before (same subject within 5 s)";

			sheet.m_aFrames.Insert(frame);
		}

		sheet.m_aFrames[3].m_iSelectedById = me;
		sheet.m_aFrames[3].m_sCaption = "The last truck out of Morton";
		sheet.m_aFrames[11].m_iSelectedById = me;
		sheet.m_aFrames[9].m_iSelectedById = OTHER_PLAYER;
		sheet.m_iSelectsUsed = 2;

		WP_ContactSheetUI.Get().Show(sheet, false);
		WP_ContactSheetUI.Get().MoveFocus(3);
		GetGame().GetCallqueue().CallLater(DemoScreenshot, 1500, false, "selftest_sheet");
	}

	//------------------------------------------------------------------------------------------------
	protected static void DemoScreenshot(string name)
	{
		Print("[WarPhotographer] SELFTEST screenshot " + name + " " + System.MakeScreenshot("$profile:WarPhotographer/" + name + ".bmp"), LogLevel.NORMAL);

		if (name == "selftest_sheet")
		{
			// Second shot: focus on the frame a teammate picked
			WP_ContactSheetUI.Get().MoveFocus(6);
			GetGame().GetCallqueue().CallLater(DemoScreenshot, 1000, false, "selftest_sheet_focus");
			return;
		}

		WP_ContactSheetUI.Get().Close(false);
	}
}
#endif
