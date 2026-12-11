// War Photographer: a player's contact sheet as data, and how it travels (plan: "Filing", score breakdown per photo
// on filing). Owned by: UI. The server side (who may see and pick what) is Filing's WP_PictureDesk.
//
// A contact sheet is every filed photo a player shot or carried in this round, in shot order, with its score
// breakdown, caption and story tag, and who (if anyone) has picked it as a select. Built on the server from gallery
// records, flattened to strings, and sent in small parts (one RPC each) so a sheet of 100 frames never makes one huge
// message. The client puts the parts back together and opens WP_ContactSheetUI.
//
// Wire format, version WPCS1. Fields are separated by "|", lines by "\n".
//   header line: WPCS1|maxSelects|selectsUsed|showScores|frameCount|ownerName|playerCaptions|maxCaptionLength
//   frame line:  see WP_ContactFrame.ToWire
// Part 0 starts with the header line; every part carries whole frame lines.

class WP_ContactFrame
{
	int m_iPhotoId;
	string m_sPhotographerName;
	string m_sFiledByName;
	string m_sSubject;
	WP_EStoryTag m_eStoryTag;
	WP_ELens m_eLens;

	// Scores, 0-100. All zero when the server hides scores (WP_Settings.m_bContactSheetShowScores off).
	float m_fTotal;
	float m_fBaseTotal;
	float m_fSubject;
	float m_fMoment;
	float m_fTechnical;
	float m_fComposition;
	float m_fProximity;
	bool m_bRepeat;
	string m_sNotes;

	string m_sGrid;
	float m_fTimeOfDay = -1;

	//! Player who picked this frame as a select, 0 if nobody.
	int m_iSelectedById;
	//! Filed in the filing that opened this sheet.
	bool m_bNew;

	//! The player's own caption, empty if they haven't written one.
	string m_sCaption;
	//! Written from what was in frame (WP_CaptionWriter); used when m_sCaption is empty.
	string m_sAutoCaption;

	//! Authors, for the blocked-player filter (WP_UgcFilter): who took it, who typed m_sCaption (0 = unknown).
	int m_iPhotographerId;
	int m_iCaptionById;
	//! Client only, never on the wire: this player may not see the image, so show the captioned frame.
	bool m_bHideImage;

	protected static const int FIELD_COUNT = 21;

	//------------------------------------------------------------------------------------------------
	static WP_ContactFrame FromRecord(notnull WP_PhotoRecord record, bool isNew, bool withScores)
	{
		WP_ContactFrame frame = new WP_ContactFrame();
		frame.m_iPhotoId = record.m_iPhotoId;
		frame.m_sPhotographerName = record.m_sPhotographerName;
		frame.m_sFiledByName = record.m_sFiledByName;
		frame.m_sSubject = record.m_sMainSubject;
		frame.m_eStoryTag = record.m_eStoryTag;
		frame.m_eLens = record.m_eLens;
		frame.m_bRepeat = record.m_bRepeat;

		if (withScores)
		{
			frame.m_fTotal = record.m_fTotal;
			frame.m_fBaseTotal = record.m_fBaseTotal;
			frame.m_fSubject = record.m_fSubject;
			frame.m_fMoment = record.m_fMoment;
			frame.m_fTechnical = record.m_fTechnical;
			frame.m_fComposition = record.m_fComposition;
			frame.m_fProximity = record.m_fProximity;
			frame.m_sNotes = record.m_sScoreNotes;
		}

		vector where = record.m_vMainSubjectPosition;
		if (where == vector.Zero)
			where = record.m_vCameraPosition;

		frame.m_sGrid = WP_FrontPageEntry.FormatGrid(where);
		frame.m_fTimeOfDay = record.m_fTimeOfDay;
		frame.m_iSelectedById = record.m_iSelectedById;
		frame.m_bNew = isNew;
		frame.m_sCaption = record.m_sCaption;
		frame.m_sAutoCaption = record.m_sAutoCaption;
		frame.m_iPhotographerId = record.m_iPhotographerId;
		if (!record.m_sCaption.IsEmpty())
		{
			// A typed caption on an older record has no author: count it as the photographer's
			frame.m_iCaptionById = record.m_iCaptionById;
			if (frame.m_iCaptionById <= 0)
				frame.m_iCaptionById = record.m_iPhotographerId;
		}

		return frame;
	}

