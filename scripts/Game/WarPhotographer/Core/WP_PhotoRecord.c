// War Photographer: one scored photo (plan: PhotoRecord). Written by the server when the shutter fires.
// Owned by: Core. Scoring fills the scores, Filing stores and moves it, UI shows it.
// Keep fields plain (numbers, strings, vectors) so the record can be serialised to JSON for the gallery.

class WP_PhotoRecord
{
	int m_iPhotoId;
	int m_iPhotographerId;
	string m_sPhotographerName;
	float m_fWorldTime;				//!< world time in ms when the shutter fired
	float m_fTimeOfDay;				//!< 0-24, or -1 if unknown
	vector m_vCameraPosition;
	vector m_vCameraAngles;
	WP_ELens m_eLens;

	// Scores, each 0-100
	float m_fSubject;
	float m_fMoment;
	float m_fTechnical;
	float m_fComposition;
	float m_fProximity;
	float m_fTotal;					//!< weighted total, 0-100

	WP_EStoryTag m_eStoryTag;
	string m_sMainSubject;			//!< short description, e.g. "US rifleman, 42 m"
	int m_iMainSubjectPlayerId;		//!< player id of the main subject, or 0 if AI (for "mentioned in dispatches")
	vector m_vMainSubjectPosition;	//!< for captions (map location) and anti-exploit repeat checks

	bool m_bFiled;

	// Filing (added by Filing)
	int m_iFiledById;				//!< player who handed the roll in; may differ from the photographer
	string m_sFiledByName;
	float m_fFiledWorldTime;		//!< world time in ms when the photo was filed

	// Scoring rules (added by Scoring)
	float m_fBaseTotal;				//!< weighted total before anti-exploit and variety rules; m_fTotal is after
	bool m_bRepeat;					//!< not the best shot of a burst of the same subject, so it scores (almost) nothing
	string m_sScoreNotes;			//!< why m_fTotal is below m_fBaseTotal, for the breakdown; empty if it isn't

	// Front page (added by GameMode)
	int m_iFrontPageVotes;			//!< players who picked this photo as their favourite on the end-of-round front page

	// Selects (added by Filing: the contact sheet at the press point)
	int m_iSelectedById;			//!< player who picked this photo as one of their selects for the front page, 0 if nobody

	// Captions (added by Filing and Scoring)
	string m_sAutoCaption;			//!< written by WP_CaptionWriter from what was in frame when the shutter fired
	string m_sCaption;				//!< written by the player on the contact sheet; empty means use m_sAutoCaption

	// Orientation (added by Camera)
	bool m_bPortrait;				//!< taken with the camera on its side: a 2:3 frame instead of 3:2

	// Real image (added by Capture)
	int m_iClientShotId;			//!< the photographer's capture id: their image file for this photo, 0 if none

	// Exposure at the shutter (added by UI, so the front page can re-shoot a photo that has no image)
	float m_fAperture;				//!< f-number; 0 on records from before this field existed
	float m_fShutterSpeed;			//!< seconds
	int m_iIso;
	float m_fFocusDistance;			//!< metres

	// Caption author (added by UI for the blocked-player filter, WP_UgcFilter; Filing sets it)
	int m_iCaptionById;				//!< player who wrote m_sCaption, 0 if none or unknown (older records)

	//------------------------------------------------------------------------------------------------
	string GetStoryTagName()
	{
		return typename.EnumToString(WP_EStoryTag, m_eStoryTag);
	}

	//------------------------------------------------------------------------------------------------
	//! The caption to print: the player's own if they wrote one, otherwise the automatic one.
	string GetCaptionText()
	{
		if (!m_sCaption.IsEmpty())
			return m_sCaption;

		if (!m_sAutoCaption.IsEmpty())
			return m_sAutoCaption;

		return m_sMainSubject;
	}

	//------------------------------------------------------------------------------------------------
	string FormatBreakdown()
	{
		string text = string.Format("Total %1 | Subject %2 | Moment %3 | Technical %4 | Composition %5 | Proximity %6 | %7",
			Math.Round(m_fTotal), Math.Round(m_fSubject), Math.Round(m_fMoment), Math.Round(m_fTechnical),
			Math.Round(m_fComposition), Math.Round(m_fProximity), GetStoryTagName());

		if (!m_sScoreNotes.IsEmpty())
			text += string.Format(" | before rules %1: %2", Math.Round(m_fBaseTotal), m_sScoreNotes);

		return text;
	}
}
