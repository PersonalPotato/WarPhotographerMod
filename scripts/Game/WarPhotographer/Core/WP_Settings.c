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
	//! The server never scores a frame tighter than the longest carried lens gives, times this allowance for
	//! rounding. A narrower reported FOV is widened to that limit.
	float m_fFovZoomSlack = 1.05;

	// --- Snapshot ---
	//! Max distance at which subjects are considered, in metres.
	float m_fMaxSubjectRange = 600;
	//! Max subjects that get raycasts per photo (raycast budget, plan risk "Raycast load spikes"). Only subjects in
	//! frame count, nearest first.
	int m_iMaxSubjectsTraced = 24;
	//! A line-of-sight ray that stops this close to the point it was aimed at still counts as clear, in metres.
	float m_fLineOfSightSlack = 0.3;
	//! How far back the event buffer is searched for the "moment", in seconds.
	float m_fMomentWindow = 0.5;
	//! How long the event buffer keeps events, in seconds.
	float m_fEventBufferLifetime = 2.0;
	//! Radius around the photographer that counts as "incoming fire nearby", in metres.
	float m_fIncomingFireRadius = 15;

	// --- Scoring weights (plan: "Score categories"), owned by Scoring. Normalised by the scorer, so they need not
	// add up to 1. Proximity is up from the plan's 15% because it is pillar 1; Subject gives way, since a big clear
	// subject is the easy part. ---
	float m_fWeightSubject = 0.20;
	float m_fWeightMoment = 0.25;
	float m_fWeightTechnical = 0.20;
	float m_fWeightComposition = 0.15;
	float m_fWeightProximity = 0.20;

	// --- Scoring rules (owned by Scoring) ---
	//! Motion blur, as a fraction of the frame height, at which Technical sharpness reaches 0.
	float m_fBlurLimit = 0.01;
	//! Moment with no event in frame: a living subject standing about, and one moving at 4 m/s or more.
	float m_fMomentQuietMin = 15;
	float m_fMomentQuietMax = 35;
	//! Moment with no event in frame for a body or wreck.
	float m_fMomentQuietAftermath = 10;
	//! Shots of the same subject less than this many seconds apart are one burst; only the best one scores.
	float m_fRepeatWindow = 5.0;
	//! Score multiplier for the shots of a burst that are not the best.
	float m_fRepeatScoreFactor = 0.0;
	//! Each earlier burst of the same body or wreck by the same photographer multiplies the score by this.
	float m_fBodyRepeatFactor = 0.3;
	//! Each earlier photo with the same story tag on the same roll multiplies the score by this ...
	float m_fTagRepeatFactor = 0.9;
	//! ... down to this floor.
	float m_fTagRepeatFloor = 0.5;
	//! Only photos with a base score at least this high count as earlier photos for tag variety.
	float m_fTagCountMinScore = 30;

	// --- Camera handling (owned by Camera) ---
	//! Seconds to change lens (plan: "Swapping takes about 3 seconds").
	float m_fLensSwapTime = 3.0;
	//! Hold the advance input this long to start a lens change instead, in seconds.
	float m_fLensSwapHoldTime = 0.5;
	//! Seconds to change the film roll (plan: "about 4 seconds and can't be interrupted").
	float m_fRollChangeTime = 4.0;
	//! Seconds one stroke of the film advance lever takes.
	float m_fFilmAdvanceTime = 0.35;
	//! Breathing sway at the eye, standing still, rested, 50mm, in degrees.
	float m_fSwayAmplitude = 0.25;
	//! Breathing rate in Hz.
	float m_fSwayFrequency = 0.25;
	//! Sway multipliers by stance.
	float m_fSwayCrouchFactor = 0.6;
	float m_fSwayProneFactor = 0.3;
	//! Extra sway when exhausted (stamina 0), as a multiplier on top of 1.
	float m_fSwayFatigueFactor = 1.5;
	//! Extra sway per m/s of movement while raised, as a multiplier on top of 1.
	float m_fSwayMoveFactor = 0.8;
	//! Suppression jitter at full suppression, in degrees.
	float m_fSuppressionShake = 0.8;
	//! Suppression added per nearby shot, hit or explosion (0-1 scale).
	float m_fSuppressionPerEvent = 0.25;
	//! Suppression lost per second.
	float m_fSuppressionDecay = 0.4;
	//! Autofocus only runs while the focus button is held (focus, let go, reframe). Off = always focusing on the
	//! centre of the frame while raised.
	bool m_bAutofocusNeedsButton = true;
	//! How fast autofocus moves the lens to a new distance (per second; higher = snappier).
	float m_fAutofocusRate = 6;
	//! A locked character subject is focused (and bracketed) this far below eye height, about the chest, in metres.
	float m_fFocusSubjectChestDrop = 0.35;
	//! Server takes the focus distance the photographer's lens was at, so focus-and-reframe works. The server can't
	//! see where the lens was focused; a cheat could claim perfect focus, which only affects the Technical score.
	//! Off = the server measures the centre of the frame at the shutter.
	bool m_bTrustClientFocus = true;

	// --- Photo look: what the exposure settings do to the picture (owned by Camera, WP_PhotoLook) ---
	//! Show exposure, depth of field, slow-shutter blur and grain in the raised viewfinder, the way the photo comes out.
	bool m_bLookEnabled = true;
	//! Brightness change per stop of exposure error. 1 = true to life.
	float m_fLookExposureScale = 1.0;
	//! Most the picture is brightened or darkened, in stops.
	float m_fLookMaxEv = 4.0;
	//! How fast the brightness follows a settings change (per second; higher = snappier).
	float m_fLookExposureRate = 14;
	//! Do the brightness shift through the engine's camera exposure (BaseWorld.AdjustCameraEV, false) or the look's
	//! ColorsEffect Brightness (true). Off: the PC test of PR 34 showed ColorsEffect works in HDR before auto exposure,
	//! so its Brightness adds light that auto exposure then evens out (2 under came out brighter and harsher).
	bool m_bLookExposureInPostProcess = false;
	//! Gamma of the picture the post-process pass sees: one stop is 2^(1/gamma) there. 1 if it turns out to be linear.
	float m_fLookDisplayGamma = 2.2;
	//! The ColorsEffect Brightness parameter adds (0 = unchanged) instead of multiplying (1 = unchanged). The PC test
	//! of PR 34 showed it adds: Brightness 1 turned the picture white.
	bool m_bLookBrightnessIsOffset = true;
	//! Colour lost per stop over (washed out) or under (murky), 0-1.
	float m_fLookSaturationPerStop = 0.1;
	//! Contrast lost per stop under and gained per stop over. Off: in the PC test a lower contrast lifted the blacks
	//! and made under-exposure look milky grey instead of dark, and the engine's exposure already clips highlights.
	float m_fLookContrastPerStopUnder = 0;
	float m_fLookContrastPerStopOver = 0;
	//! Depth of field from the lens, aperture and autofocus distance.
	bool m_bLookDepthOfField = true;
	//! Multiplier on the focal length handed to the depth-of-field shader (calibration: more = shallower).
	float m_fLookDofScale = 1.0;
	//! Slow-shutter blur: rotation-blur power per 1/60 s of shutter time, and its cap.
	float m_fLookBlurPerSixtieth = 0.35;
	float m_fLookBlurMax = 1.2;
	//! Film grain at ISO 100 and ISO 1600 (in between by stops), and extra grain per stop under-exposed.
	float m_fLookGrainIso100 = 0.02;
	float m_fLookGrainIso1600 = 0.22;
	float m_fLookGrainPerStopUnder = 0.25;
	//! Grain size at ISO 100 and ISO 1600.
	float m_fLookGrainSizeIso100 = 1.0;
	float m_fLookGrainSizeIso1600 = 2.4;
	//! Post-process slots (0-19, lower renders first). Vanilla uses 2, 4-10, 16 and 19; change these if a world's
	//! own effects sit here.
	int m_iLookPriorityDof = 11;
	int m_iLookPriorityBlur = 12;
	int m_iLookPriorityColors = 13;
	int m_iLookPriorityGrain = 14;

	// --- Viewfinder and front page (owned by UI) ---
	//! Hide other players' photo images and typed captions from a player who blocked them or whose account isn't
	//! allowed user-generated content, like vanilla map markers (WP_UgcFilter). Off only for testing.
	bool m_bHideBlockedUgc = true;
	//! Faint rule-of-thirds grid in the viewfinder.
	bool m_bViewfinderGrid = false;
	//! How long the finder goes black when the shutter fires (mirror up), in milliseconds.
	int m_iViewfinderBlackoutMs = 110;
	//! When the shot takes a real image, the overlay is hidden for the screenshot first (about 90 ms on the PC), so the
	//! blackout plays after it, for this long. Shorter than m_iViewfinderBlackoutMs because the hidden frames already
	//! break up the view.
	int m_iViewfinderBlackoutAfterCaptureMs = 80;
	//! Skip that blackout if the screenshot held the screen longer than this (a slow grab): a late flash reads as a hitch.
	int m_iViewfinderBlackoutLateMs = 400;
	//! Frame counter blinks at or below this many frames left.
	int m_iViewfinderLowFrames = 3;
	//! Corner brackets: size as a fraction of the frame width and height.
	float m_fViewfinderBracketWidth = 0.34;
	float m_fViewfinderBracketHeight = 0.42;
	//! The autofocus square follows the subject the camera holds focus on (back to the centre when the lock ends).
	bool m_bViewfinderTrackSubject = true;
	//! How fast the autofocus square eases to its target; higher = snappier.
	float m_fViewfinderTrackRate = 14;
	//! Dark edge around viewfinder lines and shadow under its text, in 1080p pixels (0 = none). Keeps it readable
	//! when the picture is blown out.
	float m_fViewfinderOutline = 1.5;
	//! Solid black strips above and below the image for the top bar and the exposure scale, in 1080p pixels. The
	//! image keeps its 3:2 shape and shrinks to fit (about 87% of the rendered height at 1080p, like the coverage
	//! of a real finder).
	float m_fViewfinderTopStrip = 66;
	float m_fViewfinderBottomStrip = 80;
	//! Exposure scale: stops either side of correct (whole stops; the scale is labelled -3 .. +3 at 3).
	float m_fMeterRangeEv = 3.0;
	//! Readings within this many stops turn the scale marker green.
	float m_fMeterCorrectBandEv = 0.5;
	//! Marker spring: higher = snappier. Damping below about 2 * sqrt(stiffness) overshoots a little.
	float m_fMeterNeedleStiffness = 90;
	float m_fMeterNeedleDamping = 14;
	//! Supporting photos on the front page, besides the lead.
	int m_iFrontPageSupporting = 4;
	//! Newspaper name on the front page.
	string m_sFrontPageMasthead = "THE FRONT LINE DISPATCH";
	//! Show the front page at round end even when nothing was filed (it then says so).
	bool m_bFrontPageShowEmpty = true;
	//! How long a client waits before showing the page it was sent, so it lands on top of the stock end screen,
	//! in milliseconds.
	int m_iFrontPageDelayMs = 1500;
	//! When the lead photo has no captured image, render the spot it was taken from live, through the photo look
	//! (WP_PhotoReshoot). Off: the captioned placeholder frame until the screenshot arrives. Off by default: Simon
	//! (10 Dec 2026) prefers the caption, because a live render of the place isn't the photo.
	bool m_bFrontPageReshoot = false;
	//! Render camera index for the re-shoot (0-31). Not 0 (the main view) and not 8 (the default for scope
	//! picture-in-picture).
	int m_iFrontPageReshootCamera = 14;
	//! Re-shoot render resolution as a fraction of the widget size, and its frame-rate cap (it is a still).
	float m_fFrontPageReshootResolution = 1.0;
	int m_iFrontPageReshootMaxFps = 15;

	// --- Filing (added by Filing) ---
	//! Drop rolls with photos on them as pickups when the carrier dies.
	bool m_bDropRollsOnDeath = true;
	//! Spawn a roll when a photographer shoots with no roll loaded and no spare. Prototype convenience until
	//! Loadout hands out rolls; turn off so running out of film means a trip to the press point.
	bool m_bSpawnRollWhenOutOfFilm = true;
	//! The press point tops a player's spare (fresh) rolls up to this many.
	int m_iPressPointFreshRolls = 3;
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

	// --- Contact sheet and selects (added by Filing) ---
	//! Photos each player may pick as selects for the front page per round. They can swap picks at any press point.
	int m_iMaxSelects = 5;
	//! Only selects can make the front page. If nobody picked anything all round, every filed photo is eligible,
	//! so a round where nobody opened the contact sheet still gets a page.
	bool m_bFrontPageSelectsOnly = true;
	//! Open the contact sheet for the filer as soon as their film is filed.
	bool m_bOpenContactSheetOnFiling = true;
	//! Show scores and the breakdown on the contact sheet. Off makes picking a judgement call (playtest lever).
	bool m_bContactSheetShowScores = true;
	//! Picks only count while the player stands within this many metres of a press point. 0 or less: anywhere.
	float m_fContactSheetRange = 8;
	//! Let players pick repeat frames (the spare shots of a burst, which score nothing).
	bool m_bAllowRepeatSelects = false;
	//! Frames per RPC when the server sends a contact sheet, to keep each message small.
	int m_iContactSheetFramesPerPart = 8;
	//! Players may write their own captions on the contact sheet. They show on everyone's front page, so a server
	//! that doesn't want free text can turn this off; photos then use the automatic caption.
	bool m_bPlayerCaptions = true;
	//! Longest caption a player may write, in characters.
	int m_iMaxCaptionLength = 100;

	// --- Photo capture (added by Capture) ---
	//! Width and height of a stored photo in pixels, 3:2 like 35mm film. Both multiples of 4 (BC1 blocks).
	int m_iPhotoWidth = 960;
	int m_iPhotoHeight = 640;
	//! Milliseconds of script work per frame for decoding, scaling and encoding a photo, so capture never hitches.
	int m_iCaptureSliceMs = 3;
	//! Source pixels averaged per output pixel along each axis when shrinking a screenshot (2 = 2x2). Keeps the cost
	//! the same at any screen resolution; raise for smoother photos from 4K screens at the cost of time.
	int m_iCaptureSamples = 2;
	//! Folder for capture files on this machine.
	string m_sCaptureFolder = "$profile:WarPhotographer/capture";
	//! Take a real image at every shutter press on this machine. Off: every photo keeps its captioned frame.
	bool m_bCaptureEnabled = true;
	//! Shots waiting to be shrunk and encoded; a shot beyond this gets no image (a long burst on a slow PC).
	int m_iCaptureQueueMax = 4;
	//! Give up on a screenshot file after this long and stop capturing on this machine.
	int m_iCaptureFileWaitMs = 5000;
	//! Keep the full-screen BMP of each shot next to its image (debugging only: about 11 MB a shot at 1440p).
	bool m_bCaptureKeepRaw = false;
	//! Hide every visible top-level UI widget for the 2 to 4 frames of a grab (hints, Game Master editor, other mods'
	//! UI), not only the viewfinder and the HUD manager's layer.
	bool m_bCaptureHideAllUi = true;
	//! Wait between hiding the UI and taking the screenshot: all three must pass (world frames, ticks of the capture
	//! service, milliseconds), capped at m_iCaptureHideMaxMs. A shorter wait left the viewfinder lines, name tags and
	//! GM panels in the picture on the PC. Launch parameters -wpCaptureHideMs=, -wpCaptureHideTicks= and
	//! -wpCaptureHideFrames= override these for tuning.
	int m_iCaptureHideFrames = 2;
	int m_iCaptureHideTicks = 2;
	int m_iCaptureHideMs = 60;
	int m_iCaptureHideMaxMs = 400;

	// Uploads and the server's images (Capture: WP_ImageUploader, WP_ImageStore)
	//! Admin switch for real photo images. Off: nothing is uploaded; photos use the re-shoot or the captioned frame.
	bool m_bPhotoImages = true;
	//! Long side of the copy a photographer uploads when a photo is picked (720 = 720x480, or 480x720 in portrait).
	int m_iWireImageLongSide = 720;
	//! Largest image side the server (or an uploader) accepts.
	int m_iMaxImageSide = 1024;
	//! Largest upload the server takes for one photo. 720x480 BC1 is about 170 KB.
	int m_iMaxImageBytes = 262144;
	//! Ints per upload part (2048 = 8 KB).
	int m_iImagePartInts = 2048;
	//! Per uploader. The server drops an upload that sends faster than twice this.
	int m_iImageUploadBytesPerSec = 65536;
	//! How long a photographer's machine waits for a shot that is still being processed when it is asked for it.
	int m_iImageUploadWaitMs = 20000;
	//! The server gives up on an upload with no part for this long.
	int m_iImageUploadTimeoutMs = 30000;
	//! Server memory for images; dropped selects go first, then the oldest.
	int m_iImageCacheMaxBytes = 33554432;
	//! Server host setting: also write images to m_sImageFolder, so the gallery keeps them after the round.
	bool m_bKeepImages = false;
	//! With m_bKeepImages, delete kept images older than this many days when the server starts (0 = keep forever).
	int m_iImageRetentionDays = 14;
	string m_sImageFolder = "$profile:WarPhotographer/images";
	//! Round-end push of the front page photos to every player, across all players (2 MB/s: the lead reaches 64
	//! players in about 5 s, the whole page in about 27 s).
	int m_iImagePushBytesPerSec = 2097152;
	//! Most one player gets per second, so one fast link doesn't take the whole budget.
	int m_iImagePushPlayerBytesPerSec = 262144;
	//! When a teammate files your roll, your machine sends small contact thumbnails of its frames for their contact
	//! sheet (about 19 KB each at 240x160, about 700 KB for a full roll, at the upload rate).
	bool m_bRollThumbnails = true;
	int m_iRollThumbLongSide = 240;
	//! Thumbnails queue behind each other on the photographer's machine (about a second each), so they wait longer.
	int m_iRollThumbTimeoutMs = 180000;

	// --- Camera sounds (owned by Camera) ---
	//! Play the shutter and film-wind sounds (Sounds/WarPhotographer/Camera). Only the photographer hears them so far.
	bool m_bCameraSounds = true;

	//------------------------------------------------------------------------------------------------
	static WP_Settings Get()
	{
		if (!s_Instance)
			s_Instance = new WP_Settings();

		return s_Instance;
	}
}
