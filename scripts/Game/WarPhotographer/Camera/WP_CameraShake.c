// War Photographer: hand-held sway and suppression shake while the camera is at the eye (plan: "Handling").
// Owned by: Camera.
//
// Runs as one long-lived instance in the base game's camera shake system (SCR_CameraShakeManagerComponent), so the
// offset lands on the rendered camera and therefore on the transform the shutter reads. WP_CameraComponent feeds it
// the handling inputs every frame while raised and stops it when the camera comes down.
//
// Angles are in degrees. Narrow lenses magnify the same angular wobble on screen, so the 200mm already looks ~4x
// shakier than the 50mm before WP_LensData.GetSwayFactor adds its weight penalty.

class WP_CameraShake : SCR_BaseCameraShakeProgress
{
	protected bool m_bActive;
	protected float m_fTime;

	//! Inputs, set by the camera each frame
	protected float m_fSwayAmplitude;		//!< degrees
	protected float m_fShakeAmplitude;		//!< degrees, suppression jitter

	//! Output
	protected vector m_vOffset;				//!< yaw, pitch, roll in degrees
	protected vector m_vPrevOffset;
	protected float m_fAngularSpeed;		//!< smoothed, degrees per second

	// Random phases so two photographers don't sway in lockstep
	protected float m_fPhaseA;
	protected float m_fPhaseB;
	protected float m_fPhaseC;

	//------------------------------------------------------------------------------------------------
	void WP_CameraShake()
	{
		m_fPhaseA = Math.RandomFloat(0, Math.PI2);
		m_fPhaseB = Math.RandomFloat(0, Math.PI2);
		m_fPhaseC = Math.RandomFloat(0, Math.PI2);
	}

	//------------------------------------------------------------------------------------------------
	void SetActive(bool active)
	{
		m_bActive = active;
		if (!active)
		{
			m_vOffset = vector.Zero;
			m_vPrevOffset = vector.Zero;
			m_fAngularSpeed = 0;
		}
	}

	//------------------------------------------------------------------------------------------------
	void SetAmplitudes(float sway, float shake)
	{
		m_fSwayAmplitude = sway;
		m_fShakeAmplitude = shake;
	}

	//------------------------------------------------------------------------------------------------
	//! How fast the view is wobbling right now, degrees per second. Sent with the shutter so Scoring can blur slow
	//! shutter shots taken with a shaking camera.
	float GetAngularSpeed()
	{
		return m_fAngularSpeed;
	}

	//------------------------------------------------------------------------------------------------
	override bool IsRunning()
	{
		return m_bActive;
	}

	//------------------------------------------------------------------------------------------------
	override void Start()
	{
		m_fTime = 0;
	}

	//------------------------------------------------------------------------------------------------
	override void Update(IEntity owner, float timeSlice)
	{
		if (!m_bActive || timeSlice <= 0)
			return;

		m_fTime += timeSlice;
		WP_Settings settings = WP_Settings.Get();

		// Breathing: slow figure-of-eight, pitch leads yaw
		float breath = Math.PI2 * settings.m_fSwayFrequency * m_fTime;
		float yaw = m_fSwayAmplitude * 0.6 * Math.Sin(breath * 0.5 + m_fPhaseA);
		float pitch = m_fSwayAmplitude * Math.Sin(breath + m_fPhaseB);

		// Hand tremor: small, a few Hz
		float tremor = m_fSwayAmplitude * 0.15;
		yaw += tremor * Math.Sin(Math.PI2 * 3.1 * m_fTime + m_fPhaseC);
		pitch += tremor * Math.Sin(Math.PI2 * 4.3 * m_fTime + m_fPhaseA);

		// Suppression: fast, uneven jitter (sum of incommensurate sines reads as noise)
		float roll;
		if (m_fShakeAmplitude > 0)
		{
			float t = m_fTime;
			yaw += m_fShakeAmplitude * (0.6 * Math.Sin(Math.PI2 * 7.3 * t + m_fPhaseB) + 0.4 * Math.Sin(Math.PI2 * 11.9 * t + m_fPhaseC));
			pitch += m_fShakeAmplitude * (0.6 * Math.Sin(Math.PI2 * 9.1 * t + m_fPhaseA) + 0.4 * Math.Sin(Math.PI2 * 13.7 * t + m_fPhaseB));
			roll = m_fShakeAmplitude * 0.5 * Math.Sin(Math.PI2 * 5.3 * t + m_fPhaseC);
		}

		m_vPrevOffset = m_vOffset;
		m_vOffset = Vector(yaw, pitch, roll);

		float speed = vector.Distance(m_vOffset, m_vPrevOffset) / timeSlice;
		float blend = Math.Clamp(timeSlice * 10, 0, 1);
		m_fAngularSpeed = Math.Lerp(m_fAngularSpeed, speed, blend);
	}

	//------------------------------------------------------------------------------------------------
	override void Apply(inout vector transformMatrix[4], inout float fieldOfView)
	{
		if (!m_bActive)
			return;

		vector rot[3];
		rot[0] = transformMatrix[0];
		rot[1] = transformMatrix[1];
		rot[2] = transformMatrix[2];

		vector angles = Math3D.MatrixToAngles(rot);
		angles = angles + m_vOffset;
		Math3D.AnglesToMatrix(angles, rot);

		transformMatrix[0] = rot[0];
		transformMatrix[1] = rot[1];
		transformMatrix[2] = rot[2];
	}

	//------------------------------------------------------------------------------------------------
	override void Clear()
	{
		SetActive(false);
	}
}
