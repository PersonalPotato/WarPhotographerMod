// War Photographer: match-needle light meter for the viewfinder (plan: "Raise: viewfinder with framing overlay and
// meter needle").
// Owned by: UI. Pure client-side display logic: the reading comes from WP_Exposure (Camera module), this class only
// turns it into a needle position with a little spring and overshoot so it reads like a 1980s galvanometer needle.

class WP_LightMeter
{
	//! Needle position in EV: positive = over-exposed (needle up towards +), negative = under-exposed.
	protected float m_fPosition;
	protected float m_fVelocity;

	//------------------------------------------------------------------------------------------------
	//! Snap the needle to a reading without animating, e.g. when the camera is first raised.
	void Reset(float exposureError)
	{
		m_fPosition = ClampToScale(exposureError);
		m_fVelocity = 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Advance the needle towards the current reading. dt in seconds.
	void Update(float exposureError, float dt)
	{
		WP_Settings settings = WP_Settings.Get();
		float target = ClampToScale(exposureError);

		// Long frame hitches would make the spring explode; step it in small pieces.
		dt = Math.Clamp(dt, 0, 0.1);
		while (dt > 0)
		{
			float step = Math.Min(dt, 0.016);
			float accel = (target - m_fPosition) * settings.m_fMeterNeedleStiffness - m_fVelocity * settings.m_fMeterNeedleDamping;
			m_fVelocity += accel * step;
			m_fPosition += m_fVelocity * step;
			dt -= step;
		}

		// The needle hits the end stops of the movement
		float stop = settings.m_fMeterRangeEv * 1.15;
		if (m_fPosition > stop)
		{
			m_fPosition = stop;
			m_fVelocity = 0;
		}
		else if (m_fPosition < -stop)
		{
			m_fPosition = -stop;
			m_fVelocity = 0;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Needle deflection from -1 (bottom, under) to 1 (top, over); can go slightly past +-1 at the end stops.
	float GetDeflection()
	{
		return m_fPosition / WP_Settings.Get().m_fMeterRangeEv;
	}

	//------------------------------------------------------------------------------------------------
	//! True when the reading sits inside the "correct exposure" notch.
	bool IsCorrect()
	{
		return Math.AbsFloat(m_fPosition) <= WP_Settings.Get().m_fMeterCorrectBandEv;
	}

	//------------------------------------------------------------------------------------------------
	protected float ClampToScale(float ev)
	{
		float stop = WP_Settings.Get().m_fMeterRangeEv * 1.15;
		return Math.Clamp(ev, -stop, stop);
	}
}