	//------------------------------------------------------------------------------------------------
	//! The player's caption if they wrote one, otherwise the automatic one (or the bare subject for old records).
	string GetCaptionText()
	{
		if (!m_sCaption.IsEmpty())
			return m_sCaption;

		if (!m_sAutoCaption.IsEmpty())
			return m_sAutoCaption;

		if (!m_sSubject.IsEmpty())
			return m_sSubject;

		return "Untitled";
	}

	//------------------------------------------------------------------------------------------------
	//! The full line the front page would print under this photo: caption, place, time, photographer.
	string GetCaption()
	{
		string caption = GetCaptionText();
		if (!m_sGrid.IsEmpty())
			caption += string.Format(", grid %1", m_sGrid);

		string time = WP_FrontPageEntry.FormatTimeOfDay(m_fTimeOfDay);
		if (!time.IsEmpty())
			caption += string.Format(", %1", time);

		return string.Format("%1. Photo: %2", caption, m_sPhotographerName);
	}

	//------------------------------------------------------------------------------------------------
	string GetTagLabel()
	{
		return WP_FrontPageEntry.TagLabel(m_eStoryTag);
	}

	//------------------------------------------------------------------------------------------------
	string ToWire()
	{
		int tag = m_eStoryTag;
		int lens = m_eLens;

		array<string> fields = {};
		fields.Insert(m_iPhotoId.ToString());
		fields.Insert(WP_ContactSheet.Clean(m_sPhotographerName));
		fields.Insert(WP_ContactSheet.Clean(m_sFiledByName));
		fields.Insert(WP_ContactSheet.Clean(m_sSubject));
		fields.Insert(tag.ToString());
		fields.Insert(lens.ToString());
		fields.Insert(m_fTotal.ToString());
		fields.Insert(m_fBaseTotal.ToString());
		fields.Insert(m_fSubject.ToString());
		fields.Insert(m_fMoment.ToString());
		fields.Insert(m_fTechnical.ToString());
		fields.Insert(m_fComposition.ToString());
		fields.Insert(m_fProximity.ToString());
		fields.Insert(WP_ContactSheet.BoolToWire(m_bRepeat));
		fields.Insert(WP_ContactSheet.Clean(m_sNotes));
		fields.Insert(WP_ContactSheet.Clean(m_sGrid));
		fields.Insert(m_fTimeOfDay.ToString());
		fields.Insert(m_iSelectedById.ToString());
		fields.Insert(WP_ContactSheet.BoolToWire(m_bNew));
		fields.Insert(WP_ContactSheet.Clean(m_sCaption));
		fields.Insert(WP_ContactSheet.Clean(m_sAutoCaption));
		fields.Insert(m_iPhotographerId.ToString());
		fields.Insert(m_iCaptionById.ToString());
		return string.Join(WP_ContactSheet.FIELD_SEP, fields, false);
	}

	//------------------------------------------------------------------------------------------------
	//! Null if the line is not a frame.
	static WP_ContactFrame FromWire(string line)
	{
		array<string> fields = {};
		line.Split(WP_ContactSheet.FIELD_SEP, fields, false);
		if (fields.Count() < FIELD_COUNT)
			return null;

		WP_ContactFrame frame = new WP_ContactFrame();
		frame.m_iPhotoId = fields[0].ToInt();
		frame.m_sPhotographerName = fields[1];
		frame.m_sFiledByName = fields[2];
		frame.m_sSubject = fields[3];
		int tag = fields[4].ToInt();
		frame.m_eStoryTag = tag;
		int lens = fields[5].ToInt();
		frame.m_eLens = lens;
		frame.m_fTotal = fields[6].ToFloat();
		frame.m_fBaseTotal = fields[7].ToFloat();
		frame.m_fSubject = fields[8].ToFloat();
		frame.m_fMoment = fields[9].ToFloat();
		frame.m_fTechnical = fields[10].ToFloat();
		frame.m_fComposition = fields[11].ToFloat();
		frame.m_fProximity = fields[12].ToFloat();
		frame.m_bRepeat = fields[13] == "1";
		frame.m_sNotes = fields[14];
		frame.m_sGrid = fields[15];
		frame.m_fTimeOfDay = fields[16].ToFloat(-1);
		frame.m_iSelectedById = fields[17].ToInt();
		frame.m_bNew = fields[18] == "1";
		frame.m_sCaption = fields[19];
		frame.m_sAutoCaption = fields[20];
		if (fields.Count() >= FIELD_COUNT + 2)
		{
			frame.m_iPhotographerId = fields[FIELD_COUNT].ToInt();
			frame.m_iCaptionById = fields[FIELD_COUNT + 1].ToInt();
		}

		return frame;
	}
}

