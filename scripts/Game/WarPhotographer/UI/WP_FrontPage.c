// War Photographer: the round's front page as data, how it is picked, and how it travels (plan: "The front page").
// Owned by: UI. Filing agreed that UI owns composition; Filing supplies the filed records
// (WP_PhotoStore.Get().GetFiled(), backed by its gallery manager).
//
// Pick rules: the top-scoring filed photo is the lead; then up to N supporting shots, best first, taking one per story
// tag before any tag repeats, so the page shows a spread (pillar 4: story over gore).
//
// ToWire()/FromWire() flatten the page to one string so the server (WP_FrontPageDesk) can send it to every player
// with a single RPC; clients then call WP_FrontPageUI.ShowFromWire().

class WP_FrontPageEntry
{
	int m_iPhotoId;
	string m_sPhotographerName;
	string m_sSubject;
	WP_EStoryTag m_eStoryTag;
	float m_fTotal;
	string m_sGrid;			//!< six-figure grid reference, e.g. "047 063"
	float m_fTimeOfDay;		//!< 0-24, or -1 if unknown
	string m_sCaption;		//!< the player's caption, or the automatic one (WP_PhotoRecord.GetCaptionText)

	// Where and how the photo was taken, for the re-shoot when there is no image (WP_PhotoReshoot). WPFP3 and later.
	vector m_vCameraPosition;
	vector m_vCameraAngles;	//!< yaw, pitch, roll in degrees (WP_ShutterRequest.m_vAngles)
	WP_ELens m_eLens;
	float m_fAperture;		//!< 0 = unknown (older wire or record): re-shoot without the exposure look
	float m_fShutterSpeed;
	int m_iIso;
	float m_fFocusDistance;
	bool m_bHasCamera;		//!< the camera fields above are real

	// Authors, for the blocked-player filter (WP_UgcFilter). WPFP4 and later.
	int m_iPhotographerId;	//!< player who took the photo (author of its image), 0 if unknown
	int m_iCaptionById;		//!< player who typed m_sCaption, 0 if it is the automatic one or unknown
	string m_sAutoCaption;	//!< what prints instead of a typed caption this player may not see
	//! Client only, never on the wire: this player may not see the image (WP_UgcFilter), so show the captioned frame.
	bool m_bHideImage;

	//------------------------------------------------------------------------------------------------
	//! Exposure settings are known, so the re-shoot can apply the photo look.
	bool HasExposure()
	{
		return m_fAperture > 0 && m_fShutterSpeed > 0 && m_iIso > 0;
	}

	//------------------------------------------------------------------------------------------------
	static WP_FrontPageEntry FromRecord(notnull WP_PhotoRecord record)
	{
		WP_FrontPageEntry entry = new WP_FrontPageEntry();
		entry.m_iPhotoId = record.m_iPhotoId;
		entry.m_sPhotographerName = record.m_sPhotographerName;
		entry.m_sSubject = record.m_sMainSubject;
		entry.m_eStoryTag = record.m_eStoryTag;
		entry.m_fTotal = record.m_fTotal;
		entry.m_fTimeOfDay = record.m_fTimeOfDay;
		entry.m_sCaption = record.GetCaptionText();
		entry.m_iPhotographerId = record.m_iPhotographerId;
		entry.m_sAutoCaption = record.m_sAutoCaption;
		if (entry.m_sAutoCaption.IsEmpty())
			entry.m_sAutoCaption = record.m_sMainSubject;

		// A typed caption on an older record has no author: count it as the photographer's
		if (!record.m_sCaption.IsEmpty())
		{
			entry.m_iCaptionById = record.m_iCaptionById;
			if (entry.m_iCaptionById <= 0)
				entry.m_iCaptionById = record.m_iPhotographerId;
		}

		entry.m_vCameraPosition = record.m_vCameraPosition;
		entry.m_vCameraAngles = record.m_vCameraAngles;
		entry.m_eLens = record.m_eLens;
		entry.m_fAperture = record.m_fAperture;
		entry.m_fShutterSpeed = record.m_fShutterSpeed;
		entry.m_iIso = record.m_iIso;
		entry.m_fFocusDistance = record.m_fFocusDistance;
		entry.m_bHasCamera = record.m_vCameraPosition != vector.Zero;

		// Locate the story where the subject was; fall back to where the photographer stood.
		vector where = record.m_vMainSubjectPosition;
		if (where == vector.Zero)
			where = record.m_vCameraPosition;

		entry.m_sGrid = FormatGrid(where);
		return entry;
	}

