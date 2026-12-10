// War Photographer: server-side entry point for a shutter press (plan: "Shutter press, end to end", steps 2-4).
// Owned by: Core. This is the seam between modules:
//   Network -> HandleShutter -> validate -> Snapshot -> Scoring -> Filing store -> reply through Network -> UI.
// Keep this file thin; real logic belongs in the module that owns it.

class WP_PhotoService
{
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
			Reply(playerId, result, 0, string.Empty);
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

		// Photos already on the roll feed the scorer's tag variety rule
		WP_FilmRollComponent roll = camera.GetLoadedRoll();
		array<ref WP_PhotoRecord> card;
		if (roll)
			card = roll.GetRecords();

		WP_PhotoScorer.Score(snapshot, record, card);
		WP_PhotoStore.Get().AddUnfiled(playerId, record, roll);

		WP_Log.Info(string.Format("Photo #%1 by %2: %3 | %4", record.m_iPhotoId, record.m_sPhotographerName, record.m_sMainSubject, record.FormatBreakdown()));

		string breakdown;
		if (WP_Settings.Get().m_bShowScoreOnShutter)
			breakdown = string.Format("%1\n%2", record.m_sMainSubject, record.FormatBreakdown());

		Reply(playerId, WP_EShutterResult.OK, camera.GetFramesLeft(), breakdown);
	}

	//------------------------------------------------------------------------------------------------
	protected WP_EShutterResult Validate(int playerId, WP_ShutterRequest request, out IEntity photographer, out WP_CameraComponent camera)
	{
		WP_Settings settings = WP_Settings.Get();
		float now = GetGame().GetWorld().GetWorldTime();

		float last;
		if (m_mLastShutterTime.Find(playerId, last) && now - last < settings.m_fMinShutterInterval * 1000)
			return WP_EShutterResult.RATE_LIMITED;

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

		if (vector.Distance(eyes, request.m_vPosition) > settings.m_fMaxCameraOffset)
			return WP_EShutterResult.TOO_FAR_FROM_CAMERA;

		// The lens lives on the client (swaps are local); the server checks it is one this camera can carry and that
		// the reported FOV matches it.
		if (!camera.CanMountLens(request.m_eLens))
			return WP_EShutterResult.BAD_FOV;

		float expectedFov = WP_LensData.GetVerticalFov(request.m_eLens);
		if (request.m_fVerticalFov <= 0 || request.m_fVerticalFov > expectedFov * settings.m_fFovTolerance || request.m_fVerticalFov < expectedFov / settings.m_fFovTolerance)
			return WP_EShutterResult.BAD_FOV;

		if (camera.GetFramesLeft() <= 0)
			return WP_EShutterResult.NO_FRAMES_LEFT;

		request.m_fAspect = Math.Clamp(request.m_fAspect, 1, 3);
		m_mLastShutterTime.Set(playerId, now);
		return WP_EShutterResult.OK;
	}

	//------------------------------------------------------------------------------------------------
	protected void Reply(int playerId, WP_EShutterResult result, int framesLeft, string breakdown)
	{
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(playerId));
		if (controller)
			controller.WP_SendShutterResult(result, framesLeft, breakdown);
	}
}
