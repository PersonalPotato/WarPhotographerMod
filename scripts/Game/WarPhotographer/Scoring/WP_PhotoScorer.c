// War Photographer: turns a WP_Snapshot into scores and a story tag (plan: "Score categories", "Story tags").
// Owned by: Scoring. Formulas and defaults are tuned against the design pillars, still to be checked in a playtest.
//
// Order of work for one photo:
//   1. Five category scores, combined with the weights from WP_Settings into the base total.
//   2. Anti-exploit and variety rules (plan: "Anti-exploit rules", "Story tags and variety"), each a multiplier:
//      - body decay: each new series of shots of the same body or wreck by the same photographer is worth less;
//      - tag variety: each earlier photo on the same roll with the same story tag makes this one worth a little less;
//      - repeat shots: shots of the same subject a few seconds apart form a series and only the best one keeps its
//        score; the others are cut to m_fRepeatScoreFactor (an earlier best is cut when a later shot beats it).
//   The reason for every cut goes into WP_PhotoRecord.m_sScoreNotes so the breakdown explains the number.
// Not done here: safe zones (WP_Snapshot.m_bInSafeZone is set by Filing / the game mode once they exist).

class WP_PhotoScorer
{
	//------------------------------------------------------------------------------------------------
	//! Fill the score fields, story tag and main subject of record from snapshot.
	//! \param card Photos already on the same roll (not including record), for the tag variety rule. May be null.
	static void Score(notnull WP_Snapshot snapshot, notnull WP_PhotoRecord record, array<ref WP_PhotoRecord> card = null)
	{
		WP_SnapshotSubject main = snapshot.GetMainSubject();

		record.m_fSubject = ScoreSubject(main);
		record.m_fMoment = ScoreMoment(snapshot, main);
		record.m_fTechnical = ScoreTechnical(snapshot, main);
		record.m_fComposition = ScoreComposition(snapshot, main);
		record.m_fProximity = ScoreProximity(snapshot, main);
		record.m_eStoryTag = PickStoryTag(snapshot, main);

		float total = WeightedTotal(record);

		// A photo of nothing is not a photo
		if (!main)
			total *= 0.2;

		record.m_fBaseTotal = Math.Clamp(total, 0, 100);
		record.m_fTotal = record.m_fBaseTotal;
		record.m_bRepeat = false;
		record.m_sScoreNotes = string.Empty;

		if (main)
		{
			record.m_sMainSubject = DescribeSubject(main);
			record.m_iMainSubjectPlayerId = main.m_iPlayerId;
			record.m_vMainSubjectPosition = main.m_Entity.GetOrigin();
			ApplyRules(snapshot, main, record, card);
		}
		else
		{
			record.m_sMainSubject = "nothing in particular";
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Weighted mean of the five categories. Weights are normalised, so admin overrides need not add up to 1.
	static float WeightedTotal(notnull WP_PhotoRecord record)
	{
		WP_Settings settings = WP_Settings.Get();
		float weightSum = settings.m_fWeightSubject + settings.m_fWeightMoment + settings.m_fWeightTechnical
			+ settings.m_fWeightComposition + settings.m_fWeightProximity;
		if (weightSum <= 0)
			return 0;

		float total = record.m_fSubject * settings.m_fWeightSubject
			+ record.m_fMoment * settings.m_fWeightMoment
			+ record.m_fTechnical * settings.m_fWeightTechnical
			+ record.m_fComposition * settings.m_fWeightComposition
			+ record.m_fProximity * settings.m_fWeightProximity;

		return total / weightSum;
	}

	//------------------------------------------------------------------------------------------------
	//! Body decay, tag variety and the repeat-shot rule. record.m_fBaseTotal must be set.
	protected static void ApplyRules(WP_Snapshot snapshot, WP_SnapshotSubject main, WP_PhotoRecord record, array<ref WP_PhotoRecord> card)
	{
		WP_Settings settings = WP_Settings.Get();
		WP_ScoringMemory memory = WP_ScoringMemory.Get();
		int photographerId = record.m_iPhotographerId;
		float now = snapshot.m_fWorldTime;

		WP_ShotSeries series = memory.FindSeries(photographerId, main.m_Entity, main.m_bDead, now);

		// Body decay. Fixed per series, so every frame of one burst at a body gets the same factor and the repeat
		// rule below compares like with like.
		float bodyFactor = 1;
		if (series)
		{
			bodyFactor = series.m_fBodyFactor;
		}
		else if (main.m_bDead)
		{
			int earlier = memory.GetBodySeriesCount(photographerId, main.m_Entity);
			bodyFactor = PowInt(settings.m_fBodyRepeatFactor, earlier);
			memory.AddBodySeries(photographerId, main.m_Entity);
		}

		if (bodyFactor < 1)
			AddNote(record, string.Format("body already photographed (x%1)", FormatFactor(bodyFactor)));

		// Tag variety on the roll. The current best of this series does not count against its own retakes.
		WP_PhotoRecord seriesBest;
		if (series)
			seriesBest = series.m_Best;

		int sameTag = CountSameTag(card, record.m_eStoryTag, seriesBest);
		float varietyFactor = Math.Max(PowInt(settings.m_fTagRepeatFactor, sameTag), settings.m_fTagRepeatFloor);
		if (varietyFactor < 1)
			AddNote(record, string.Format("%1 earlier %2 on this roll (x%3)", sameTag, record.GetStoryTagName(), FormatFactor(varietyFactor)));

		record.m_fTotal = Math.Clamp(record.m_fBaseTotal * bodyFactor * varietyFactor, 0, 100);

		// Repeat shots: only the best of a series keeps its score.
		if (!series)
		{
			memory.StartSeries(photographerId, main.m_Entity, main.m_bDead, now, bodyFactor, record);
			return;
		}

		series.m_fLastTime = now;
		WP_PhotoRecord best = series.m_Best;
		if (!best || best.m_bFiled || record.m_fTotal > best.m_fTotal)
		{
			if (best && !best.m_bFiled)
				MarkRepeat(best, string.Format("beaten by #%1 of the same subject", record.m_iPhotoId));

			series.m_Best = record;
			return;
		}

		MarkRepeat(record, string.Format("repeat of #%1, only the best shot of a burst counts", best.m_iPhotoId));
	}

	//------------------------------------------------------------------------------------------------
	protected static void MarkRepeat(WP_PhotoRecord record, string why)
	{
		record.m_bRepeat = true;
		record.m_fTotal = record.m_fTotal * WP_Settings.Get().m_fRepeatScoreFactor;
		AddNote(record, why);
	}

	//------------------------------------------------------------------------------------------------
	//! Photos on the card with this tag that count for variety: not repeats, and good enough to matter.
	protected static int CountSameTag(array<ref WP_PhotoRecord> card, WP_EStoryTag tag, WP_PhotoRecord ignore)
	{
		if (!card || tag == WP_EStoryTag.NONE)
			return 0;

		float minScore = WP_Settings.Get().m_fTagCountMinScore;
		int count;
		foreach (WP_PhotoRecord other : card)
		{
			if (!other || other == ignore || other.m_bRepeat)
				continue;

			if (other.m_eStoryTag == tag && other.m_fBaseTotal >= minScore)
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	protected static void AddNote(WP_PhotoRecord record, string note)
	{
		if (record.m_sScoreNotes.IsEmpty())
			record.m_sScoreNotes = note;
		else
			record.m_sScoreNotes = record.m_sScoreNotes + "; " + note;
	}

	//------------------------------------------------------------------------------------------------
	//! value to the power n, for small whole n (no reliance on Math.Pow).
	static float PowInt(float value, int n)
	{
		float result = 1;
		for (int i = 0; i < n; i++)
		{
			result *= value;
		}

		return result;
	}

	//------------------------------------------------------------------------------------------------
	//! 0.343 -> "0.34"
	protected static string FormatFactor(float factor)
	{
		float rounded = Math.Round(factor * 100) / 100;
		return rounded.ToString();
	}

	//------------------------------------------------------------------------------------------------
	//! Subject: visible, unobstructed, large enough; faces beat backs.
	protected static float ScoreSubject(WP_SnapshotSubject main)
	{
		if (!main)
			return 0;

		float size = Math.Clamp(main.m_fFrameHeight / 0.3, 0, 1);
		float score = 100 * Math.Sqrt(size) * main.GetVisibleRatio();
		if (main.m_bIsCharacter && !main.m_bFacingCamera && !main.m_bDead)
			score *= 0.6;

		return score;
	}

	//------------------------------------------------------------------------------------------------
	//! Moment: an event in frame inside the timing window, closer to the peak scores higher.
	protected static float ScoreMoment(WP_Snapshot snapshot, WP_SnapshotSubject main)
	{
		float windowMs = WP_Settings.Get().m_fMomentWindow * 1000;
		float best;
		foreach (WP_Event evt : snapshot.m_aEventsInFrame)
		{
			float age = snapshot.m_fWorldTime - evt.m_fTime;
			float timing = Math.Clamp(1 - age / windowMs, 0, 1);
			float score = 100 * timing * GetEventWeight(evt.m_eType);
			if (score > best)
				best = score;
		}

		if (best > 0)
			return best;

		// No event in frame
		if (!main || IsPosed(snapshot, main))
			return 0;

		WP_Settings settings = WP_Settings.Get();

		// A body or wreck after the fact: the subject carries the photo, not the moment
		if (main.m_bDead)
			return settings.m_fMomentQuietAftermath;

		// Life going on: more for movement (a soldier running, a vehicle on the move) than for standing about
		float movement = Math.Clamp(main.m_fSpeed / 4, 0, 1);
		return settings.m_fMomentQuietMin + (settings.m_fMomentQuietMax - settings.m_fMomentQuietMin) * movement;
	}

	//------------------------------------------------------------------------------------------------
	protected static float GetEventWeight(WP_EEventType type)
	{
		// Story over gore (pillar 4): a medic at work or a flag going up is worth as much as a kill, and the instant of a
		// death is worth less than an explosion, so death-farming is never the best plan.
		switch (type)
		{
			case WP_EEventType.EXPLOSION: return 1.0;
			case WP_EEventType.VEHICLE_DESTROYED: return 1.0;
			case WP_EEventType.MEDICAL: return 0.95;
			case WP_EEventType.CAPTURE: return 0.95;
			case WP_EEventType.DEATH: return 0.8;
			case WP_EEventType.SHOT: return 0.75;
			case WP_EEventType.HIT: return 0.7;
		}

		return 0.5;
	}

	//------------------------------------------------------------------------------------------------
	//! Friendly, alive, standing still and looking at the camera (plan: anti-exploit).
	protected static bool IsPosed(WP_Snapshot snapshot, WP_SnapshotSubject main)
	{
		if (!main.m_bIsCharacter || main.m_bDead)
			return false;

		if (main.m_sFactionKey.IsEmpty() || main.m_sFactionKey != snapshot.m_sPhotographerFactionKey)
			return false;

		return main.m_fSpeed < 0.3 && main.m_bFacingCamera;
	}

	//------------------------------------------------------------------------------------------------
	//! Technical: focus inside depth of field, motion blur, exposure, grain.
	protected static float ScoreTechnical(WP_Snapshot snapshot, WP_SnapshotSubject main)
	{
		if (!main)
			return 0;

		WP_ShutterRequest req = snapshot.m_Request;
		float focal = WP_LensData.GetFocalLength(req.m_eLens);

		// Depth of field (thin lens, circle of confusion 0.03 mm), distances in mm
		float f = focal;
		float n = Math.Max(req.m_fAperture, 1);
		float s = Math.Max(req.m_fFocusDistance, 0.5) * 1000;
		float hyperfocal = f * f / (n * 0.03) + f;
		float nearLimit = s * (hyperfocal - f) / (hyperfocal + s - 2 * f);
		float farLimit = 1000000000;
		if (s < hyperfocal)
			farLimit = s * (hyperfocal - f) / (hyperfocal - s);

		float subjectMm = main.m_fDistance * 1000;
		float focus = 1;
		if (subjectMm < nearLimit)
			focus = Math.Clamp(subjectMm / nearLimit, 0, 1);
		else if (subjectMm > farLimit)
			focus = Math.Clamp(farLimit / subjectMm, 0, 1);

		// Motion blur, as a fraction of the frame height smeared while the shutter is open.
		float vfovRad = Math.Max(req.m_fVerticalFov, 1) * Math.DEG2RAD;

		// Subject blur: the subject crossing the frame
		float moveAngle = main.m_fSpeed * req.m_fShutterSpeed / Math.Max(main.m_fDistance, 0.5);
		float subjectBlur = moveAngle / vfovRad;

		// Camera blur: the photographer's hands (sway, suppression). m_fCameraShake is in degrees per second.
		float cameraBlur = Math.Max(req.m_fCameraShake, 0) * Math.DEG2RAD * req.m_fShutterSpeed / vfovRad;

		// Two independent smears add roughly in quadrature
		float blurFraction = Math.Sqrt(subjectBlur * subjectBlur + cameraBlur * cameraBlur);
		float sharpness = Math.Clamp(1 - blurFraction / Math.Max(WP_Settings.Get().m_fBlurLimit, 0.0001), 0, 1);

		// Exposure: auto is always right; otherwise compare camera EV to scene EV
		float exposure = 1;
		if (req.m_eExposureMode != WP_EExposureMode.AUTO)
		{
			float cameraEv = Math.Log2(n * n / Math.Max(req.m_fShutterSpeed, 0.0001)) - Math.Log2(req.m_iIso / 100.0);
			float sceneEv = GetSceneEv(snapshot.m_fTimeOfDay);
			exposure = Math.Clamp(1 - Math.AbsFloat(cameraEv - sceneEv) / 4, 0, 1);
		}

		// Grain from fast film
		float grain = 1;
		if (req.m_iIso >= 1600)
			grain = 0.85;
		else if (req.m_iIso >= 400)
			grain = 0.95;

		return 100 * focus * sharpness * exposure * grain;
	}

	//------------------------------------------------------------------------------------------------
	//! Rough scene brightness in EV at ISO 100 from time of day. Weather and interiors come later.
	protected static float GetSceneEv(float timeOfDay)
	{
		if (timeOfDay < 0)
			return 14;

		if (timeOfDay >= 8 && timeOfDay <= 17)
			return 15;

		if (timeOfDay >= 6 && timeOfDay <= 19)
			return 11;

		if (timeOfDay >= 5 && timeOfDay <= 20)
			return 7;

		return 3;
	}

	//------------------------------------------------------------------------------------------------
	//! Composition: thirds or deliberate centring, not cut by the edge, level horizon.
	protected static float ScoreComposition(WP_Snapshot snapshot, WP_SnapshotSubject main)
	{
		if (!main)
			return 0;

		// Frame coordinates 0-1
		float x = (main.m_fScreenX + 1) * 0.5;
		float y = (main.m_fScreenY + 1) * 0.5;

		float thirdsDist = 1;
		array<float> thirds = {1.0 / 3.0, 2.0 / 3.0};
		foreach (float tx : thirds)
		{
			foreach (float ty : thirds)
			{
				float d = Math.Sqrt((x - tx) * (x - tx) + (y - ty) * (y - ty));
				if (d < thirdsDist)
					thirdsDist = d;
			}
		}

		float centreDist = Math.Sqrt((x - 0.5) * (x - 0.5) + (y - 0.5) * (y - 0.5));

		float placement = Math.Clamp(1 - thirdsDist / 0.25, 0, 1);
		if (centreDist < 0.06)
			placement = Math.Max(placement, 0.85);

		float score = 30 + 70 * placement;

		if (main.IsCutByEdge())
			score -= 40;

		float roll = Math.AbsFloat(snapshot.m_Request.m_vAngles[2]);
		if (roll > 3)
			score -= Math.Min(roll * 2, 30);

		return Math.Clamp(score, 0, 100);
	}

	//------------------------------------------------------------------------------------------------
	//! Proximity: closeness to the subject, scaled down for long lenses, plus incoming fire.
	protected static float ScoreProximity(WP_Snapshot snapshot, WP_SnapshotSubject main)
	{
		if (!main || snapshot.m_bInSafeZone)
			return 0;

		// 100 at 5 m or closer, 0 at 150 m, falling off on a log scale
		float d = Math.Max(main.m_fDistance, 5);
		float closeness = Math.Clamp(1 - Math.Log2(d / 5) / Math.Log2(150 / 5), 0, 1);
		float score = 100 * closeness * WP_LensData.GetProximityFactor(snapshot.m_Request.m_eLens);

		score += Math.Min(snapshot.m_iIncomingFireNearby * 10, 30);
		return Math.Clamp(score, 0, 100);
	}

	//------------------------------------------------------------------------------------------------
	protected static WP_EStoryTag PickStoryTag(WP_Snapshot snapshot, WP_SnapshotSubject main)
	{
		if (!main)
			return WP_EStoryTag.NONE;

		if (main.m_bDead)
			return WP_EStoryTag.AFTERMATH;

		foreach (WP_Event evt : snapshot.m_aEventsInFrame)
		{
			if (evt.m_eType == WP_EEventType.SHOT || evt.m_eType == WP_EEventType.HIT || evt.m_eType == WP_EEventType.EXPLOSION || evt.m_eType == WP_EEventType.DEATH)
				return WP_EStoryTag.ACTION;
		}

		if (main.m_bIsVehicle)
			return WP_EStoryTag.MACHINE;

		return WP_EStoryTag.HUMAN;
	}

	//------------------------------------------------------------------------------------------------
	protected static string DescribeSubject(WP_SnapshotSubject main)
	{
		string kind = "soldier";
		if (main.m_bIsVehicle)
			kind = "vehicle";

		string state = "";
		if (main.m_bDead && main.m_bIsVehicle)
			state = "destroyed ";
		else if (main.m_bDead)
			state = "dead ";

		string faction = main.m_sFactionKey;
		if (faction.IsEmpty())
			faction = "unknown";

		return string.Format("%1%2 %3, %4 m", state, faction, kind, Math.Round(main.m_fDistance));
	}
}