	//------------------------------------------------------------------------------------------------
	//! Caption line under a photo: what, where, when, who.
	string GetCaption()
	{
		string caption = m_sCaption;
		if (caption.IsEmpty())
			caption = m_sSubject;

		if (caption.IsEmpty())
			caption = "Untitled";

		if (!m_sGrid.IsEmpty())
			caption += string.Format(", grid %1", m_sGrid);

		string time = FormatTimeOfDay(m_fTimeOfDay);
		if (!time.IsEmpty())
			caption += string.Format(", %1", time);

		return string.Format("%1. Photo: %2", caption, m_sPhotographerName);
	}

	//------------------------------------------------------------------------------------------------
	string GetTagLabel()
	{
		return TagLabel(m_eStoryTag);
	}

	//------------------------------------------------------------------------------------------------
	//! Label printed on a photo for its story tag (front page and contact sheet).
	static string TagLabel(WP_EStoryTag tag)
	{
		switch (tag)
		{
			case WP_EStoryTag.ACTION: return "ACTION";
			case WP_EStoryTag.AFTERMATH: return "AFTERMATH";
			case WP_EStoryTag.HUMAN: return "HUMAN";
			case WP_EStoryTag.MACHINE: return "MACHINE";
		}

		return "FEATURE";
	}

	//------------------------------------------------------------------------------------------------
	//! Six-figure grid reference, 100 m squares, zero padded like the in-game map.
	static string FormatGrid(vector pos)
	{
		int gridX, gridZ;
		SCR_MapEntity.GetGridPos(pos, gridX, gridZ, 2, 4);
		return string.Format("%1 %2", gridX.ToString(3), gridZ.ToString(3));
	}

	//------------------------------------------------------------------------------------------------
	static string FormatTimeOfDay(float timeOfDay)
	{
		if (timeOfDay < 0)
			return string.Empty;

		int hours = Math.Floor(timeOfDay);
		int minutes = Math.Floor((timeOfDay - hours) * 60);
		return string.Format("%1%2 hrs", hours.ToString(2), minutes.ToString(2));
	}
}

class WP_FrontPage
{
	//! WPFP2 added the caption, WPFP3 the camera, WPFP4 the authors; older still read
	protected static const string WIRE_VERSION = "WPFP4";
	protected static const int CAMERA_FIRST_FIELD = 8;	//!< WPFP3: fields 8-19 are the camera (see ToWire)
	protected static const int AUTHORS_FIRST_FIELD = 20;	//!< WPFP4: photographer id, caption author id, automatic caption
	protected static const string FIELD_SEP = "|";
	protected static const string ENTRY_SEP = "\n";

	ref WP_FrontPageEntry m_Lead;
	ref array<ref WP_FrontPageEntry> m_aSupporting = {};
	int m_iPhotosFiled;		//!< how many photos were filed this round, for the "N photographs filed" line

	//------------------------------------------------------------------------------------------------
	bool IsEmpty()
	{
		return !m_Lead;
	}

