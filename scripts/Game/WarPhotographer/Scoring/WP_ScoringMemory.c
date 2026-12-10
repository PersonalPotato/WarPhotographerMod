// War Photographer: what the scorer remembers between photos, for the anti-exploit rules (plan: "Anti-exploit rules").
// Owned by: Scoring. Server only.
//
// - Shot series: shots by one photographer of the same main subject (and the same alive or dead state) less than
//   WP_Settings.m_fRepeatWindow apart. Only the best shot of a series keeps its score.
// - Body log: how many separate series each photographer has shot of each body or wreck, for the fast body decay.

//! One burst of shots of the same subject by one photographer.
class WP_ShotSeries
{
	int m_iPhotographerId;
	IEntity m_Subject;					//!< weak: becomes null if the entity is deleted
	bool m_bSubjectDead;
	float m_fLastTime;					//!< world time in ms of the latest shot in the series
	float m_fBodyFactor = 1;			//!< body decay factor fixed when the series started, so shots in it compare fairly
	ref WP_PhotoRecord m_Best;			//!< the shot that currently keeps its score
}

//! How many series one photographer has shot of one body or wreck.
class WP_BodyShots
{
	int m_iPhotographerId;
	IEntity m_Body;						//!< weak: becomes null if the body is cleaned up
	int m_iSeries;
}

class WP_ScoringMemory
{
	protected static ref WP_ScoringMemory s_Instance;

	protected BaseWorld m_World;
	protected ref array<ref WP_ShotSeries> m_aSeries = {};
	protected ref array<ref WP_BodyShots> m_aBodies = {};

	//! Hard cap on remembered bodies, oldest dropped first.
	protected static const int MAX_BODIES = 512;

	//------------------------------------------------------------------------------------------------
	static WP_ScoringMemory Get()
	{
		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();

		// Statics outlive a Workbench play session, so start fresh when the world changes.
		if (!s_Instance || s_Instance.m_World != world)
		{
			s_Instance = new WP_ScoringMemory();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! Forget everything (tests, or a new round).
	void Clear()
	{
		m_aSeries.Clear();
		m_aBodies.Clear();
	}

	//------------------------------------------------------------------------------------------------
	//! The open series this shot belongs to, or null if it starts a new one.
	WP_ShotSeries FindSeries(int photographerId, IEntity subject, bool subjectDead, float now)
	{
		PruneSeries(now);
		foreach (WP_ShotSeries series : m_aSeries)
		{
			if (series.m_iPhotographerId == photographerId && series.m_Subject == subject && series.m_bSubjectDead == subjectDead)
				return series;
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	WP_ShotSeries StartSeries(int photographerId, IEntity subject, bool subjectDead, float now, float bodyFactor, WP_PhotoRecord record)
	{
		WP_ShotSeries series = new WP_ShotSeries();
		series.m_iPhotographerId = photographerId;
		series.m_Subject = subject;
		series.m_bSubjectDead = subjectDead;
		series.m_fLastTime = now;
		series.m_fBodyFactor = bodyFactor;
		series.m_Best = record;
		m_aSeries.Insert(series);
		return series;
	}

	//------------------------------------------------------------------------------------------------
	//! Series this photographer has already shot of this body, before the current one.
	int GetBodySeriesCount(int photographerId, IEntity body)
	{
		WP_BodyShots entry = FindBody(photographerId, body);
		if (!entry)
			return 0;

		return entry.m_iSeries;
	}

	//------------------------------------------------------------------------------------------------
	void AddBodySeries(int photographerId, IEntity body)
	{
		WP_BodyShots entry = FindBody(photographerId, body);
		if (!entry)
		{
			PruneBodies();
			entry = new WP_BodyShots();
			entry.m_iPhotographerId = photographerId;
			entry.m_Body = body;
			m_aBodies.Insert(entry);
		}

		entry.m_iSeries++;
	}

	//------------------------------------------------------------------------------------------------
	protected WP_BodyShots FindBody(int photographerId, IEntity body)
	{
		if (!body)
			return null;

		foreach (WP_BodyShots entry : m_aBodies)
		{
			if (entry.m_iPhotographerId == photographerId && entry.m_Body == body)
				return entry;
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	protected void PruneSeries(float now)
	{
		float windowMs = WP_Settings.Get().m_fRepeatWindow * 1000;
		for (int i = m_aSeries.Count() - 1; i >= 0; i--)
		{
			WP_ShotSeries series = m_aSeries[i];
			if (!series.m_Subject || now - series.m_fLastTime > windowMs)
				m_aSeries.Remove(i);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void PruneBodies()
	{
		for (int i = m_aBodies.Count() - 1; i >= 0; i--)
		{
			if (!m_aBodies[i].m_Body)
				m_aBodies.Remove(i);
		}

		while (m_aBodies.Count() >= MAX_BODIES)
		{
			m_aBodies.RemoveOrdered(0);
		}
	}
}
