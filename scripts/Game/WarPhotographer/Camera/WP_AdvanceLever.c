// War Photographer: swings the film advance lever on the camera model.
// Owned by: Camera.
//
// The model has a bone, i_advance_lever_WPCamera, whose head is the lever's pivot on the shutter dial axis.
// One stroke swings the lever out about the vertical axis and lets it spring back, like a real 35mm SLR.

class WP_AdvanceLever
{
	static const string BONE_NAME = "i_advance_lever_WPCamera";

	//! How far the lever swings out, in degrees. Real SLRs throw about 120 to 140 degrees.
	static const float SWING_DEG = 130;
	//! Part of the stroke spent swinging out; the rest is the spring return.
	static const float OUT_FRACTION = 0.6;

	//! Which component of the SetBone angles turns the bone about the model's vertical axis, and its sign.
	//! Found in game by WP_SelfTest (lever axis check).
	static int s_iAxis = 2;
	static float s_fSign = 1;

	protected IEntity m_Owner;
	protected int m_iBone = -1;
	protected float m_fStartMs;
	protected float m_fDurationMs;
	protected bool m_bPlaying;

	//------------------------------------------------------------------------------------------------
	void WP_AdvanceLever(IEntity owner)
	{
		m_Owner = owner;
		if (owner && owner.GetAnimation())
			m_iBone = owner.GetAnimation().GetBoneIndex(BONE_NAME);
	}

	//------------------------------------------------------------------------------------------------
	void ~WP_AdvanceLever()
	{
		GetGame().GetCallqueue().Remove(Tick);
	}

	//------------------------------------------------------------------------------------------------
	bool IsValid()
	{
		return m_Owner && m_iBone >= 0;
	}

	//------------------------------------------------------------------------------------------------
	//! One full stroke, out and back, over durationS seconds.
	void Play(float durationS)
	{
		if (!IsValid())
			return;

		m_fStartMs = GetGame().GetWorld().GetWorldTime();
		m_fDurationMs = Math.Max(durationS * 1000, 50);
		if (!m_bPlaying)
			GetGame().GetCallqueue().CallLater(Tick, 0, true);

		m_bPlaying = true;
	}

	//------------------------------------------------------------------------------------------------
	//! Lever angle out from rest, in degrees.
	void SetAngle(float degrees)
	{
		if (!IsValid())
			return;

		vector angles = vector.Zero;
		// SetBone takes radians (measured in game: 90 gave a 116.6 degree turn, i.e. 90 rad wrapped)
		angles[s_iAxis] = degrees * Math.DEG2RAD * s_fSign;
		m_Owner.GetAnimation().SetBone(m_Owner, m_iBone, angles, vector.Zero, 1);
	}

	//------------------------------------------------------------------------------------------------
	//! Model-space transform of the lever bone, for tests.
	bool GetBoneMatrix(out vector mat[4])
	{
		if (!IsValid())
			return false;

		return m_Owner.GetAnimation().GetBoneMatrix(m_iBone, mat);
	}

	//------------------------------------------------------------------------------------------------
	protected void Tick()
	{
		if (!m_Owner)
		{
			GetGame().GetCallqueue().Remove(Tick);
			m_bPlaying = false;
			return;
		}

		float t = (GetGame().GetWorld().GetWorldTime() - m_fStartMs) / m_fDurationMs;
		if (t >= 1)
		{
			SetAngle(0);
			GetGame().GetCallqueue().Remove(Tick);
			m_bPlaying = false;
			return;
		}

		float angle;
		if (t < OUT_FRACTION)
		{
			// Thumb pushes: quick start, slows at the end of the throw
			float k = t / OUT_FRACTION;
			angle = SWING_DEG * Math.Sin(k * Math.PI * 0.5);
		}
		else
		{
			// Spring return: accelerates back to rest
			float r = (t - OUT_FRACTION) / (1 - OUT_FRACTION);
			angle = SWING_DEG * (1 - r * r);
		}

		SetAngle(angle);
	}
}
