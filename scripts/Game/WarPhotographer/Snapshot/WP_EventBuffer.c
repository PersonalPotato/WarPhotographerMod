// War Photographer: rolling server-side buffer of recent combat events (plan: WP_EventBuffer).
// Owned by: Snapshot.
//
// Hooked so far: deaths (SCR_BaseGameMode.GetOnControllableDestroyed).
// Still to hook: shots, hits, explosions, vehicle kills, captures, medical actions. Other modules can also push
// events directly with WP_EventBuffer.Get().Add(...).

class WP_Event
{
	WP_EEventType m_eType;
	vector m_vPosition;
	float m_fTime;			//!< world time in ms
	EntityID m_SubjectId;	//!< the entity the event happened to, if any
	int m_iSubjectPlayerId;	//!< player id of the subject, 0 if AI or none
}

class WP_EventBuffer
{
	protected static ref WP_EventBuffer s_Instance;

	protected ref array<ref WP_Event> m_aEvents = {};
	protected SCR_BaseGameMode m_HookedGameMode;
	protected BaseWorld m_World;

	//------------------------------------------------------------------------------------------------
	static WP_EventBuffer Get()
	{
		BaseWorld world = GetGame().GetWorld();
		// Statics outlive a Workbench play session, so start fresh when the world changes.
		if (!s_Instance || s_Instance.m_World != world)
		{
			s_Instance = new WP_EventBuffer();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! Connect to game events. Safe to call repeatedly. Server only.
	static void EnsureHooked()
	{
		WP_EventBuffer buffer = Get();
		SCR_BaseGameMode gameMode = SCR_BaseGameMode.Cast(GetGame().GetGameMode());
		if (!gameMode || gameMode == buffer.m_HookedGameMode)
			return;

		gameMode.GetOnControllableDestroyed().Insert(buffer.OnControllableDestroyed);
		buffer.m_HookedGameMode = gameMode;
		WP_Log.Debug("Event buffer hooked to game mode.");
	}

	//------------------------------------------------------------------------------------------------
	protected void OnControllableDestroyed(notnull SCR_InstigatorContextData data)
	{
		IEntity victim = data.GetVictimEntity();
		if (!victim)
			return;

		Add(WP_EEventType.DEATH, victim.GetOrigin(), victim, data.GetVictimPlayerID());
	}

	//------------------------------------------------------------------------------------------------
	void Add(WP_EEventType type, vector position, IEntity subject = null, int subjectPlayerId = 0)
	{
		Prune();

		WP_Event evt = new WP_Event();
		evt.m_eType = type;
		evt.m_vPosition = position;
		evt.m_fTime = GetGame().GetWorld().GetWorldTime();
		if (subject)
			evt.m_SubjectId = subject.GetID();
		evt.m_iSubjectPlayerId = subjectPlayerId;
		m_aEvents.Insert(evt);

		WP_Log.Debug(string.Format("Event %1 at %2", typename.EnumToString(WP_EEventType, type), position));
	}

	//------------------------------------------------------------------------------------------------
	//! Events that happened at or after sinceTime (world time, ms).
	void GetEventsSince(float sinceTime, notnull array<WP_Event> outEvents)
	{
		Prune();
		foreach (WP_Event evt : m_aEvents)
		{
			if (evt.m_fTime >= sinceTime)
				outEvents.Insert(evt);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Count events of "incoming fire" types within radius of position since sinceTime.
	int CountIncomingFire(vector position, float radius, float sinceTime)
	{
		Prune();
		int count;
		float radiusSq = radius * radius;
		foreach (WP_Event evt : m_aEvents)
		{
			if (evt.m_fTime < sinceTime)
				continue;

			if (evt.m_eType != WP_EEventType.SHOT && evt.m_eType != WP_EEventType.HIT && evt.m_eType != WP_EEventType.EXPLOSION)
				continue;

			if (vector.DistanceSq(evt.m_vPosition, position) <= radiusSq)
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	protected void Prune()
	{
		float cutoff = GetGame().GetWorld().GetWorldTime() - WP_Settings.Get().m_fEventBufferLifetime * 1000;
		for (int i = m_aEvents.Count() - 1; i >= 0; i--)
		{
			if (m_aEvents[i].m_fTime < cutoff)
				m_aEvents.Remove(i);
		}
	}
}
