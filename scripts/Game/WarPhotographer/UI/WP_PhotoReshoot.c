// War Photographer: the front page's "tier 2" picture. When a photo has no captured image on this machine, render the
// spot it was taken from, live, through a second world camera and the photo look (exposure, depth of field, grain).
// Owned by: UI. Client only.
//
// It is the place, not the moment: the camera stands where the photographer stood, with the same lens and settings,
// but whoever was in frame has moved on. It is still far closer to the photo than a captioned grey frame. As soon as
// the real image is registered (WP_PhotoThumbnail.GetOnRegistered) the front page rebuilds and shows that instead.
//
// Uses Camera's public look API (WP_PhotoLook, WP_PhotoLookParams) on its own render camera index
// (WP_Settings.m_iFrontPageReshootCamera), so it never touches the player's main view.

class WP_PhotoReshoot
{
	protected static const int COLOR_CLEAR = 0xFF2A2A2A;
	protected static const float NEAR_PLANE = 0.3;		//!< metres; keeps the photographer's own head out of the shot
	protected static const float FAR_PLANE = 4000;		//!< metres
	protected static const float NEUTRAL_APERTURE = 8;
	protected static const float NEUTRAL_SHUTTER = 0.004;
	protected static const int NEUTRAL_ISO = 100;
	protected static const float NEUTRAL_FOCUS = 20;

	protected vector m_vPosition;
	protected vector m_vAngles;
	protected WP_ELens m_eLens;
	protected ref WP_PhotoLookParams m_Params;

	protected RenderTargetWidget m_wTarget;
	protected ref WP_PhotoLook m_Look;
	protected int m_iCamera = -1;

	protected static const int EXPOSURE_SYNC_MS = 250;

	//------------------------------------------------------------------------------------------------
	//! A re-shoot for entry, or null when there should be none: the setting is off, there is no screen, the photo
	//! already has an image, or the entry has no camera position (an older server).
	static WP_PhotoReshoot FromEntry(notnull WP_FrontPageEntry entry)
	{
		if (System.IsConsoleApp() || !WP_Settings.Get().m_bFrontPageReshoot)
			return null;

		if (!entry.m_bHasCamera || WP_PhotoThumbnail.HasImage(entry.m_iPhotoId))
			return null;

		WP_PhotoReshoot reshoot = new WP_PhotoReshoot();
		reshoot.m_vPosition = entry.m_vCameraPosition;
		reshoot.m_vAngles = entry.m_vCameraAngles;
		reshoot.m_eLens = entry.m_eLens;
		reshoot.m_Params = BuildLook(entry);
		return reshoot;
	}

	//------------------------------------------------------------------------------------------------
	//! The photo's look: its exposure error at the time it was taken (not now), aperture, focus, shutter and ISO.
	//! Entries without exposure data get a neutral, correctly exposed look.
	protected static WP_PhotoLookParams BuildLook(notnull WP_FrontPageEntry entry)
	{
		if (!entry.HasExposure())
		{
			WP_PhotoLookParams neutral = new WP_PhotoLookParams();
			neutral.m_fEvShift = 0;
			neutral.m_fAperture = NEUTRAL_APERTURE;
			neutral.m_fFocalLength = WP_LensData.GetFocalLength(entry.m_eLens);
			neutral.m_fFocusDistance = NEUTRAL_FOCUS;
			neutral.m_fShutterSpeed = NEUTRAL_SHUTTER;
			neutral.m_iIso = NEUTRAL_ISO;
			return neutral;
		}

		WP_ShutterRequest request = new WP_ShutterRequest();
		request.m_eLens = entry.m_eLens;
		request.m_fAperture = entry.m_fAperture;
		request.m_fShutterSpeed = entry.m_fShutterSpeed;
		request.m_iIso = entry.m_iIso;
		request.m_fFocusDistance = entry.m_fFocusDistance;

		// Unknown time of day: treat the photo as correctly exposed.
		float sceneEv = WP_Exposure.GetCameraEv(entry.m_fAperture, entry.m_fShutterSpeed, entry.m_iIso);
		if (entry.m_fTimeOfDay >= 0)
			sceneEv = WP_Exposure.GetSceneEv(entry.m_fTimeOfDay);

		return WP_PhotoLookParams.FromRequest(request, sceneEv);
	}

