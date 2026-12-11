// War Photographer: checks for the blocked-player filter (WP_UgcFilter) and the author fields it reads off the front
// page and contact sheet wires. Diag builds only; WP_SelfTest runs them.
// Owned by: UI.

#ifdef ENABLE_DIAG
class WP_UgcFilterTests
{
	protected int m_iFailures;

	//------------------------------------------------------------------------------------------------
	//! Run every check. Returns the number of failures.
	static int Run()
	{
		WP_UgcFilterTests tests = new WP_UgcFilterTests();
		tests.TestRule();
		tests.TestAuthorsFromRecord();
		tests.TestPageWire();
		tests.TestSheetWire();
		tests.TestOwnContent();
		return tests.m_iFailures;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS ugc filter: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL ugc filter: " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	protected WP_PhotoRecord MakeRecord()
	{
		WP_PhotoRecord record = new WP_PhotoRecord();
		record.m_iPhotoId = 880101;
		record.m_iPhotographerId = 7;
		record.m_sPhotographerName = "Test";
		record.m_sMainSubject = "Rifleman, 40 m";
		record.m_sAutoCaption = "A rifleman crosses the road";
		record.m_fTimeOfDay = 13.5;
		return record;
	}

	//------------------------------------------------------------------------------------------------
	protected void TestRule()
	{
		// Decide(authorId, localPlayerId, privileged, restricted)
		Check(WP_UgcFilter.Decide(7, 3, true, false), "another player's content shows when allowed");
		Check(!WP_UgcFilter.Decide(7, 3, true, true), "a blocked author's content is hidden");
		Check(!WP_UgcFilter.Decide(7, 3, false, false), "no UGC privilege hides other players' content");
		Check(WP_UgcFilter.Decide(3, 3, false, true), "your own content always shows");
		Check(WP_UgcFilter.Decide(0, 3, true, false), "unknown author shows when UGC is allowed");
		Check(!WP_UgcFilter.Decide(0, 3, false, false), "unknown author is hidden without the UGC privilege");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestAuthorsFromRecord()
	{
		WP_PhotoRecord record = MakeRecord();
		WP_FrontPageEntry automatic = WP_FrontPageEntry.FromRecord(record);
		Check(automatic.m_iPhotographerId == 7, "page entry carries the photographer");
		Check(automatic.m_iCaptionById == 0, "an automatic caption has no author");

		record.m_sCaption = "Pinned down at the bridge";
		record.m_iCaptionById = 9;
		WP_FrontPageEntry typed = WP_FrontPageEntry.FromRecord(record);
		Check(typed.m_iCaptionById == 9 && typed.m_sAutoCaption == "A rifleman crosses the road", "a typed caption carries its author and the automatic one");

		record.m_iCaptionById = 0;
		WP_ContactFrame frame = WP_ContactFrame.FromRecord(record, false, true);
		Check(frame.m_iPhotographerId == 7 && frame.m_iCaptionById == 7, "an older typed caption counts as the photographer's");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestPageWire()
	{
		WP_PhotoRecord record = MakeRecord();
		record.m_sCaption = "Pinned down at the bridge";
		record.m_iCaptionById = 9;

		WP_FrontPage page = new WP_FrontPage();
		page.m_Lead = WP_FrontPageEntry.FromRecord(record);
		WP_FrontPageEntry back = WP_FrontPage.FromWire(page.ToWire()).m_Lead;
		Check(back && back.m_iPhotographerId == 7 && back.m_iCaptionById == 9, "authors survive the page wire");
		Check(back && back.m_sAutoCaption == "A rifleman crosses the road", "automatic caption survives the page wire");
		Check(back && !back.m_bHideImage, "the hide flag is never sent");

		// A WPFP3 page has no authors: the filter treats them as unknown
		string wire = "WPFP3|3\n7|Test|Rifleman|1|55|047 063|13.5|Caption|0|0|0|0|0|0|0|1|0|0|0|0";
		WP_FrontPageEntry old = WP_FrontPage.FromWire(wire).m_Lead;
		Check(old && old.m_iPhotoId == 7 && old.m_iPhotographerId == 0 && old.m_iCaptionById == 0, "WPFP3 page still reads, authors unknown");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestSheetWire()
	{
		WP_PhotoRecord record = MakeRecord();
		record.m_sCaption = "Pinned down at the bridge";
		record.m_iCaptionById = 9;
		WP_ContactFrame frame = WP_ContactFrame.FromRecord(record, true, true);
		WP_ContactFrame back = WP_ContactFrame.FromWire(frame.ToWire());
		Check(back && back.m_iPhotographerId == 7 && back.m_iCaptionById == 9, "authors survive the contact sheet wire");

		// A frame line from before the authors: 21 fields
		array<string> fields = {};
		frame.ToWire().Split(WP_ContactSheet.FIELD_SEP, fields, false);
		fields.Resize(21);
		WP_ContactFrame old = WP_ContactFrame.FromWire(string.Join(WP_ContactSheet.FIELD_SEP, fields, false));
		Check(old && old.m_iPhotoId == record.m_iPhotoId && old.m_iPhotographerId == 0, "older contact sheet line still reads, authors unknown");
	}

	//------------------------------------------------------------------------------------------------
	//! The local player's own photo and caption pass the live filter whatever their privileges.
	protected void TestOwnContent()
	{
		if (System.IsCLIParam("wpUgcHideAll"))
		{
			Print("[WarPhotographer] SELFTEST INFO ugc filter: -wpUgcHideAll is on, own-content check skipped", LogLevel.NORMAL);
			return;
		}

		int localPlayerId = SCR_PlayerController.GetLocalPlayerId();
		if (localPlayerId <= 0)
		{
			Print("[WarPhotographer] SELFTEST INFO ugc filter: no local player, own-content check skipped", LogLevel.NORMAL);
			return;
		}

		WP_PhotoRecord record = MakeRecord();
		record.m_iPhotographerId = localPlayerId;
		record.m_sCaption = "My own words";
		record.m_iCaptionById = localPlayerId;
		WP_FrontPageEntry entry = WP_FrontPageEntry.FromRecord(record);
		WP_UgcFilter.ApplyToEntry(entry);
		Check(!entry.m_bHideImage && entry.m_sCaption == "My own words", "your own photo and caption pass the filter");
	}
}
#endif
