// War Photographer: server-side entry point for a shutter press (plan: "Shutter press, end to end", steps 2-4).
// Owned by: Core. This is the seam between modules:
//   Network -> HandleShutter -> validate -> Snapshot -> Scoring -> Filing store -> reply through Network -> UI.
// Keep this file thin; real logic belongs in the module that owns it.
//
// Trust: the request comes from the client, so the server only takes from it what it cannot know itself, which is
// where the camera was and where it pointed (checked against the photographer's eyes), the exposure mode and the
// values the player dialled in (snapped to the camera's real stops), the camera shake, and (with
// m_bTrustClientFocus) where the lens was focused, since focus-and-reframe can't be seen from here. The frame
// shape, the lens, the film speed and the automatic exposure values are worked out here on the server.

class WP_PhotoService
{
	//! Limits for the numbers in a request. Anything outside is refused as BAD_REQUEST.
	protected static const float MAX_WORLD_COORD = 100000;
	protected static const float MAX_ANGLE = 720;
	protected static const float MIN_FOV = 0.5;
	protected static const float MAX_FOV = 170;
	protected static const float MAX_SHAKE = 10000;

	protected static ref WP_PhotoService s_Instance;

	protected BaseWorld m_World;
	protected ref map<int, float> m_mLastShutterTime = new map<int, float>();

