// War Photographer: checks for the front page wire format and the re-shoot's inputs. Diag builds only; WP_SelfTest
// runs them.
// Owned by: UI.

#ifdef ENABLE_DIAG
class WP_FrontPageTests
{
	protected int m_iFailures;

	//------------------------------------------------------------------------------------------------
	//! Run every check. Returns the number of failures.
	static int Run()
	{
		WP_FrontPageTests tests = new WP_FrontPageTests();
		tests.TestCameraOnWire();
		tests.TestOldWire();
		tests.TestReshootLook();
		return tests.m_iFailures;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS front page: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL front page: " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	protected WP_PhotoRecord MakeRecord()
	{
		WP_PhotoRecord record = new WP_PhotoRecord();
		record.m_iPhotoId = 880001;
		record.m_sPhotographerName = "Test";
		record.m_sMainSubject = "Rifleman, 40 m";
		record.m_fTimeOfDay = 13.5;
		record.m_vCameraPosition = Vector(4512.25, 18.5, 6120.75);
		record.m_vCameraAngles = Vector(87.5, -4.25, 0);
		record.m_eLens = WP_ELens.STANDARD_50;
		record.m_fAperture = 5.6;
		record.m_fShutterSpeed = 0.004;
		record.m_iIso = 400;
		record.m_fFocusDistance = 40;
		return record;
	}

	//------------------------------------------------------------------------------------------------
	protected void TestCameraOnWire()
	{
		WP_FrontPage page = new WP_FrontPage();
		page.m_Lead = WP_FrontPageEntry.FromRecord(MakeRecord());
		WP_FrontPageEntry back = WP_FrontPage.FromWire(page.ToWire()).m_Lead;

		Check(back != null, "page with camera data survives the wire");
		if (!back)
			return;

		Check(back.m_bHasCamera, "camera flag survives the wire");
		Check(vector.Distance(back.m_vCameraPosition, page.m_Lead.m_vCameraPosition) < 0.1, "camera position survives the wire");
		Check(vector.Distance(back.m_vCameraAngles, page.m_Lead.m_vCameraAngles) < 0.1, "camera angles survive the wire");
		Check(back.m_eLens == WP_ELens.STANDARD_50, "lens survives the wire");
		Check(Math.AbsFloat(back.m_fAperture - 5.6) < 0.01 && back.m_iIso == 400, "aperture and ISO survive the wire");
		Check(Math.AbsFloat(back.m_fShutterSpeed - 0.004) < 0.0001 && Math.AbsFloat(back.m_fFocusDistance - 40) < 0.01, "shutter and focus survive the wire");
		Check(back.HasExposure(), "re-shoot has exposure data");
	}

	//------------------------------------------------------------------------------------------------
	//! A WPFP2 page (from a server without this change) still reads, with no camera, so no re-shoot.
	protected void TestOldWire()
	{
		string wire = "WPFP2|3\n7|Test|Rifleman|1|55|047 063|13.5|Caption";
		WP_FrontPage page = WP_FrontPage.FromWire(wire);
		Check(page.m_Lead && page.m_Lead.m_iPhotoId == 7 && page.m_Lead.m_sCaption == "Caption", "old wire still reads");
		Check(page.m_Lead && !page.m_Lead.m_bHasCamera && !WP_PhotoReshoot.FromEntry(page.m_Lead), "old wire gets no re-shoot");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestReshootLook()
	{
		WP_FrontPageEntry entry = WP_FrontPageEntry.FromRecord(MakeRecord());
		bool wanted = WP_Settings.Get().m_bFrontPageReshoot && !System.IsConsoleApp();
		WP_PhotoReshoot reshoot = WP_PhotoReshoot.FromEntry(entry);
		Check((reshoot != null) == wanted, "a photo without an image gets a re-shoot when the setting is on");

		WP_PhotoThumbnail.Register(entry.m_iPhotoId, "$profile:WarPhotographer/selftest_missing.dds");
		Check(!WP_PhotoReshoot.FromEntry(entry), "a photo with an image gets no re-shoot");
		WP_PhotoThumbnail.Unregister(entry.m_iPhotoId);
	}
}
#endif
