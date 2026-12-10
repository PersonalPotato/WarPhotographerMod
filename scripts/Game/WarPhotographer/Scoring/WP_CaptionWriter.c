// War Photographer: writes a one-line news caption for a photo from what the camera saw when the shutter fired.
// Owned by: Scoring (it reads the snapshot, like the scorer).
//
// Used whenever the player hasn't written a caption of their own (WP_PhotoRecord.GetCaptionText). Built only from
// the snapshot, so it describes what was actually in frame: who (faction, role or vehicle type, how many), what was
// happening (firing, under fire, a blast, medics at work, someone falling, a wreck) and the light. Plain wording, no
// gore (plan pillar 4: story over gore). Place and time are added by the front page caption line, not here.
//
// Examples: "US medic at work under fire", "Soviet soldiers move up, 4 in frame", "A destroyed FIA truck after the
// fighting", "FIA machine gunner opens fire at dusk", "US soldier looks into the lens".

class WP_CaptionWriter
{
	protected static const float RUNNING_SPEED = 3.0;		//!< m/s, a character moving faster than this is on the move
	protected static const float VEHICLE_MOVING_SPEED = 2.0;
	protected static const float CLOSE_PORTRAIT_DISTANCE = 8.0;

	//------------------------------------------------------------------------------------------------
	//! The caption for a photo, without a full stop. record supplies the time of day.
	static string Write(notnull WP_Snapshot snapshot, notnull WP_PhotoRecord record)
	{
		WP_SnapshotSubject main = snapshot.GetMainSubject();
		if (!main)
			return "An empty stretch of the front";

		int others = CountCompanions(snapshot, main);
		string who = DescribeWho(main, others);
		string doing = DescribeAction(snapshot, main, others > 0);

		string caption = who;
		if (!doing.IsEmpty())
			caption += " " + doing;

		string light = DescribeLight(record.m_fTimeOfDay);
		if (!light.IsEmpty())
			caption += " " + light;

		if (others >= 2 && !main.m_bDead)
			caption += string.Format(", %1 in frame", others + 1);

		return caption;
	}

