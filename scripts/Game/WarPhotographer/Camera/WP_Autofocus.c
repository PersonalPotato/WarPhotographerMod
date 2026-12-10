// War Photographer: autofocus measurement, shared by the camera (client), the photo look and the server fallback.
// Owned by: Camera.
//
// The focus area is a small square in the middle of the frame, like an SLR's centre focus point. Five rays (centre
// and four around it); the nearest hit wins, so a gap between branches or a thin subject doesn't send the focus to
// the horizon. The viewfinder draws the area from FOCUS_AREA. MeasureWithSubject also says which character or vehicle
// the nearest ray hit, so the camera can lock on to it and follow it while the photographer reframes.

class WP_Autofocus
{
	//! Focus area half-size as a fraction of the half frame height.
	static const float FOCUS_AREA = 0.1;
	//! How far autofocus reaches, in metres. Nothing hit = focused at this distance (infinity, in practice).
	static const float RANGE = 1000;
	//! Closest the lens focuses, in metres.
	static const float MIN_DISTANCE = 0.5;

	//------------------------------------------------------------------------------------------------
	//! Distance to the nearest thing in the focus area of a view. mat: view transform (mat[2] forward),
	//! verticalFov in degrees, exclude: the photographer and the camera item.
	static float Measure(vector mat[4], float verticalFov, array<IEntity> exclude)
	{
		IEntity subject;
		return MeasureWithSubject(mat, verticalFov, exclude, subject);
	}

	//------------------------------------------------------------------------------------------------
	//! Measure, and also the subject the nearest ray hit: its root entity if that is a character or a vehicle, null
	//! for terrain, buildings, props and nothing.
	static float MeasureWithSubject(vector mat[4], float verticalFov, array<IEntity> exclude, out IEntity subject)
	{
		subject = null;
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return RANGE;

		// Half-size of the focus area as a direction offset (small-angle), from the vertical field of view
		float half = Math.Tan(Math.Max(verticalFov, 1) * Math.DEG2RAD * 0.5) * FOCUS_AREA;

		float nearest = RANGE;
		for (int i = 0; i < 5; i++)
		{
			vector dir = mat[2];
			switch (i)
			{
				case 1: dir = dir + mat[0] * half; break;
				case 2: dir = dir - mat[0] * half; break;
				case 3: dir = dir + mat[1] * half; break;
				case 4: dir = dir - mat[1] * half; break;
			}

			TraceParam trace = new TraceParam();
			trace.Start = mat[3];
			trace.End = mat[3] + dir.Normalized() * RANGE;
			trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
			trace.LayerMask = EPhysicsLayerPresets.Projectile;
			trace.ExcludeArray = exclude;

			float distance = world.TraceMove(trace, null) * RANGE;
			if (distance < nearest)
			{
				nearest = distance;
				subject = AsSubject(trace.TraceEnt);
			}
		}

		return Math.Max(nearest, MIN_DISTANCE);
	}

	//------------------------------------------------------------------------------------------------
	//! The character or vehicle an entity belongs to (a hit can be on a part or an attachment), or null.
	static IEntity AsSubject(IEntity hit)
	{
		if (!hit)
			return null;

		IEntity root = hit.GetRootParent();
		if (!root)
			root = hit;

		if (ChimeraCharacter.Cast(root) || Vehicle.Cast(root))
			return root;

		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! Where on a subject to focus and draw the brackets: a character's chest, a vehicle's bounding-box centre.
	static vector GetSubjectPoint(notnull IEntity subject)
	{
		ChimeraCharacter character = ChimeraCharacter.Cast(subject);
		if (character)
			return character.EyePosition() - Vector(0, WP_Settings.Get().m_fFocusSubjectChestDrop, 0);

		vector mins, maxs;
		subject.GetWorldBounds(mins, maxs);
		return (mins + maxs) * 0.5;
	}

	//------------------------------------------------------------------------------------------------
	//! Can the camera keep a lock on this subject? Not once it is deleted or a character is dead.
	static bool IsSubjectAlive(IEntity subject)
	{
		if (!subject)
			return false;

		ChimeraCharacter character = ChimeraCharacter.Cast(subject);
		if (character)
		{
			CharacterControllerComponent controller = character.GetCharacterController();
			if (controller && controller.IsDead())
				return false;
		}

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Is a world point inside the film frame of a view? mat: view transform, verticalFov in degrees, aspect: frame
	//! width / height (WP_LensData.GetFrameAspect: 1.5 level, 2/3 portrait).
	static bool IsInFrame(vector mat[4], float verticalFov, vector point, float aspect = 1.5)
	{
		vector dir = point - mat[3];
		float forward = vector.Dot(dir, mat[2]);
		if (forward <= 0)
			return false;

		float halfHeight = Math.Tan(Math.Max(verticalFov, 1) * Math.DEG2RAD * 0.5);
		float halfWidth = halfHeight * aspect;
		return Math.AbsFloat(vector.Dot(dir, mat[1]) / forward) <= halfHeight && Math.AbsFloat(vector.Dot(dir, mat[0]) / forward) <= halfWidth;
	}
}
