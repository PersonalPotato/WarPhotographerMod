// War Photographer: what the client sends when the shutter fires (plan: "Shutter press, end to end", step 1).
// Owned by: Core. The Camera module fills it on the client, Network carries it, Snapshot and Scoring read it on the server.

class WP_ShutterRequest
{
	int m_iPlayerId;
	RplId m_CameraId;			//!< replication id of the camera item
	vector m_vPosition;			//!< camera world position
	vector m_vAngles;			//!< camera yaw, pitch, roll in degrees (Math3D.MatrixToAngles order)
	float m_fVerticalFov;		//!< degrees, as rendered on the client
	float m_fAspect;			//!< screen width / height
	WP_ELens m_eLens;
	WP_EExposureMode m_eExposureMode;
	float m_fFocusDistance;		//!< metres
	float m_fAperture;			//!< f-number, e.g. 2.8
	float m_fShutterSpeed;		//!< seconds, e.g. 1/250 = 0.004
	int m_iIso;					//!< film speed: 100, 400 or 1600
	float m_fCameraShake;		//!< how fast the view was wobbling at the shutter (sway + suppression), degrees per second
	bool m_bPortrait;			//!< camera turned on its side: a 2:3 frame, m_fAspect = 2/3 (added by Camera)
	int m_iClientShotId;		//!< the photographer's own capture id for this shot's image, 0 if none (added by Capture)

	//------------------------------------------------------------------------------------------------
	//! Rebuild the camera transform from position and angles.
	void GetTransform(out vector mat[4])
	{
		vector rot[3];
		Math3D.AnglesToMatrix(m_vAngles, rot);
		mat[0] = rot[0];
		mat[1] = rot[1];
		mat[2] = rot[2];
		mat[3] = m_vPosition;
	}

	//------------------------------------------------------------------------------------------------
	//! Horizontal field of view in degrees, from the vertical FOV and aspect.
	float GetHorizontalFov()
	{
		float halfV = m_fVerticalFov * 0.5 * Math.DEG2RAD;
		return 2 * Math.Atan2(Math.Tan(halfV) * m_fAspect, 1) * Math.RAD2DEG;
	}
}
