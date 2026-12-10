// War Photographer: turns a WP_Snapshot into scores and a story tag (plan: "Score categories", "Story tags").
// Owned by: Scoring. Every formula here is a first guess for the phase 1 playtest; tune freely.
// Not yet implemented (Scoring thread): repeat-shot rule, body decay, tag variety on a card, safe-zone source.

class WP_PhotoScorer
{
	//------------------------------------------------------------------------------------------------
	//! Fill the score fields, story tag and main subject of record from snapshot.
	static void Score(notnull WP_Snapshot snapshot, notnull WP_PhotoRecord record)
	{
		WP_Settings settings = WP_Settings.Get();
		WP_SnapshotSubject main = snapshot.GetMainSubject();

		record.m_fSubject = ScoreSubject(main);
		record.m_fMoment = ScoreMoment(snapshot, main);
		record.m_fTechnical = ScoreTechnical(snapshot, main);
		record.m_fComposition = ScoreComposition(snapshot, main);
		record.m_fProximity = ScoreProximity(snapshot, main);
		record.m_eStoryTag = PickStoryTag(snapshot, main);

		float total = record.m_fSubject * settings.m_fWeightSubject
			+ record.m_fMoment * settings.m_fWeightMoment
			+ record.m_fTechnical * settings.m_fWeightTechnical
			+ record.m_fComposition * settings.m_fWeightComposition
			+ record.m_fProximity * settings.m_fWeightProximity;

		// A photo of nothing is not a photo
		if (!main)
			total *= 0.2;

		record.m_fTotal = Math.Clamp(total, 0, 100);

		if (main)
		{
			record.m_sMainSubject = DescribeSubject(main);
			record.m_iMainSubjectPlayerId = main.m_iPlayerId;
			record.m_vMainSubjectPosition = main.m_Entity.GetOrigin();
		}
		else
		{
			record.m_sMainSubject = "nothing in particular";
		}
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

		// No event: a little for a living subject, nothing for a posed friendly
		if (main && IsPosed(snapshot, main))
			return 0;

		if (main)
			return 15;

		return 0;
	}

	//------------------------------------------------------------------------------------------------
	protected static float GetEventWeight(WP_EEventType type)
	{
		switch (type)
		{
			case WP_EEventType.DEATH: return 1.0;
			case WP_EEventType.EXPLOSION: return 1.0;
			case WP_EEventType.VEHICLE_DESTROYED: return 1.0;
			case WP_EEventType.HIT: return 0.8;
			case WP_EEventType.CAPTURE: return 0.8;
			case WP_EEventType.MEDICAL: return 0.7;
			case WP_EEventType.SHOT: return 0.6;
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

		// Motion blur: how far the subject moves across the frame while the shutter is open
		float moveAngle = main.m_fSpeed * req.m_fShutterSpeed / Math.Max(main.m_fDistance, 0.5);
		float blurFraction = moveAngle / (req.m_fVerticalFov * Math.DEG2RAD);
		float sharpness = Math.Clamp(1 - blurFraction / 0.01, 0, 1);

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
