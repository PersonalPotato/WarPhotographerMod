// War Photographer: autofocus measurement, shared by the camera (client), the photo look and the server fallback.
// Owned by: Camera.
//
// The focus area is a small square in the middle of the frame, like an SLR's centre focus point. Five rays (centre
// and four around it); the nearest hit wins, so a gap between branches or a thin subject doesn't send the focus to
// the horizon. The viewfinder draws the area from FOCUS_AREA.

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

			nearest = Math.Min(nearest, world.TraceMove(trace, null) * RANGE);
		}

		return Math.Max(nearest, MIN_DISTANCE);
	}
}
