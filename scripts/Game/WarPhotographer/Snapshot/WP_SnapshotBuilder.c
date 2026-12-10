// War Photographer: builds a WP_Snapshot on the server (plan: "Shutter press, end to end", step 3).
// Owned by: Snapshot.
//
// 1. Query characters and vehicles in range of the camera, keeping only those that can touch the view frustum.
// 2. Project each into the frame using the camera transform and FOV from the request.
// 3. Raycast from the camera to head, torso and pelvis (or vehicle points) for line of sight. Only subjects with a
//    point in frame get raycasts and count against the raycast budget.
// 4. Pull recent events from WP_EventBuffer that fall inside the frame.

class WP_SnapshotBuilder
{
	protected static const float CHARACTER_HEIGHT = 1.8;

	//! Bounding radius around an entity's origin for the frustum pre-check. Generous on purpose: the pre-check only
	//! has to throw out what cannot be in frame, the per-point projection decides what is.
	protected static const float CHARACTER_CULL_RADIUS = 2.5;
	protected static const float VEHICLE_CULL_RADIUS = 15;

	protected IEntity m_Photographer;
	protected IEntity m_CameraItem;
	protected ref array<IEntity> m_aCandidates = {};
	protected ref array<IEntity> m_aTraceExclude = {};

	// Camera basis, filled from the request
	protected vector m_vCamPos;
	protected vector m_vRight;
	protected vector m_vUp;
	protected vector m_vForward;
	protected float m_fTanHalfV;
	protected float m_fTanHalfH;
	protected float m_fVFovRad;
	//! 1 / cos(half FOV): turns a bounding radius into slack on the frustum's side planes.
	protected float m_fSideSlackH;
	protected float m_fSideSlackV;
	protected float m_fLineOfSightSlack;

	//------------------------------------------------------------------------------------------------
	WP_Snapshot Build(notnull WP_ShutterRequest request, notnull IEntity photographer, IEntity cameraItem)
	{
		WP_Settings settings = WP_Settings.Get();
		BaseWorld world = GetGame().GetWorld();

		m_Photographer = photographer;
		m_CameraItem = cameraItem;
		m_aTraceExclude.Clear();
		m_aTraceExclude.Insert(photographer);
		if (cameraItem)
			m_aTraceExclude.Insert(cameraItem);

		vector mat[4];
		request.GetTransform(mat);
		m_vRight = mat[0];
		m_vUp = mat[1];
		m_vForward = mat[2];
		m_vCamPos = mat[3];
		m_fVFovRad = request.m_fVerticalFov * Math.DEG2RAD;
		m_fTanHalfV = Math.Tan(m_fVFovRad * 0.5);
		m_fTanHalfH = Math.Tan(request.GetHorizontalFov() * Math.DEG2RAD * 0.5);
		m_fSideSlackH = Math.Sqrt(1 + m_fTanHalfH * m_fTanHalfH);
		m_fSideSlackV = Math.Sqrt(1 + m_fTanHalfV * m_fTanHalfV);
		m_fLineOfSightSlack = settings.m_fLineOfSightSlack;

		WP_Snapshot snapshot = new WP_Snapshot();
		snapshot.m_Request = request;
		snapshot.m_Photographer = photographer;
		snapshot.m_sPhotographerFactionKey = GetFactionKey(photographer);
		snapshot.m_fWorldTime = world.GetWorldTime();

		// 1. Candidates: in range and able to touch the view frustum
		m_aCandidates.Clear();
		world.QueryEntitiesBySphere(m_vCamPos, settings.m_fMaxSubjectRange, AddCandidate, FilterCandidate, EQueryEntitiesFlags.DYNAMIC);
		SortCandidatesByDistance();

		// 2 + 3. Project and trace, nearest first. BuildSubject returns null without raycasting for anything that has
		// no point in frame, so only subjects that are in the picture use up the raycast budget.
		foreach (IEntity candidate : m_aCandidates)
		{
			if (snapshot.m_aSubjects.Count() >= settings.m_iMaxSubjectsTraced)
				break;

			WP_SnapshotSubject subject = BuildSubject(candidate);
			if (subject)
				snapshot.m_aSubjects.Insert(subject);
		}

		// 4. Events
		float now = snapshot.m_fWorldTime;
		array<WP_Event> recent = {};
		WP_EventBuffer.Get().GetEventsSince(now - settings.m_fMomentWindow * 1000, recent);
		float sx, sy;
		foreach (WP_Event evt : recent)
		{
			if (Project(evt.m_vPosition + "0 0.5 0", sx, sy) && IsOnScreen(sx, sy))
				snapshot.m_aEventsInFrame.Insert(evt);
		}

		snapshot.m_iIncomingFireNearby = WP_EventBuffer.Get().CountIncomingFire(photographer.GetOrigin(), settings.m_fIncomingFireRadius, now - 2000);
		snapshot.m_fTimeOfDay = GetTimeOfDay();

		WP_Log.Debug(string.Format("Snapshot: %1 candidates near the frustum, %2 in frame, %3 events in frame, %4 incoming fire",
			m_aCandidates.Count(), snapshot.m_aSubjects.Count(), snapshot.m_aEventsInFrame.Count(), snapshot.m_iIncomingFireNearby));

		return snapshot;
	}

