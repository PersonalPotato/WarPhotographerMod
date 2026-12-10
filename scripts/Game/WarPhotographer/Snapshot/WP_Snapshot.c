// War Photographer: the game-state record taken when the shutter fires (plan: "The snapshot").
// Owned by: Snapshot. Scoring reads it; nothing else should depend on its internals.
// A snapshot is transient: it lives only while the photo is being scored, so entity references are safe here.

class WP_SnapshotSubject
{
	IEntity m_Entity;
	bool m_bIsCharacter;
	bool m_bIsVehicle;
	bool m_bDead;				//!< dead character or destroyed vehicle
	int m_iPlayerId;			//!< 0 if AI
	string m_sFactionKey;

	float m_fDistance;			//!< metres from the camera
	float m_fScreenX;			//!< -1 (left edge) to 1 (right edge), of the subject's centre
	float m_fScreenY;			//!< -1 (bottom) to 1 (top)
	float m_fFrameHeight;		//!< subject height as a fraction of frame height
	int m_iPointsTested;		//!< bones / points tested
	int m_iPointsInFrame;		//!< of those, how many project inside the frame
	int m_iPointsVisible;		//!< of those in frame, how many have a clear line of sight
	bool m_bFacingCamera;
	float m_fSpeed;				//!< m/s

	//------------------------------------------------------------------------------------------------
	bool IsVisible()
	{
		return m_iPointsVisible > 0;
	}

	//------------------------------------------------------------------------------------------------
	float GetVisibleRatio()
	{
		if (m_iPointsTested <= 0)
			return 0;

		float visible = m_iPointsVisible;
		return visible / m_iPointsTested;
	}

	//------------------------------------------------------------------------------------------------
	//! Part of the subject is outside the frame.
	bool IsCutByEdge()
	{
		return m_iPointsInFrame > 0 && m_iPointsInFrame < m_iPointsTested;
	}
}

class WP_Snapshot
{
	ref WP_ShutterRequest m_Request;
	IEntity m_Photographer;
	string m_sPhotographerFactionKey;
	float m_fWorldTime;									//!< ms
	ref array<ref WP_SnapshotSubject> m_aSubjects = {};	//!< subjects with at least one point in frame
	ref array<WP_Event> m_aEventsInFrame = {};			//!< recent events whose position is in frame
	int m_iIncomingFireNearby;
	float m_fTimeOfDay = -1;							//!< 0-24, -1 if unknown
	bool m_bInSafeZone;									//!< TODO: set by Filing/game mode once safe zones exist

	//------------------------------------------------------------------------------------------------
	//! The visible subject that dominates the frame, or null.
	WP_SnapshotSubject GetMainSubject()
	{
		WP_SnapshotSubject best;
		float bestWeight;
		foreach (WP_SnapshotSubject subject : m_aSubjects)
		{
			if (!subject.IsVisible())
				continue;

			float weight = subject.m_fFrameHeight * subject.GetVisibleRatio();
			if (subject.m_bFacingCamera)
				weight *= 1.25;

			if (weight > bestWeight)
			{
				bestWeight = weight;
				best = subject;
			}
		}

		return best;
	}
}