	//------------------------------------------------------------------------------------------------
	static WP_PhotoService Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_Instance.m_World != world)
		{
			s_Instance = new WP_PhotoService();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! Server only. playerId comes from the RPC sender, never from the request itself.
	void HandleShutter(int playerId, notnull WP_ShutterRequest request)
	{
		request.m_iPlayerId = playerId;
		WP_EventBuffer.EnsureHooked();

		IEntity photographer;
		WP_CameraComponent camera;
		WP_EShutterResult result = Validate(playerId, request, photographer, camera);
		if (result != WP_EShutterResult.OK)
		{
			WP_Log.Debug(string.Format("Shutter from player %1 refused: %2", playerId, typename.EnumToString(WP_EShutterResult, result)));
			Reply(playerId, result, 0, string.Empty, 0, request.m_iClientShotId);
			return;
		}

		camera.ConsumeFrame();

		WP_SnapshotBuilder builder = new WP_SnapshotBuilder();
		WP_Snapshot snapshot = builder.Build(request, photographer, camera.GetOwner());

		WP_PhotoRecord record = new WP_PhotoRecord();
		record.m_iPhotoId = WP_PhotoStore.Get().NextPhotoId();
		record.m_iPhotographerId = playerId;
		record.m_sPhotographerName = GetGame().GetPlayerManager().GetPlayerName(playerId);
		record.m_fWorldTime = snapshot.m_fWorldTime;
		record.m_fTimeOfDay = snapshot.m_fTimeOfDay;
		record.m_vCameraPosition = request.m_vPosition;
		record.m_vCameraAngles = request.m_vAngles;
		record.m_eLens = request.m_eLens;
		record.m_bPortrait = request.m_bPortrait;
		record.m_iClientShotId = request.m_iClientShotId;
		record.m_fAperture = request.m_fAperture;
		record.m_fShutterSpeed = request.m_fShutterSpeed;
		record.m_iIso = request.m_iIso;
		record.m_fFocusDistance = request.m_fFocusDistance;

		// Photos already on the roll feed the scorer's tag variety rule
		WP_FilmRollComponent roll = camera.GetLoadedRoll();
		array<ref WP_PhotoRecord> card;
		if (roll)
			card = roll.GetRecords();

		WP_PhotoScorer.Score(snapshot, record, card);
		record.m_sAutoCaption = WP_CaptionWriter.Write(snapshot, record);
		WP_PhotoStore.Get().AddUnfiled(playerId, record, roll);

		WP_Log.Info(string.Format("Photo #%1 by %2: %3 | \"%4\" | %5", record.m_iPhotoId, record.m_sPhotographerName, record.m_sMainSubject, record.m_sAutoCaption, record.FormatBreakdown()));

		string breakdown;
		if (WP_Settings.Get().m_bShowScoreOnShutter)
			breakdown = string.Format("%1\n%2", record.m_sMainSubject, record.FormatBreakdown());

		Reply(playerId, WP_EShutterResult.OK, camera.GetFramesLeft(), breakdown, record.m_iPhotoId, request.m_iClientShotId);
	}

	//------------------------------------------------------------------------------------------------
	protected WP_EShutterResult Validate(int playerId, WP_ShutterRequest request, out IEntity photographer, out WP_CameraComponent camera)
	{
		WP_Settings settings = WP_Settings.Get();
		float now = GetGame().GetWorld().GetWorldTime();

		float last;
		if (m_mLastShutterTime.Find(playerId, last) && now - last < settings.m_fMinShutterInterval * 1000)
			return WP_EShutterResult.RATE_LIMITED;

		if (!HasSaneNumbers(request))
			return WP_EShutterResult.BAD_REQUEST;

		RplComponent rpl = RplComponent.Cast(Replication.FindItem(request.m_CameraId));
		if (!rpl)
			return WP_EShutterResult.NO_CAMERA;

		IEntity cameraEntity = rpl.GetEntity();
		if (!cameraEntity)
			return WP_EShutterResult.NO_CAMERA;

		camera = WP_CameraComponent.Cast(cameraEntity.FindComponent(WP_CameraComponent));
		if (!camera)
			return WP_EShutterResult.NO_CAMERA;

		photographer = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		if (!photographer || cameraEntity.GetRootParent() != photographer)
			return WP_EShutterResult.NOT_HOLDING_CAMERA;

		vector eyes = photographer.GetOrigin();
		ChimeraCharacter character = ChimeraCharacter.Cast(photographer);
		if (character)
			eyes = character.EyePosition();

		if (!InRange(vector.Distance(eyes, request.m_vPosition), 0, settings.m_fMaxCameraOffset))
			return WP_EShutterResult.TOO_FAR_FROM_CAMERA;

		// The lens lives on the client (swaps are local); the server checks it is one this camera can carry and that
		// the reported FOV is in the same region.
		if (!camera.CanMountLens(request.m_eLens))
			return WP_EShutterResult.BAD_FOV;

		// In portrait the frame's long side is vertical, so the rendered view is taller (WP_LensData.GetFrameVerticalFov).
		float expectedFov = WP_LensData.GetFrameVerticalFov(request.m_eLens, request.m_bPortrait);
		if (!InRange(request.m_fVerticalFov, expectedFov / settings.m_fFovTolerance, expectedFov * settings.m_fFovTolerance))
			return WP_EShutterResult.BAD_FOV;

		if (camera.GetFramesLeft() <= 0)
			return WP_EShutterResult.NO_FRAMES_LEFT;

		ApplyServerValues(request, photographer, camera);
		m_mLastShutterTime.Set(playerId, now);
		return WP_EShutterResult.OK;
	}

	//------------------------------------------------------------------------------------------------
	//! True for a number inside [min, max]. False for anything else, including "not a number", which fails every
	//! comparison. Always test requests in this form: "refuse if value > max" lets "not a number" through.
	protected static bool InRange(float value, float min, float max)
	{
		return value >= min && value <= max;
	}

	//------------------------------------------------------------------------------------------------
	//! Are all numbers in the request real numbers of a believable size? Says nothing about whether they are true.
	protected bool HasSaneNumbers(WP_ShutterRequest request)
	{
		for (int i = 0; i < 3; i++)
		{
			if (!InRange(request.m_vPosition[i], -MAX_WORLD_COORD, MAX_WORLD_COORD))
				return false;

			if (!InRange(request.m_vAngles[i], -MAX_ANGLE, MAX_ANGLE))
				return false;
		}

		if (!InRange(request.m_fVerticalFov, MIN_FOV, MAX_FOV))
			return false;

		if (!InRange(request.m_fCameraShake, 0, MAX_SHAKE))
			return false;

		int mode = request.m_eExposureMode;
		if (!WP_Exposure.IsValidMode(mode))
			return false;

		// The server works out the automatic values itself, so only the values the player sets in this mode are needed.
		if (WP_Exposure.PlayerSetsShutter(mode) && !InRange(request.m_fShutterSpeed, 0.00001, 60))
			return false;

		if (WP_Exposure.PlayerSetsAperture(mode) && !InRange(request.m_fAperture, 0.5, 64))
			return false;

		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Replace what the server can work out itself, so Snapshot and Scoring never read a client's claim for it.
	protected void ApplyServerValues(WP_ShutterRequest request, IEntity photographer, WP_CameraComponent camera)
	{
		WP_Settings settings = WP_Settings.Get();

		// Frame shape: the 36 x 24 film frame the viewfinder masks to, 3:2 held level or 2:3 in portrait. The client
		// only chooses the orientation; the aspect follows from it.
		request.m_fAspect = WP_LensData.GetFrameAspect(request.m_bPortrait);

		// Field of view: never tighter than the longest carried lens.
		array<WP_ELens> lenses = camera.GetCarriedLenses();
		float narrowestFov = MAX_FOV;
		foreach (WP_ELens carried : lenses)
		{
			narrowestFov = Math.Min(narrowestFov, WP_LensData.GetFrameVerticalFov(carried, request.m_bPortrait));
		}

		request.m_fVerticalFov = Math.Max(request.m_fVerticalFov, narrowestFov / settings.m_fFovZoomSlack);

		// Lens: the carried lens whose field of view is closest to the frame being scored, so the proximity factor
		// and depth of field always belong to the picture that was taken, whatever lens the client named.
		WP_ELens claimedLens = request.m_eLens;
		float bestDiff = float.MAX;
		foreach (WP_ELens lens : lenses)
		{
			float diff = Math.AbsFloat(Math.Log2(request.m_fVerticalFov / WP_LensData.GetFrameVerticalFov(lens, request.m_bPortrait)));
			if (diff < bestDiff)
			{
				bestDiff = diff;
				request.m_eLens = lens;
			}
		}

		if (request.m_eLens != claimedLens)
			WP_Log.Debug(string.Format("Shutter from player %1: lens taken as %2 from a field of view of %3 degrees (client said %4)", request.m_iPlayerId, WP_LensData.GetName(request.m_eLens), request.m_fVerticalFov, WP_LensData.GetName(claimedLens)));

		// Film speed: the server's own camera knows it.
		request.m_iIso = camera.GetIso();

		// Exposure: Auto is solved here; the other modes keep the player's values, snapped to the real stops and to
		// what the lens can do.
		WP_ExposureState exposure = new WP_ExposureState();
		exposure.SetFromValues(request.m_eExposureMode, request.m_fAperture, request.m_fShutterSpeed, request.m_iIso);
		request.m_fShutterSpeed = exposure.GetShutterSpeed(request.m_eLens);
		request.m_fAperture = exposure.GetAperture(request.m_eLens);

		// Focus: the photographer may have focused on something and reframed (focus button), which only their client
		// knows. Take a real distance from it if the server allows that; otherwise measure the focus area here.
		bool focusOk = InRange(request.m_fFocusDistance, WP_Autofocus.MIN_DISTANCE, WP_Autofocus.RANGE);
		if (!settings.m_bTrustClientFocus || !focusOk)
			request.m_fFocusDistance = MeasureFocusDistance(request, photographer, camera.GetOwner());
	}

	//------------------------------------------------------------------------------------------------
	//! The client's autofocus measurement (WP_Autofocus), from the validated transform.
	protected float MeasureFocusDistance(WP_ShutterRequest request, IEntity photographer, IEntity cameraEntity)
	{
		vector mat[4];
		request.GetTransform(mat);

		array<IEntity> exclude = {photographer};
		if (cameraEntity)
			exclude.Insert(cameraEntity);

		return WP_Autofocus.Measure(mat, request.m_fVerticalFov, exclude);
	}

	//------------------------------------------------------------------------------------------------
	//! photoId and clientShotId let the photographer's machine match its image to the photo (0: no photo / no image).
	protected void Reply(int playerId, WP_EShutterResult result, int framesLeft, string breakdown, int photoId, int clientShotId)
	{
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(playerId));
		if (controller)
			controller.WP_SendShutterResult(result, framesLeft, breakdown, photoId, clientShotId);
	}
}
