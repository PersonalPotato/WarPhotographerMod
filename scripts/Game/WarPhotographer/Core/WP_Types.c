// War Photographer: shared enums and constants.
// Owned by: Core. Other modules read these; change them only with care, since every module depends on them.

//! One story tag per photo (plan: "Story tags and variety").
enum WP_EStoryTag
{
	NONE,
	ACTION,		//!< firefights, explosions, movement under fire
	AFTERMATH,	//!< bodies, wrecks, damage after the event
	HUMAN,		//!< medics, civilians, soldiers at rest
	MACHINE		//!< vehicles, aircraft, artillery
}

//! Lenses a photographer can carry (plan: "Lenses").
enum WP_ELens
{
	WIDE_28,
	STANDARD_50,
	TELE_200
}

//! Exposure modes (plan: "Controls").
enum WP_EExposureMode
{
	AUTO,
	SHUTTER_PRIORITY,
	MANUAL,
	APERTURE_PRIORITY	//!< player sets the aperture, the camera picks the shutter speed
}

//! Kinds of events the server-side event buffer records.
enum WP_EEventType
{
	SHOT,
	HIT,
	DEATH,
	EXPLOSION,
	VEHICLE_DESTROYED,
	CAPTURE,
	MEDICAL
}

//! Why the server refused a shutter press. Sent back to the client for feedback.
enum WP_EShutterResult
{
	OK,
	NO_CAMERA,
	NOT_HOLDING_CAMERA,
	TOO_FAR_FROM_CAMERA,
	BAD_FOV,
	NO_FRAMES_LEFT,
	RATE_LIMITED,
	BAD_REQUEST		//!< a number in the request is missing, not a number or far outside what a camera can report
}

class WP_Const
{
	static const string LOG_PREFIX = "[WarPhotographer] ";

	//! 35mm film frame height in mm, used to turn focal length into a vertical field of view.
	static const float FILM_FRAME_HEIGHT_MM = 24.0;

	//! Frames on a standard roll.
	static const int FRAMES_PER_ROLL = 36;
}