class WP_ContactSheet
{
	static const string WIRE_VERSION = "WPCS1";
	static const string FIELD_SEP = "|";
	static const string LINE_SEP = "\n";

	string m_sOwnerName;			//!< whose sheet it is
	int m_iMaxSelects;
	int m_iSelectsUsed;				//!< selects the owner has made this round (all of them are on this sheet)
	bool m_bShowScores = true;
	bool m_bPlayerCaptions = true;	//!< the server lets players write their own captions
	int m_iMaxCaptionLength = 100;
	ref array<ref WP_ContactFrame> m_aFrames = {};

	//------------------------------------------------------------------------------------------------
	int CountNew()
	{
		int count;
		foreach (WP_ContactFrame frame : m_aFrames)
		{
			if (frame.m_bNew)
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	//! Index of the frame with this photo id, or -1.
	int FindFrame(int photoId)
	{
		foreach (int i, WP_ContactFrame frame : m_aFrames)
		{
			if (frame.m_iPhotoId == photoId)
				return i;
		}

		return -1;
	}

	//------------------------------------------------------------------------------------------------
	//! Flatten into parts of at most framesPerPart frames each (at least one part, even for an empty sheet).
	void ToWireParts(int framesPerPart, notnull array<string> outParts)
	{
		outParts.Clear();
		framesPerPart = Math.Max(framesPerPart, 1);

		int frameCount = m_aFrames.Count();
		array<string> header = {WIRE_VERSION, m_iMaxSelects.ToString(), m_iSelectsUsed.ToString(), BoolToWire(m_bShowScores),
			frameCount.ToString(), Clean(m_sOwnerName), BoolToWire(m_bPlayerCaptions), m_iMaxCaptionLength.ToString()};
		string part = string.Join(FIELD_SEP, header, false);
		int inPart;

		foreach (WP_ContactFrame frame : m_aFrames)
		{
			if (inPart >= framesPerPart)
			{
				outParts.Insert(part);
				part = string.Empty;
				inPart = 0;
			}

			if (!part.IsEmpty())
				part += LINE_SEP;

			part += frame.ToWire();
			inPart++;
		}

		outParts.Insert(part);
	}

	//------------------------------------------------------------------------------------------------
	//! Put a sheet back together from all of its parts, in order. Null if the header is missing or unknown.
	static WP_ContactSheet FromWireParts(notnull array<string> parts)
	{
		if (parts.IsEmpty())
			return null;

		WP_ContactSheet sheet;
		foreach (int p, string part : parts)
		{
			array<string> lines = {};
			part.Split(LINE_SEP, lines, false);

			foreach (int i, string line : lines)
			{
				if (p == 0 && i == 0)
				{
					sheet = ParseHeader(line);
					if (!sheet)
						return null;

					continue;
				}

				WP_ContactFrame frame = WP_ContactFrame.FromWire(line);
				if (frame)
					sheet.m_aFrames.Insert(frame);
			}
		}

		return sheet;
	}

	//------------------------------------------------------------------------------------------------
	protected static WP_ContactSheet ParseHeader(string line)
	{
		array<string> header = {};
		line.Split(FIELD_SEP, header, false);
		if (header.Count() < 6 || header[0] != WIRE_VERSION)
		{
			WP_Log.Warning("Contact sheet: unknown wire format, ignoring.");
			return null;
		}

		WP_ContactSheet sheet = new WP_ContactSheet();
		sheet.m_iMaxSelects = header[1].ToInt();
		sheet.m_iSelectsUsed = header[2].ToInt();
		sheet.m_bShowScores = header[3] == "1";
		sheet.m_sOwnerName = header[5];
		if (header.Count() >= 8)
		{
			sheet.m_bPlayerCaptions = header[6] == "1";
			sheet.m_iMaxCaptionLength = header[7].ToInt();
		}

		return sheet;
	}

	//------------------------------------------------------------------------------------------------
	static string BoolToWire(bool value)
	{
		if (value)
			return "1";

		return "0";
	}

	//------------------------------------------------------------------------------------------------
	//! Player names and captions can contain anything; keep the separators out.
	static string Clean(string text)
	{
		string cleaned = text;
		cleaned.Replace(FIELD_SEP, "/");
		cleaned.Replace(LINE_SEP, " ");
		return cleaned;
	}
}
