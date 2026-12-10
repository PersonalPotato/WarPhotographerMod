// War Photographer: checks for the scoring rules on made-up snapshots. Diag builds only; WP_SelfTest runs them.
// Owned by: Scoring.
//
// Needs one real entity to stand in as the subject (the rules remember subjects by entity). Uses its own photographer
// ids, so it does not disturb the memory of real players.

#ifdef ENABLE_DIAG
class WP_ScorerTests
{
	protected static const int TEST_PHOTOGRAPHER = 990001;
	protected static const int TEST_PHOTOGRAPHER_2 = 990002;

	protected int m_iFailures;
	protected int m_iNextPhotoId = 900000;

	//------------------------------------------------------------------------------------------------
	//! Run every check. Returns the number of failures.
	static int Run(notnull IEntity subject)
	{
		WP_ScorerTests tests = new WP_ScorerTests();
		tests.TestCameraShake(subject);
		tests.TestRepeatShots(subject);
		tests.TestBodyDecay(subject);
		tests.TestTagVariety(subject);
		tests.TestPosedAndQuiet(subject);
		return tests.m_iFailures;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS scoring: " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL scoring: " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A clean 50mm shot of one enemy soldier standing still at 10 m on a thirds point, auto exposure, 1/250.
	protected WP_Snapshot MakeSnapshot(IEntity entity, float worldTime)
	{
		WP_ShutterRequest req = new WP_ShutterRequest();
		req.m_vPosition = entity.GetOrigin() + "0 1.6 -10";
		req.m_vAngles = "0 0 0";
		req.m_eLens = WP_ELens.STANDARD_50;
		req.m_fVerticalFov = WP_LensData.GetVerticalFov(WP_ELens.STANDARD_50);
		req.m_fAspect = 1.5;
		req.m_eExposureMode = WP_EExposureMode.AUTO;
		req.m_fFocusDistance = 10;
		req.m_fAperture = 5.6;
		req.m_fShutterSpeed = 0.004;
		req.m_iIso = 100;

		WP_SnapshotSubject main = new WP_SnapshotSubject();
		main.m_Entity = entity;
		main.m_bIsCharacter = true;
		main.m_sFactionKey = "USSR";
		main.m_fDistance = 10;
		main.m_fScreenX = -0.333;
		main.m_fScreenY = 0.333;
		main.m_fFrameHeight = 0.3;
		main.m_iPointsTested = 3;
		main.m_iPointsInFrame = 3;
		main.m_iPointsVisible = 3;
		main.m_bFacingCamera = true;
		main.m_fSpeed = 0;

		WP_Snapshot snapshot = new WP_Snapshot();
		snapshot.m_Request = req;
		snapshot.m_sPhotographerFactionKey = "US";
		snapshot.m_fWorldTime = worldTime;
		snapshot.m_aSubjects.Insert(main);
		return snapshot;
	}

	//------------------------------------------------------------------------------------------------
	protected WP_PhotoRecord ScoreIt(WP_Snapshot snapshot, int photographerId, array<ref WP_PhotoRecord> card = null)
	{
		WP_PhotoRecord record = new WP_PhotoRecord();
		record.m_iPhotoId = m_iNextPhotoId;
		m_iNextPhotoId++;
		record.m_iPhotographerId = photographerId;
		WP_PhotoScorer.Score(snapshot, record, card);
		return record;
	}

	//------------------------------------------------------------------------------------------------
	//! Unique far-apart times so the tests never fall into each other's bursts.
	protected float SlotTime(int slot)
	{
		return 10000000 + slot * 60000;
	}

	//------------------------------------------------------------------------------------------------
	protected void TestCameraShake(IEntity subject)
	{
		// Different photographer ids so the repeat rule does not join these shots
		WP_Snapshot steady = MakeSnapshot(subject, SlotTime(1));
		WP_PhotoRecord steadyRec = ScoreIt(steady, TEST_PHOTOGRAPHER);

		WP_Snapshot shaky = MakeSnapshot(subject, SlotTime(1));
		shaky.m_Request.m_fCameraShake = 30;
		WP_PhotoRecord shakyRec = ScoreIt(shaky, TEST_PHOTOGRAPHER_2);

		Check(steadyRec.m_fTechnical > 95, string.Format("steady 1/250 is sharp (technical %1)", steadyRec.m_fTechnical));
		Check(shakyRec.m_fTechnical < steadyRec.m_fTechnical && shakyRec.m_fTechnical > 20, string.Format("suppressed hands at 1/250 lose some sharpness (technical %1)", shakyRec.m_fTechnical));

		WP_Snapshot slow = MakeSnapshot(subject, SlotTime(2));
		slow.m_Request.m_fCameraShake = 30;
		slow.m_Request.m_fShutterSpeed = 1.0 / 30.0;
		WP_PhotoRecord slowRec = ScoreIt(slow, TEST_PHOTOGRAPHER);
		Check(slowRec.m_fTechnical < 1, string.Format("suppressed hands at 1/30 ruin the shot (technical %1)", slowRec.m_fTechnical));
	}

	//------------------------------------------------------------------------------------------------
	protected void TestRepeatShots(IEntity subject)
	{
		float t = SlotTime(3);

		WP_PhotoRecord first = ScoreIt(MakeSnapshot(subject, t), TEST_PHOTOGRAPHER);

		// Worse retake one second later: subject smaller in frame
		WP_Snapshot worse = MakeSnapshot(subject, t + 1000);
		worse.m_aSubjects[0].m_fFrameHeight = 0.1;
		WP_PhotoRecord worseRec = ScoreIt(worse, TEST_PHOTOGRAPHER);
		Check(worseRec.m_bRepeat && worseRec.m_fTotal < 1, string.Format("worse retake scores nothing (%1)", worseRec.m_fTotal));
		Check(!first.m_bRepeat && first.m_fTotal > 40, string.Format("first shot keeps its score (%1)", first.m_fTotal));

		// Better retake: the subject is running (more Moment), and the first shot loses its score
		WP_Snapshot better = MakeSnapshot(subject, t + 2000);
		better.m_aSubjects[0].m_fSpeed = 4;
		better.m_Request.m_fShutterSpeed = 0.0005;
		WP_PhotoRecord betterRec = ScoreIt(better, TEST_PHOTOGRAPHER);
		Check(!betterRec.m_bRepeat && betterRec.m_fTotal > 40, string.Format("better retake keeps its score (%1)", betterRec.m_fTotal));
		Check(first.m_bRepeat && first.m_fTotal < 1, string.Format("beaten first shot loses its score (%1: %2)", first.m_fTotal, first.m_sScoreNotes));

		// Long after the burst it is a fresh shot again
		WP_PhotoRecord later = ScoreIt(MakeSnapshot(subject, t + 30000), TEST_PHOTOGRAPHER);
		Check(!later.m_bRepeat, "same subject after the repeat window scores again");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestBodyDecay(IEntity subject)
	{
		float t = SlotTime(5);

		WP_Snapshot dead1 = MakeSnapshot(subject, t);
		dead1.m_aSubjects[0].m_bDead = true;
		WP_PhotoRecord rec1 = ScoreIt(dead1, TEST_PHOTOGRAPHER_2);
		Check(rec1.m_eStoryTag == WP_EStoryTag.AFTERMATH, "body is tagged Aftermath");
		Check(rec1.m_fTotal == rec1.m_fBaseTotal, string.Format("first photo of a body scores in full (%1)", rec1.m_fTotal));

		WP_Snapshot dead2 = MakeSnapshot(subject, t + 30000);
		dead2.m_aSubjects[0].m_bDead = true;
		WP_PhotoRecord rec2 = ScoreIt(dead2, TEST_PHOTOGRAPHER_2);
		float expected = rec2.m_fBaseTotal * WP_Settings.Get().m_fBodyRepeatFactor;
		Check(Math.AbsFloat(rec2.m_fTotal - expected) < 0.5, string.Format("second visit to the body decays (%1, expected %2)", rec2.m_fTotal, expected));

		WP_Snapshot dead3 = MakeSnapshot(subject, t + 60000);
		dead3.m_aSubjects[0].m_bDead = true;
		WP_PhotoRecord rec3 = ScoreIt(dead3, TEST_PHOTOGRAPHER_2);
		Check(rec3.m_fTotal < rec2.m_fTotal, string.Format("third visit decays further (%1)", rec3.m_fTotal));
	}

	//------------------------------------------------------------------------------------------------
	protected void TestTagVariety(IEntity subject)
	{
		array<ref WP_PhotoRecord> card = {};
		for (int i = 0; i < 3; i++)
		{
			WP_PhotoRecord earlier = new WP_PhotoRecord();
			earlier.m_eStoryTag = WP_EStoryTag.HUMAN;
			earlier.m_fBaseTotal = 60;
			earlier.m_fTotal = 60;
			card.Insert(earlier);
		}

		WP_PhotoRecord junk = new WP_PhotoRecord();
		junk.m_eStoryTag = WP_EStoryTag.HUMAN;
		junk.m_fBaseTotal = 5;
		card.Insert(junk);

		WP_PhotoRecord rec = ScoreIt(MakeSnapshot(subject, SlotTime(8)), TEST_PHOTOGRAPHER, card);
		Check(rec.m_eStoryTag == WP_EStoryTag.HUMAN, "soldier with no event is tagged Human");

		float factor = WP_PhotoScorer.PowInt(WP_Settings.Get().m_fTagRepeatFactor, 3);
		float expected = rec.m_fBaseTotal * Math.Max(factor, WP_Settings.Get().m_fTagRepeatFloor);
		Check(Math.AbsFloat(rec.m_fTotal - expected) < 0.5, string.Format("fourth Human on a roll is worth less (%1, expected %2)", rec.m_fTotal, expected));

		WP_PhotoRecord other = ScoreIt(MakeSnapshot(subject, SlotTime(9)), TEST_PHOTOGRAPHER_2, null);
		Check(other.m_fTotal == other.m_fBaseTotal, "no roll, no variety cut");
	}

	//------------------------------------------------------------------------------------------------
	protected void TestPosedAndQuiet(IEntity subject)
	{
		WP_Snapshot posed = MakeSnapshot(subject, SlotTime(10));
		posed.m_aSubjects[0].m_sFactionKey = "US";
		posed.m_aSubjects[0].m_fSpeed = 0;
		WP_PhotoRecord posedRec = ScoreIt(posed, TEST_PHOTOGRAPHER);
		Check(posedRec.m_fMoment == 0, "posed friendly gets no Moment");

		WP_Snapshot running = MakeSnapshot(subject, SlotTime(11));
		running.m_aSubjects[0].m_fSpeed = 5;
		WP_PhotoRecord runningRec = ScoreIt(running, TEST_PHOTOGRAPHER);
		Check(runningRec.m_fMoment > posedRec.m_fMoment && runningRec.m_fMoment >= WP_Settings.Get().m_fMomentQuietMax - 0.5, string.Format("running soldier with no event still has some Moment (%1)", runningRec.m_fMoment));
	}
}
#endif