	//------------------------------------------------------------------------------------------------
	//! Put the render inside parent (filling it) and start drawing. False if the engine refused, in which case the
	//! caller shows its placeholder.
	bool Start(notnull Widget parent)
	{
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return false;

		WP_Settings settings = WP_Settings.Get();
		int camera = Math.ClampInt(settings.m_iFrontPageReshootCamera, 1, 31);

		WidgetFlags flags = WidgetFlags.VISIBLE | WidgetFlags.IGNORE_CURSOR;
		m_wTarget = RenderTargetWidget.Cast(GetGame().GetWorkspace().CreateWidget(WidgetType.RenderTargetWidgetTypeID, flags, Color.FromInt(Color.WHITE), 0, parent));
		if (!m_wTarget)
		{
			WP_Log.Warning("Front page re-shoot: could not create a render target, showing the placeholder.");
			return false;
		}

		WP_UIHelper.FillParent(m_wTarget);
		m_wTarget.SetClearColor(true, COLOR_CLEAR);
		float resolution = Math.Clamp(settings.m_fFrontPageReshootResolution, 0.25, 1);
		m_wTarget.SetResolutionScale(resolution, resolution);
		m_wTarget.SetMaxFPS(settings.m_iFrontPageReshootMaxFps);

		vector transform[4];
		vector rotation[3];
		Math3D.AnglesToMatrix(m_vAngles, rotation);
		transform[0] = rotation[0];
		transform[1] = rotation[1];
		transform[2] = rotation[2];
		transform[3] = m_vPosition;

		world.SetCameraType(camera, CameraType.PERSPECTIVE);
		world.SetCameraEx(camera, transform);
		world.SetCameraVerticalFOV(camera, WP_LensData.GetVerticalFov(m_eLens));
		world.SetCameraNearPlane(camera, NEAR_PLANE);
		world.SetCameraFarPlane(camera, FAR_PLANE);

		m_wTarget.SetWorld(world, camera);
		m_iCamera = camera;

		m_Look = new WP_PhotoLook();
		m_Look.Apply(camera, m_Params);

		// A second camera has no auto-exposure worth having (the first PC test came out very dark), so borrow the
		// main view's, as vanilla PIP scopes do (SCR_2DPIPSightsComponent). That puts the camera in manual exposure,
		// where AdjustCameraEV barely shows (PC test: 7 stops over came out 25% brighter). The photo's EV shift is
		// done by the look's ColorsEffect pass (Camera, m_bLookExposureInPostProcess), so it isn't added here too.
		world.AdjustCameraEV(camera, 0);
		SyncExposure();
		GetGame().GetCallqueue().CallLater(SyncExposure, EXPOSURE_SYNC_MS, true);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//------------------------------------------------------------------------------------------------
	protected void SyncExposure()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!world || m_iCamera < 0)
			return;

		// Match the main view's brightness. The photo's own over/under shift (m_fEvShift) is in the look's
		// ColorsEffect pass, the same as the viewfinder; with the look's camera-EV route (setting off) fold it in here.
		float brightness = world.GetCameraHDRBrightness(world.GetCurrentCameraId());
		if (brightness <= 0)
			return;

		if (!WP_Settings.Get().m_bLookExposureInPostProcess)
			brightness *= Math.Pow(2, m_Params.m_fEvShift);

		world.SetCameraHDRBrightness(m_iCamera, brightness);
	}

	//------------------------------------------------------------------------------------------------
	//! Take the look off the render camera and remove the widget. Safe to call more than once.
	void Stop()
	{
		if (GetGame() && GetGame().GetCallqueue())
			GetGame().GetCallqueue().Remove(SyncExposure);

		BaseWorld world;
		if (GetGame())
			world = GetGame().GetWorld();

		// Back to automatic exposure, so the camera index is left as we found it.
		if (world && m_iCamera >= 0)
			world.SetCameraHDRBrightness(m_iCamera, -1);

		// GetGame() is gone when this runs from the destructor at shutdown; the world and its cameras are too.
		if (m_Look && GetGame())
			m_Look.Clear();

		m_Look = null;

		if (m_wTarget)
			m_wTarget.RemoveFromHierarchy();

		m_wTarget = null;
		m_iCamera = -1;
	}

	//------------------------------------------------------------------------------------------------
	bool IsRunning()
	{
		return m_wTarget != null;
	}

	//------------------------------------------------------------------------------------------------
	void ~WP_PhotoReshoot()
	{
		Stop();
	}
}
