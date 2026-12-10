// War Photographer: the camera item (plan: WP_CameraComponent).
// Owned by: Camera.
//
// Built on the binoculars gadget so raising, the optic view and inventory handling come from the base game.
// The gadget "activate" input (fire while the gadget is in hand) is the shutter.
//
// Client: reads the rendered camera transform and FOV, packs a WP_ShutterRequest, sends it through the player
// controller (Network module).
// Server: owns the frame counter. The loaded roll is a plain counter for now; the Filing module replaces it with a
// WP_FilmRollComponent item that holds the unfiled records.

[EntityEditorProps(category: "GameScripted/WarPhotographer", description: "War Photographer camera", color: "0 0 255 255")]
class WP_CameraComponentClass : SCR_BinocularsComponentClass
{
}

class WP_CameraComponent : SCR_BinocularsComponent
{
	[Attribute(defvalue: WP_ELens.STANDARD_50.ToString(), uiwidget: UIWidgets.ComboBox, desc: "Mounted lens", enums: ParamEnumArray.FromEnum(WP_ELens), category: "WarPhotographer")]
	protected WP_ELens m_eLens;

	[Attribute(defvalue: WP_EExposureMode.AUTO.ToString(), uiwidget: UIWidgets.ComboBox, desc: "Exposure mode", enums: ParamEnumArray.FromEnum(WP_EExposureMode), category: "WarPhotographer")]
	protected WP_EExposureMode m_eExposureMode;

	[Attribute(defvalue: "5.6", desc: "Aperture (f-number)", params: "1.4 22 0.1", category: "WarPhotographer")]
	protected float m_fAperture;

	[Attribute(defvalue: "0.004", desc: "Shutter speed in seconds (0.004 = 1/250)", params: "0.0005 1 0.0001", category: "WarPhotographer")]
	protected float m_fShutterSpeed;

	[Attribute(defvalue: "400", desc: "Film speed of the loaded roll (100, 400 or 1600)", params: "100 1600 1", category: "WarPhotographer")]
	protected int m_iIso;

	[Attribute(defvalue: "50", desc: "Shutter lag in milliseconds", params: "0 500 1", category: "WarPhotographer")]
	protected int m_iShutterLagMs;

	//! Frames left on the loaded roll. Authoritative on the server only.
	protected int m_iFramesLeft = WP_Const.FRAMES_PER_ROLL;

	//! Client: a shutter press is waiting out the shutter lag.
	protected bool m_bShutterPending;

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		// Make sure the server starts recording events as soon as a camera exists in the world.
		if (Replication.IsServer() || !Replication.IsRunning())
			GetGame().GetCallqueue().CallLater(HookEventBuffer, 0);
	}

	//------------------------------------------------------------------------------------------------
	protected void HookEventBuffer()
	{
		WP_EventBuffer.EnsureHooked();
	}

	//------------------------------------------------------------------------------------------------
	//! Gadget activate input = shutter. Only works while the camera is raised to the eye.
	override void ActivateAction()
	{
		if (!m_bFocused || m_bShutterPending)
			return;

		if (!m_CharacterOwner || m_CharacterOwner != SCR_PlayerController.GetLocalControlledEntity())
			return;

		m_bShutterPending = true;
		GetGame().GetCallqueue().CallLater(FireShutter, m_iShutterLagMs);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: capture what the player actually sees and send it to the server.
	protected void FireShutter()
	{
		m_bShutterPending = false;

		if (!m_bFocused)
			return;

		CameraManager cameraManager = GetGame().GetCameraManager();
		if (!cameraManager)
			return;

		CameraBase camera = cameraManager.CurrentCamera();
		if (!camera)
			return;

		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		if (!controller)
			return;

		RplComponent rpl = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (!rpl)
		{
			WP_Log.Error("Camera has no RplComponent, cannot send shutter.");
			return;
		}

		vector mat[4];
		camera.GetWorldCameraTransform(mat);

		vector rot[3];
		rot[0] = mat[0];
		rot[1] = mat[1];
		rot[2] = mat[2];

		WP_ShutterRequest request = new WP_ShutterRequest();
		request.m_iPlayerId = controller.GetPlayerId();
		request.m_CameraId = Replication.FindItemId(rpl);
		request.m_vPosition = mat[3];
		request.m_vAngles = Math3D.MatrixToAngles(rot);
		request.m_fVerticalFov = camera.GetVerticalFOV();
		request.m_fAspect = GetScreenAspect();
		request.m_eLens = m_eLens;
		request.m_eExposureMode = m_eExposureMode;
		request.m_fFocusDistance = MeasureFocusDistance(mat);
		request.m_fAperture = m_fAperture;
		request.m_fShutterSpeed = m_fShutterSpeed;
		request.m_iIso = m_iIso;

		WP_Log.Debug(string.Format("Shutter: pos %1 ang %2 vfov %3 focus %4", request.m_vPosition, request.m_vAngles, request.m_fVerticalFov, request.m_fFocusDistance));

		controller.WP_SendShutter(request);
	}

	//------------------------------------------------------------------------------------------------
	//! Autofocus: distance to whatever sits under the centre of the frame.
	protected float MeasureFocusDistance(vector mat[4])
	{
		TraceParam trace = new TraceParam();
		trace.Start = mat[3];
		trace.End = mat[3] + mat[2] * 1000;
		trace.Flags = TraceFlags.ENTS | TraceFlags.WORLD;
		trace.LayerMask = EPhysicsLayerPresets.Projectile;
		trace.Exclude = m_CharacterOwner;

		float fraction = GetGame().GetWorld().TraceMove(trace, null);
		return fraction * 1000;
	}

	//------------------------------------------------------------------------------------------------
	protected float GetScreenAspect()
	{
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (workspace && workspace.GetHeight() > 0)
		{
			float width = workspace.GetWidth();
			float height = workspace.GetHeight();
			return width / height;
		}

		return 16.0 / 9.0;
	}

	//------------------------------------------------------------------------------------------------
	// Server-side roll handling (placeholder until WP_FilmRollComponent exists)
	//------------------------------------------------------------------------------------------------
	bool ConsumeFrame()
	{
		if (m_iFramesLeft <= 0)
			return false;

		m_iFramesLeft--;
		return true;
	}

	//------------------------------------------------------------------------------------------------
	int GetFramesLeft()
	{
		return m_iFramesLeft;
	}

	//------------------------------------------------------------------------------------------------
	WP_ELens GetLens()
	{
		return m_eLens;
	}
}