	//------------------------------------------------------------------------------------------------
	protected bool FilterCandidate(IEntity e)
	{
		if (e == m_Photographer)
			return false;

		if (ChimeraCharacter.Cast(e))
			return true;

		return Vehicle.Cast(e) != null;
	}

	//------------------------------------------------------------------------------------------------
	protected bool AddCandidate(IEntity e)
	{
		float radius = VEHICLE_CULL_RADIUS;
		if (ChimeraCharacter.Cast(e))
			radius = CHARACTER_CULL_RADIUS;

		if (CanTouchFrustum(e.GetOrigin(), radius))
			m_aCandidates.Insert(e);

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Cheap, conservative test: can a sphere of this radius reach into the view frustum? No raycasts, no bones.
	protected bool CanTouchFrustum(vector centre, float radius)
	{
		vector d = centre - m_vCamPos;
		float z = vector.Dot(d, m_vForward);
		if (z < -radius)
			return false;

		float depth = Math.Max(z, 0);
		if (Math.AbsFloat(vector.Dot(d, m_vRight)) > depth * m_fTanHalfH + radius * m_fSideSlackH)
			return false;

		return Math.AbsFloat(vector.Dot(d, m_vUp)) <= depth * m_fTanHalfV + radius * m_fSideSlackV;
	}

	//------------------------------------------------------------------------------------------------
	protected void SortCandidatesByDistance()
	{
		// Insertion sort: candidate lists are small.
		for (int i = 1; i < m_aCandidates.Count(); i++)
		{
			IEntity current = m_aCandidates[i];
			float currentDist = vector.DistanceSq(current.GetOrigin(), m_vCamPos);
			int j = i - 1;
			while (j >= 0 && vector.DistanceSq(m_aCandidates[j].GetOrigin(), m_vCamPos) > currentDist)
			{
				m_aCandidates[j + 1] = m_aCandidates[j];
				j--;
			}

			m_aCandidates[j + 1] = current;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Null when the entity has no point in frame. That case costs a few projections and nothing else.
	protected WP_SnapshotSubject BuildSubject(IEntity e)
	{
		array<vector> points = {};
		ChimeraCharacter character = ChimeraCharacter.Cast(e);
		float subjectHeight;
		if (character)
		{
			GetCharacterPoints(character, points);
			subjectHeight = CHARACTER_HEIGHT;
		}
		else
		{
			subjectHeight = GetVehiclePoints(e, points);
		}

		// Project first. Raycasts and the rest of the work are only for subjects that are in the picture.
		array<vector> pointsInFrame = {};
		float sx, sy;
		float sumX, sumY;
		foreach (vector point : points)
		{
			if (!Project(point, sx, sy) || !IsOnScreen(sx, sy))
				continue;

			pointsInFrame.Insert(point);
			sumX += sx;
			sumY += sy;
		}

		if (pointsInFrame.IsEmpty())
			return null;

		WP_SnapshotSubject subject = new WP_SnapshotSubject();
		subject.m_Entity = e;
		subject.m_fDistance = vector.Distance(e.GetOrigin(), m_vCamPos);
		subject.m_sFactionKey = GetFactionKey(e);
		subject.m_iPointsTested = points.Count();
		subject.m_iPointsInFrame = pointsInFrame.Count();
		subject.m_fScreenX = sumX / subject.m_iPointsInFrame;
		subject.m_fScreenY = sumY / subject.m_iPointsInFrame;

		if (character)
		{
			subject.m_bIsCharacter = true;
			CharacterControllerComponent controller = character.GetCharacterController();
			if (controller)
				subject.m_bDead = controller.IsDead();
		}
		else
		{
			subject.m_bIsVehicle = true;
			DamageManagerComponent damage = DamageManagerComponent.Cast(e.FindComponent(DamageManagerComponent));
			if (damage)
				subject.m_bDead = damage.GetState() == EDamageState.DESTROYED;
		}

		PlayerManager playerManager = GetGame().GetPlayerManager();
		if (playerManager)
			subject.m_iPlayerId = playerManager.GetPlayerIdFromControlledEntity(e);

		foreach (vector visiblePoint : pointsInFrame)
		{
			if (HasLineOfSight(visiblePoint, e))
				subject.m_iPointsVisible++;
		}

		// Size in frame: angular height over vertical FOV
		float angular = 2 * Math.Atan2(subjectHeight * 0.5, Math.Max(subject.m_fDistance, 0.1));
		subject.m_fFrameHeight = angular / m_fVFovRad;

		// Facing: entity forward against direction to camera, on the horizontal plane
		vector entityMat[4];
		e.GetWorldTransform(entityMat);
		vector fwd = entityMat[2];
		vector toCam = m_vCamPos - e.GetOrigin();
		fwd[1] = 0;
		toCam[1] = 0;
		subject.m_bFacingCamera = vector.Dot(fwd.Normalized(), toCam.Normalized()) > 0.3;

		Physics physics = e.GetPhysics();
		if (physics)
			subject.m_fSpeed = physics.GetVelocity().Length();

		return subject;
	}

	//------------------------------------------------------------------------------------------------
	protected void GetCharacterPoints(ChimeraCharacter character, notnull array<vector> outPoints)
	{
		AddBonePoint(character, "Head", "0 1.65 0", outPoints);
		AddBonePoint(character, "Spine3", "0 1.3 0", outPoints);
		AddBonePoint(character, "Hips", "0 0.95 0", outPoints);
	}

	//------------------------------------------------------------------------------------------------
	//! World position of a bone, or of a model-space fallback offset if the bone is missing.
	protected void AddBonePoint(IEntity e, string boneName, vector fallbackOffset, notnull array<vector> outPoints)
	{
		Animation anim = e.GetAnimation();
		if (anim)
		{
			TNodeId bone = anim.GetBoneIndex(boneName);
			if (bone != -1)
			{
				vector boneMat[4];
				if (anim.GetBoneMatrix(bone, boneMat))
				{
					outPoints.Insert(e.CoordToParent(boneMat[3]));
					return;
				}
			}
		}

		outPoints.Insert(e.CoordToParent(fallbackOffset));
	}

	//------------------------------------------------------------------------------------------------
	//! Points on a vehicle's bounding box. Returns the vehicle height.
	protected float GetVehiclePoints(IEntity e, notnull array<vector> outPoints)
	{
		vector mins, maxs;
		e.GetWorldBounds(mins, maxs);
		vector centre = (mins + maxs) * 0.5;
		outPoints.Insert(centre);
		outPoints.Insert(Vector(centre[0], maxs[1] - 0.2, centre[2]));
		outPoints.Insert(Vector(centre[0], mins[1] + 0.5, centre[2]));
		return Math.Max(maxs[1] - mins[1], 1);
	}

	//------------------------------------------------------------------------------------------------
	//! Project a world point into normalised frame coordinates. False if behind the camera.
	protected bool Project(vector worldPos, out float screenX, out float screenY)
	{
		vector d = worldPos - m_vCamPos;
		float z = vector.Dot(d, m_vForward);
		if (z <= 0.05)
			return false;

		screenX = vector.Dot(d, m_vRight) / (z * m_fTanHalfH);
		screenY = vector.Dot(d, m_vUp) / (z * m_fTanHalfV);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsOnScreen(float screenX, float screenY)
	{
		return screenX >= -1 && screenX <= 1 && screenY >= -1 && screenY <= 1;
	}

	//------------------------------------------------------------------------------------------------
	//! Clear if the trace reaches the point, stops within m_fLineOfSightSlack metres of it, or hits the target itself.
	//! The slack is a fixed distance, not a share of the ray: a share would let a wall metres in front of a distant
	//! subject count as clear.
	protected bool HasLineOfSight(vector point, IEntity target)
	{
		TraceParam trace = new TraceParam();
		trace.Start = m_vCamPos;
		trace.End = point;
		trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		trace.LayerMask = EPhysicsLayerPresets.Projectile;
		trace.ExcludeArray = m_aTraceExclude;

		float fraction = GetGame().GetWorld().TraceMove(trace, null);
		if (fraction >= 1)
			return true;

		if ((1 - fraction) * vector.Distance(m_vCamPos, point) <= m_fLineOfSightSlack)
			return true;

		IEntity hit = trace.TraceEnt;
		if (!hit)
			return false;

		return hit == target || hit.GetRootParent() == target;
	}

	//------------------------------------------------------------------------------------------------
	protected string GetFactionKey(IEntity e)
	{
		FactionAffiliationComponent affiliation = FactionAffiliationComponent.Cast(e.FindComponent(FactionAffiliationComponent));
		if (!affiliation)
			return string.Empty;

		Faction faction = affiliation.GetAffiliatedFaction();
		if (!faction)
			return string.Empty;

		return faction.GetFactionKey();
	}

	//------------------------------------------------------------------------------------------------
	protected float GetTimeOfDay()
	{
		ChimeraWorld world = ChimeraWorld.CastFrom(GetGame().GetWorld());
		if (!world)
			return -1;

		TimeAndWeatherManagerEntity weather = world.GetTimeAndWeatherManager();
		if (!weather)
			return -1;

		return weather.GetTimeOfTheDay();
	}
}
