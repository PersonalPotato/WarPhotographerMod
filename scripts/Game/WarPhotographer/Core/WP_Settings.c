// War Photographer: tunable settings in one place.
// Owned by: Core. Values here are prototype defaults. Server-admin overrides (plan: support effect, press slots per
// player count) will load into this object later, most likely from a JSON file in the server profile folder.

class WP_Settings
{
	protected static ref WP_Settings s_Instance;

	// --- Debug ---
	bool m_bDebugLogging = true;
	//! Show the score breakdown to the photographer right after the shot. Prototype only: on film you would not
	//! see the result until filing, so turn this off once filing exists.
	bool m_bShowScoreOnShutter = true;

	// --- Shutter validation (server) ---
	//! Max distance between the reported camera position and the photographer's eyes, in metres.
	float m_fMaxCameraOffset = 2.5;
	//! Min time between two accepted shutter presses from one player, in seconds.
	float m_fMinShutterInterval = 0.25;
	//! Reported FOV may differ from the lens FOV by this factor either way before it is rejected.
	float m_fFovTolerance = 3.0;

	// --- Snapshot ---
	//! Max distance at which subjects are considered, in metres.
	float m_fMaxSubjectRange = 600;
	//! Max subjects that get raycasts per photo (raycast budget, plan risk "Raycast load spikes").
	int m_iMaxSubjectsTraced = 24;
	//! How far back the event buffer is searched for the "moment", in seconds.
	float m_fMomentWindow = 0.5;
	//! How long the event buffer keeps events, in seconds.
	float m_fEventBufferLifetime = 2.0;
	//! Radius around the photographer that counts as "incoming fire nearby", in metres.
	float m_fIncomingFireRadius = 15;

	// --- Scoring weights (plan: "Score categories"). Must add up to 1. ---
	float m_fWeightSubject = 0.25;
	float m_fWeightMoment = 0.25;
	float m_fWeightTechnical = 0.20;
	float m_fWeightComposition = 0.15;
	float m_fWeightProximity = 0.15;

	// --- Filing (added by Filing) ---
	//! Drop rolls with photos on them as pickups when the carrier dies.
	bool m_bDropRollsOnDeath = true;
	//! Write the gallery to JSON after each filing.
	bool m_bSaveGallery = true;
	//! Folder for gallery JSON files. $profile is the game or server profile folder.
	string m_sGalleryFolder = "$profile:WarPhotographer";

	// --- Loadout (added by Loadout) ---
	//! Fresh film rolls a press photographer spawns with (on top of the camera).
	int m_iPressStartRolls = 3;
	//! One press slot per faction for every this many players on that faction. 0 or less means no limit.
	int m_iPlayersPerPressSlot = 10;
	//! Hard cap on press slots per faction. 0 or less means no cap.
	int m_iMaxPressSlotsPerFaction = 3;
	//! Factions whose arsenals get the press vest, camera and film rolls.
	ref array<string> m_aPressArsenalFactions = {"US", "USSR", "FIA"};

	//------------------------------------------------------------------------------------------------
	static WP_Settings Get()
	{
		if (!s_Instance)
			s_Instance = new WP_Settings();

		return s_Instance;
	}
}