	//------------------------------------------------------------------------------------------------
	//! All entries in page order: lead first.
	void GetEntries(notnull array<WP_FrontPageEntry> entries)
	{
		entries.Clear();
		if (m_Lead)
			entries.Insert(m_Lead);

		foreach (WP_FrontPageEntry entry : m_aSupporting)
		{
			entries.Insert(entry);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Headline from the lead's story tag and place. Plain English, no gore (pillar 4).
	string GetHeadline()
	{
		if (!m_Lead)
			return "A QUIET DAY ON THE LINE";

		switch (m_Lead.m_eStoryTag)
		{
			case WP_EStoryTag.ACTION: return string.Format("FIGHTING ERUPTS AT GRID %1", m_Lead.m_sGrid);
			case WP_EStoryTag.AFTERMATH: return string.Format("THE COST OF GRID %1", m_Lead.m_sGrid);
			case WP_EStoryTag.HUMAN: return "FACES OF THE FRONT";
			case WP_EStoryTag.MACHINE: return "ARMOUR ON THE MOVE";
		}

		return "DISPATCHES FROM THE FRONT";
	}

	//------------------------------------------------------------------------------------------------
	//! Build the page from filed records. Records are not modified.
	static WP_FrontPage Compose(array<ref WP_PhotoRecord> filed, int supportingCount)
	{
		WP_FrontPage page = new WP_FrontPage();
		if (!filed || filed.IsEmpty())
			return page;

		page.m_iPhotosFiled = filed.Count();

		// Best first (insertion sort: a round files tens of photos, not thousands)
		array<WP_PhotoRecord> sorted = {};
		foreach (WP_PhotoRecord record : filed)
		{
			// The spare frames of a burst score nothing and repeat a picture already in the running.
			if (!record || record.m_bRepeat)
				continue;

			int index = 0;
			while (index < sorted.Count() && sorted[index].m_fTotal >= record.m_fTotal)
			{
				index++;
			}

			sorted.InsertAt(record, index);
		}

		if (sorted.IsEmpty())
			return page;

		page.m_Lead = WP_FrontPageEntry.FromRecord(sorted[0]);

		array<WP_PhotoRecord> picked = {};
		array<WP_EStoryTag> usedTags = {sorted[0].m_eStoryTag};

		// Pass 1: best photo of each story tag not on the page yet
		for (int i = 1; i < sorted.Count() && picked.Count() < supportingCount; i++)
		{
			WP_PhotoRecord candidate = sorted[i];
			if (candidate.m_eStoryTag == WP_EStoryTag.NONE || usedTags.Contains(candidate.m_eStoryTag))
				continue;

			picked.Insert(candidate);
			usedTags.Insert(candidate.m_eStoryTag);
		}

		// Pass 2: fill the remaining slots with the best of the rest
		for (int j = 1; j < sorted.Count() && picked.Count() < supportingCount; j++)
		{
			if (!picked.Contains(sorted[j]))
				picked.Insert(sorted[j]);
		}

		// Supporting shots in score order
		for (int k = 1; k < sorted.Count(); k++)
		{
			if (picked.Contains(sorted[k]))
				page.m_aSupporting.Insert(WP_FrontPageEntry.FromRecord(sorted[k]));
		}

		return page;
	}

	//------------------------------------------------------------------------------------------------
	//! One string for a single broadcast RPC.
	string ToWire()
	{
		string wire = string.Format("%1%2%3", WIRE_VERSION, FIELD_SEP, m_iPhotosFiled);

		array<WP_FrontPageEntry> entries = {};
		GetEntries(entries);
		foreach (WP_FrontPageEntry entry : entries)
		{
			int tag = entry.m_eStoryTag;
			array<string> fields = {};
			fields.Insert(entry.m_iPhotoId.ToString());
			fields.Insert(Clean(entry.m_sPhotographerName));
			fields.Insert(Clean(entry.m_sSubject));
			fields.Insert(tag.ToString());
			fields.Insert(entry.m_fTotal.ToString());
			fields.Insert(Clean(entry.m_sGrid));
			fields.Insert(entry.m_fTimeOfDay.ToString());
			fields.Insert(Clean(entry.m_sCaption));

			// Camera for the re-shoot: plain numbers, one per field, so nothing depends on vector.ToString's format.
			string hasCamera = "0";
			if (entry.m_bHasCamera)
				hasCamera = "1";
			int lens = entry.m_eLens;
			fields.Insert(hasCamera);
			fields.Insert(entry.m_vCameraPosition[0].ToString());
			fields.Insert(entry.m_vCameraPosition[1].ToString());
			fields.Insert(entry.m_vCameraPosition[2].ToString());
			fields.Insert(entry.m_vCameraAngles[0].ToString());
			fields.Insert(entry.m_vCameraAngles[1].ToString());
			fields.Insert(entry.m_vCameraAngles[2].ToString());
			fields.Insert(lens.ToString());
			fields.Insert(entry.m_fAperture.ToString());
			fields.Insert(entry.m_fShutterSpeed.ToString());
			fields.Insert(entry.m_iIso.ToString());
			fields.Insert(entry.m_fFocusDistance.ToString());

			// Authors (WPFP4), for the blocked-player filter on each client
			fields.Insert(entry.m_iPhotographerId.ToString());
			fields.Insert(entry.m_iCaptionById.ToString());
			fields.Insert(Clean(entry.m_sAutoCaption));

			wire += ENTRY_SEP;
			wire += string.Join(FIELD_SEP, fields, false);
		}

		return wire;
	}

	//------------------------------------------------------------------------------------------------
	static WP_FrontPage FromWire(string wire)
	{
		WP_FrontPage page = new WP_FrontPage();

		array<string> lines = {};
		wire.Split(ENTRY_SEP, lines, false);
		if (lines.IsEmpty())
			return page;

		array<string> header = {};
		lines[0].Split(FIELD_SEP, header, false);
		if (header.Count() < 2 || (header[0] != WIRE_VERSION && header[0] != "WPFP3" && header[0] != "WPFP2" && header[0] != "WPFP1"))
		{
			WP_Log.Warning("Front page: unknown wire format, ignoring.");
			return page;
		}

		page.m_iPhotosFiled = header[1].ToInt();

		for (int i = 1; i < lines.Count(); i++)
		{
			array<string> fields = {};
			lines[i].Split(FIELD_SEP, fields, false);
			if (fields.Count() < 7)
				continue;

			WP_FrontPageEntry entry = new WP_FrontPageEntry();
			entry.m_iPhotoId = fields[0].ToInt();
			entry.m_sPhotographerName = fields[1];
			entry.m_sSubject = fields[2];
			int tag = fields[3].ToInt();
			entry.m_eStoryTag = tag;
			entry.m_fTotal = fields[4].ToFloat();
			entry.m_sGrid = fields[5];
			entry.m_fTimeOfDay = fields[6].ToFloat(-1);
			if (fields.Count() >= 8)
				entry.m_sCaption = fields[7];

			if (fields.Count() >= 20)
				ReadCamera(fields, CAMERA_FIRST_FIELD, entry);

			if (fields.Count() >= AUTHORS_FIRST_FIELD + 3)
			{
				entry.m_iPhotographerId = fields[AUTHORS_FIRST_FIELD].ToInt();
				entry.m_iCaptionById = fields[AUTHORS_FIRST_FIELD + 1].ToInt();
				entry.m_sAutoCaption = fields[AUTHORS_FIRST_FIELD + 2];
			}

			if (!page.m_Lead)
				page.m_Lead = entry;
			else
				page.m_aSupporting.Insert(entry);
		}

		return page;
	}

	//------------------------------------------------------------------------------------------------
	protected static void ReadCamera(notnull array<string> fields, int first, notnull WP_FrontPageEntry entry)
	{
		entry.m_bHasCamera = fields[first].ToInt() != 0;
		entry.m_vCameraPosition = Vector(fields[first + 1].ToFloat(), fields[first + 2].ToFloat(), fields[first + 3].ToFloat());
		entry.m_vCameraAngles = Vector(fields[first + 4].ToFloat(), fields[first + 5].ToFloat(), fields[first + 6].ToFloat());
		int lens = fields[first + 7].ToInt();
		entry.m_eLens = lens;
		entry.m_fAperture = fields[first + 8].ToFloat();
		entry.m_fShutterSpeed = fields[first + 9].ToFloat();
		entry.m_iIso = fields[first + 10].ToInt();
		entry.m_fFocusDistance = fields[first + 11].ToFloat();
	}

	//------------------------------------------------------------------------------------------------
	//! Player names can contain anything; keep the separators out.
	protected static string Clean(string text)
	{
		string cleaned = text;
		cleaned.Replace(FIELD_SEP, "/");
		cleaned.Replace(ENTRY_SEP, " ");
		return cleaned;
	}
}