	//------------------------------------------------------------------------------------------------
	//! Other visible characters of the main subject's side, alive, in frame.
	protected static int CountCompanions(WP_Snapshot snapshot, WP_SnapshotSubject main)
	{
		if (!main.m_bIsCharacter)
			return 0;

		int count;
		foreach (WP_SnapshotSubject subject : snapshot.m_aSubjects)
		{
			if (subject == main || !subject.IsVisible() || !subject.m_bIsCharacter || subject.m_bDead)
				continue;

			if (subject.m_sFactionKey == main.m_sFactionKey)
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	//! "US medic", "Soviet soldiers", "A fallen FIA soldier", "A destroyed Soviet APC".
	protected static string DescribeWho(WP_SnapshotSubject main, int companions)
	{
		string side = SideName(main.m_sFactionKey);
		string kind = KindName(main);

		if (main.m_bDead && main.m_bIsVehicle)
			return Join("A destroyed", side, kind);

		if (main.m_bDead)
			return Join("A fallen", side, kind);

		// A group reads as the group, unless the subject has a role worth naming
		if (companions >= 2 && main.m_bIsCharacter && kind == "soldier")
			return Join("", side, "soldiers");

		return Join("", side, kind);
	}

	//------------------------------------------------------------------------------------------------
	protected static string DescribeAction(WP_Snapshot snapshot, WP_SnapshotSubject main, bool group)
	{
		if (main.m_bDead)
		{
			if (HasEvent(snapshot, WP_EEventType.SHOT) || HasEvent(snapshot, WP_EEventType.EXPLOSION))
				return "as the fighting goes on";

			return "after the fighting";
		}

		bool firing = main.m_Entity && HasEvent(snapshot, WP_EEventType.SHOT, main.m_Entity);
		bool hit = main.m_Entity && HasEvent(snapshot, WP_EEventType.HIT, main.m_Entity);
		bool blast = HasEvent(snapshot, WP_EEventType.EXPLOSION);
		bool medical = HasEvent(snapshot, WP_EEventType.MEDICAL);
		bool comradeDown = HasEvent(snapshot, WP_EEventType.DEATH);
		bool wreck = HasEvent(snapshot, WP_EEventType.VEHICLE_DESTROYED);
		bool underFire = snapshot.m_iIncomingFireNearby > 0 || hit || HasEvent(snapshot, WP_EEventType.HIT);

		if (main.m_bIsVehicle)
		{
			if (firing)
				return "opens fire";

			if (blast)
				return "as a blast goes off nearby";

			if (main.m_fSpeed > VEHICLE_MOVING_SPEED)
				return "on the move";

			return "stands by";
		}

		if (medical)
		{
			if (underFire)
				return "at work under fire";

			if (group)
				return "tend to the wounded";

			return "tends to the wounded";
		}

		if (firing && underFire)
			return "returns fire";

		if (firing)
		{
			if (group)
				return "open fire";

			return "opens fire";
		}

		if (blast)
			return "as a blast goes off nearby";

		if (comradeDown)
			return "as a comrade falls";

		if (wreck)
		{
			if (group)
				return "pass a burning wreck";

			return "passes a burning wreck";
		}

		if (underFire)
		{
			if (group)
				return "take cover under fire";

			return "under fire";
		}

		if (main.m_fSpeed > RUNNING_SPEED)
		{
			if (group)
				return "move up";

			return "on the move";
		}

		if (main.m_bFacingCamera && main.m_fDistance <= CLOSE_PORTRAIT_DISTANCE)
			return "looks into the lens";

		if (group)
			return "take a moment's rest";

		return "on watch";
	}

	//------------------------------------------------------------------------------------------------
	protected static string DescribeLight(float timeOfDay)
	{
		if (timeOfDay < 0)
			return string.Empty;

		if (timeOfDay >= 5 && timeOfDay < 7)
			return "at dawn";

		if (timeOfDay >= 18 && timeOfDay < 20)
			return "at dusk";

		if (timeOfDay >= 20 || timeOfDay < 5)
			return "at night";

		return string.Empty;
	}

	//------------------------------------------------------------------------------------------------
	//! Events in frame of type; with subject, only events that happened to (or, for shots, were made by) it.
	protected static bool HasEvent(WP_Snapshot snapshot, WP_EEventType type, IEntity subject = null)
	{
		foreach (WP_Event evt : snapshot.m_aEventsInFrame)
		{
			if (!evt || evt.m_eType != type)
				continue;

			if (!subject || evt.m_SubjectId == subject.GetID())
				return true;
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Faction key as a newspaper would write it.
	static string SideName(string factionKey)
	{
		switch (factionKey)
		{
			case "US": return "US";
			case "USSR": return "Soviet";
			case "FIA": return "FIA";
			case "CIV": return "Civilian";
		}

		return factionKey;
	}

	//------------------------------------------------------------------------------------------------
	//! Role or vehicle type from the vanilla editor labels on the prefab, falling back to "soldier" / "vehicle".
	protected static string KindName(WP_SnapshotSubject main)
	{
		if (main.m_sFactionKey == "CIV" && main.m_bIsCharacter)
			return "man";

		SCR_EditableEntityUIInfo info;
		if (main.m_Entity)
		{
			SCR_EditableEntityComponent editable = SCR_EditableEntityComponent.GetEditableEntity(main.m_Entity);
			if (editable)
				info = SCR_EditableEntityUIInfo.Cast(editable.GetInfo());
		}

		if (main.m_bIsVehicle)
		{
			if (info)
			{
				if (info.HasEntityLabel(EEditableEntityLabel.VEHICLE_APC))
					return "APC";

				if (info.HasEntityLabel(EEditableEntityLabel.VEHICLE_TRUCK))
					return "truck";

				if (info.HasEntityLabel(EEditableEntityLabel.VEHICLE_CAR))
					return "jeep";

				if (info.HasEntityLabel(EEditableEntityLabel.VEHICLE_HELICOPTER))
					return "helicopter";

				if (info.HasEntityLabel(EEditableEntityLabel.VEHICLE_TURRET))
					return "gun position";
			}

			return "vehicle";
		}

		if (!info)
			return "soldier";

		if (info.HasEntityLabel(EEditableEntityLabel.ROLE_MEDIC))
			return "medic";

		if (info.HasEntityLabel(EEditableEntityLabel.ROLE_MACHINEGUNNER))
			return "machine gunner";

		if (info.HasEntityLabel(EEditableEntityLabel.ROLE_SHARPSHOOTER))
			return "marksman";

		if (info.HasEntityLabel(EEditableEntityLabel.ROLE_ANTITANK))
			return "anti-tank gunner";

		if (info.HasEntityLabel(EEditableEntityLabel.ROLE_LEADER))
			return "squad leader";

		if (info.HasEntityLabel(EEditableEntityLabel.ROLE_RADIOOPERATOR))
			return "radio operator";

		return "soldier";
	}

	//------------------------------------------------------------------------------------------------
	//! Join non-empty words with spaces.
	protected static string Join(string a, string b, string c)
	{
		string text = a;
		if (!b.IsEmpty())
		{
			if (!text.IsEmpty())
				text += " ";

			text += b;
		}

		if (!c.IsEmpty())
		{
			if (!text.IsEmpty())
				text += " ";

			text += c;
		}

		return text;
	}
}
