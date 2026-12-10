// War Photographer: the photo look. Makes the exposure settings change the picture the way they would on film.
// Owned by: Camera. Client only.
//
//   exposure      camera EV vs scene EV (the same numbers the meter needle and scoring use) brightens or darkens the
//                 picture in the ColorsEffect pass (Brightness), so over-exposure clips to white and under-exposure
//                 goes dark. A post-process pass leaves the viewfinder overlay alone; the engine's own camera exposure
//                 (BaseWorld.AdjustCameraEV, m_bLookExposureInPostProcess off) also brightened the UI on the PC test.
//                 Colour fades a little either way (washed out / muddy).
//   aperture      bokeh depth of field from the lens focal length, the f-number and the autofocus distance.
//   shutter       slow shutter smears the picture while the camera moves (rotation blur, so hand sway and panning
//                 show; a still camera stays sharp, and subjects moving across a still frame are not blurred: the
//                 engine has no per-object blur to drive).
//   film speed    grain: none at ISO 100, light at 400, heavy at 1600, more when under-exposed.
//
// Three parts:
//   WP_PhotoLookParams  what the photo should look like: plain numbers, built from a camera or from a shutter request.
//   WP_PhotoLook        puts a WP_PhotoLookParams on a render camera (four post-process slots).
//   WP_PhotoLookDriver  runs it on the main camera while the local player's camera is raised.
//
// Photo capture (see the photo-capture research): a screenshot of the main view (tier 1) already carries the look,
// because it is drawn on the main camera; only the overlay widgets need hiding. A re-shoot through a
// RenderTargetWidget camera (tier 2) gets the same look with
//   WP_PhotoLook look = new WP_PhotoLook(); look.Apply(cameraIndex, WP_PhotoLookParams.FromRequest(request, sceneEv));
// WP_PhotoLookDriver.GetOnScreen() returns the look currently on screen, for whoever takes the picture.
//
// Console-safe: engine post-process effects and per-camera exposure only; no file or shader access.

//! What the photo should look like. Plain numbers, so capture code can rebuild it from a stored shutter request.
class WP_PhotoLookParams
{
	float m_fEvShift;			//!< stops, + = brighter than a correct exposure
	float m_fAperture;			//!< f-number
	float m_fFocalLength;		//!< mm
	float m_fFocusDistance;		//!< metres
	float m_fShutterSpeed;		//!< seconds
	int m_iIso;

	//------------------------------------------------------------------------------------------------
	//! Look for a camera's current settings, focused at focusDistance metres.
	static WP_PhotoLookParams FromCamera(notnull WP_CameraComponent camera, float focusDistance)
	{
		WP_PhotoLookParams look = new WP_PhotoLookParams();
		look.m_fEvShift = ExposureShift(WP_Exposure.GetExposureError(camera));
		look.m_fAperture = camera.GetAperture();
		look.m_fFocalLength = WP_LensData.GetFocalLength(camera.GetLens());
		look.m_fFocusDistance = focusDistance;
		look.m_fShutterSpeed = camera.GetShutterSpeed();
		look.m_iIso = camera.GetIso();
		return look;
	}

	//------------------------------------------------------------------------------------------------
	//! Look for a photo already taken: the shutter request and the scene EV at the time (WP_Exposure.GetSceneEv).
	static WP_PhotoLookParams FromRequest(notnull WP_ShutterRequest request, float sceneEv)
	{
		WP_PhotoLookParams look = new WP_PhotoLookParams();
		float cameraEv = WP_Exposure.GetCameraEv(request.m_fAperture, request.m_fShutterSpeed, request.m_iIso);
		look.m_fEvShift = ExposureShift(cameraEv - sceneEv);
		look.m_fAperture = request.m_fAperture;
		look.m_fFocalLength = WP_LensData.GetFocalLength(request.m_eLens);
		look.m_fFocusDistance = request.m_fFocusDistance;
		look.m_fShutterSpeed = request.m_fShutterSpeed;
		look.m_iIso = request.m_iIso;
		return look;
	}

	//------------------------------------------------------------------------------------------------
	//! Brightness shift in stops for an exposure error (+ = under-exposed), clamped. + result = brighter.
	static float ExposureShift(float exposureError)
	{
		WP_Settings settings = WP_Settings.Get();
		return Math.Clamp(-exposureError * settings.m_fLookExposureScale, -settings.m_fLookMaxEv, settings.m_fLookMaxEv);
	}

	//------------------------------------------------------------------------------------------------
	//! Stops over (>0) or under (<0) is m_fEvShift; these split it.
	float GetStopsOver()
	{
		return Math.Max(m_fEvShift, 0);
	}

	//------------------------------------------------------------------------------------------------
	float GetStopsUnder()
	{
		return Math.Max(-m_fEvShift, 0);
	}

	//------------------------------------------------------------------------------------------------
	//! ColorsEffect saturation, 1 = unchanged.
	float GetSaturation()
	{
		float lost = WP_Settings.Get().m_fLookSaturationPerStop * (GetStopsOver() + GetStopsUnder());
		return Math.Clamp(1 - lost, 0.4, 1);
	}

	//------------------------------------------------------------------------------------------------
	//! ColorsEffect Brightness for the exposure shift. Post-process runs on the tone-mapped (display) picture, so a
	//! stop is 2^(1/gamma) there, not 2. Multiplier (1 = unchanged), or an offset (0 = unchanged) if the shader adds.
	float GetBrightness()
	{
		WP_Settings settings = WP_Settings.Get();
		float factor = Math.Pow(2, m_fEvShift / Math.Max(settings.m_fLookDisplayGamma, 0.1));
		if (settings.m_bLookBrightnessIsOffset)
			return factor - 1;

		return factor;
	}

	//------------------------------------------------------------------------------------------------
	//! ColorsEffect Brightness that leaves the picture unchanged.
	static float GetNeutralBrightness()
	{
		if (WP_Settings.Get().m_bLookBrightnessIsOffset)
			return 0;

		return 1;
	}

	//------------------------------------------------------------------------------------------------
	//! ColorsEffect contrast, 1 = unchanged.
	float GetContrast()
	{
		WP_Settings settings = WP_Settings.Get();
		float contrast = 1 - settings.m_fLookContrastPerStopUnder * GetStopsUnder() + settings.m_fLookContrastPerStopOver * GetStopsOver();
		return Math.Clamp(contrast, 0.6, 1.4);
	}

	//------------------------------------------------------------------------------------------------
	//! 0 at ISO 100, 1 at ISO 1600, by stops.
	protected float GetIsoFraction()
	{
		return Math.Clamp(Math.Log2(Math.Max(m_iIso, 25) / 100.0) / 4, 0, 1);
	}

	//------------------------------------------------------------------------------------------------
	//! FilmGrainEffect intensity.
	float GetGrainIntensity()
	{
		WP_Settings settings = WP_Settings.Get();
		float grain = Math.Lerp(settings.m_fLookGrainIso100, settings.m_fLookGrainIso1600, GetIsoFraction());
		return grain * (1 + settings.m_fLookGrainPerStopUnder * GetStopsUnder());
	}

	//------------------------------------------------------------------------------------------------
	//! FilmGrainEffect grain size.
	float GetGrainSize()
	{
		WP_Settings settings = WP_Settings.Get();
		return Math.Lerp(settings.m_fLookGrainSizeIso100, settings.m_fLookGrainSizeIso1600, GetIsoFraction());
	}

	//------------------------------------------------------------------------------------------------
	//! RotBlurEffect power: grows with the time the shutter is open.
	float GetBlurPower()
	{
		WP_Settings settings = WP_Settings.Get();
		return Math.Clamp(m_fShutterSpeed * 60 * settings.m_fLookBlurPerSixtieth, 0, settings.m_fLookBlurMax);
	}

	//------------------------------------------------------------------------------------------------
	//! Focal length handed to the depth-of-field shader, in mm.
	float GetDofFocalLength()
	{
		return m_fFocalLength * WP_Settings.Get().m_fLookDofScale;
	}

	//------------------------------------------------------------------------------------------------
	string Describe()
	{
		return string.Format("ev %1 (brightness %7), %2, %3mm at %4 m, %5, ISO %6", m_fEvShift.ToString(-1, 2), WP_Exposure.FormatAperture(m_fAperture), m_fFocalLength, m_fFocusDistance.ToString(-1, 1), WP_Exposure.FormatShutter(m_fShutterSpeed), m_iIso, GetBrightness().ToString(-1, 3));
	}
}

//! One post-process slot of the look.
class WP_PhotoLookPass
{
	PostProcessEffectType m_eType;
	ResourceName m_sMaterial;
	int m_iPriority;
	bool m_bAttached;
	ref Material m_Material;
	bool m_bWarned;

	//------------------------------------------------------------------------------------------------
	void WP_PhotoLookPass(PostProcessEffectType type, ResourceName material)
	{
		m_eType = type;
		m_sMaterial = material;
	}

	//------------------------------------------------------------------------------------------------
	void Attach(BaseWorld world, int camera, int priority)
	{
		m_iPriority = priority;
		m_bAttached = true;
		world.SetCameraPostProcessEffect(camera, priority, m_eType, m_sMaterial);

		m_Material = Material.GetMaterial(m_sMaterial);
		if (!m_Material)
			m_Material = Material.GetOrLoadMaterial(m_sMaterial, 0);

		if (!m_Material && !m_bWarned)
		{
			m_bWarned = true;
			WP_Log.Warning("Photo look: material did not load: " + m_sMaterial);
		}
	}

	//------------------------------------------------------------------------------------------------
	void Detach(BaseWorld world, int camera)
	{
		if (!m_bAttached)
			return;

		m_bAttached = false;
		world.SetCameraPostProcessEffect(camera, m_iPriority, m_eType, string.Empty);
		m_Material = null;
	}

	//------------------------------------------------------------------------------------------------
	//! Returns false if the material is missing or has no such parameter (warns once).
	bool Set(string param, float value)
	{
		if (!m_Material)
			return false;

		if (m_Material.SetParam(param, value))
			return true;

		if (!m_bWarned)
		{
			m_bWarned = true;
			WP_Log.Warning(string.Format("Photo look: %1 has no parameter %2", m_sMaterial, param));
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Like Set, but a missing parameter is not a fault (for optional parameters).
	bool TrySet(string param, float value)
	{
		return m_Material && m_Material.SetParam(param, value);
	}

	//------------------------------------------------------------------------------------------------
	bool IsWorking()
	{
		return m_Material && !m_bWarned;
	}
}

//! Puts a look on one render camera: post-process slots plus the camera's EV shift.
//! The materials are shared, so only one WP_PhotoLook should be applied at a time (stop the viewfinder's look
//! before applying one to a capture camera).
class WP_PhotoLook
{
	protected static const ResourceName MAT_DOF = "{468077857CC895AB}UI/Materials/WarPhotographer/WP_Look_DepthOfField.emat";
	protected static const ResourceName MAT_BLUR = "{6DB3700504A97923}UI/Materials/WarPhotographer/WP_Look_MotionBlur.emat";
	protected static const ResourceName MAT_COLORS = "{B940A2DB186B22AB}UI/Materials/WarPhotographer/WP_Look_Colors.emat";
	protected static const ResourceName MAT_GRAIN = "{745799FD951F612F}UI/Materials/WarPhotographer/WP_Look_Grain.emat";

	//! Used to fold the aperture into the focal length if the depth-of-field shader takes no f-number.
	protected static const float DOF_FALLBACK_FSTOP = 2.8;

	protected ref WP_PhotoLookPass m_Dof = new WP_PhotoLookPass(PostProcessEffectType.DepthOfFieldBokeh, MAT_DOF);
	protected ref WP_PhotoLookPass m_Blur = new WP_PhotoLookPass(PostProcessEffectType.RotBlur, MAT_BLUR);
	protected ref WP_PhotoLookPass m_Colors = new WP_PhotoLookPass(PostProcessEffectType.Colors, MAT_COLORS);
	protected ref WP_PhotoLookPass m_Grain = new WP_PhotoLookPass(PostProcessEffectType.FilmGrain, MAT_GRAIN);

	protected BaseWorld m_World;
	protected int m_iCamera = -1;
	protected bool m_bApplied;
	//! The EV shift went through BaseWorld.AdjustCameraEV (m_bLookExposureInPostProcess off), so Clear resets it.
	protected bool m_bUsedCameraEv;
	protected bool m_bDofHasFStop = true;

	//------------------------------------------------------------------------------------------------
	bool IsApplied()
	{
		return m_bApplied;
	}

	//------------------------------------------------------------------------------------------------
	//! Put the look on render camera `camera` (GetCurrentCameraId() for the main view). Call again to update.
	void Apply(int camera, notnull WP_PhotoLookParams look)
	{
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return;

		if (!m_bApplied || camera != m_iCamera || world != m_World)
			Attach(world, camera);

		if (WP_Settings.Get().m_bLookExposureInPostProcess)
		{
			if (m_bUsedCameraEv)
			{
				world.AdjustCameraEV(camera, 0);
				m_bUsedCameraEv = false;
			}

			m_Colors.Set("Brightness", look.GetBrightness());
		}
		else
		{
			m_Colors.Set("Brightness", WP_PhotoLookParams.GetNeutralBrightness());
			world.AdjustCameraEV(camera, look.m_fEvShift);
			m_bUsedCameraEv = true;
		}

		m_Colors.Set("Saturation", look.GetSaturation());
		m_Colors.Set("Contrast", look.GetContrast());

		m_Grain.Set("Intensity", look.GetGrainIntensity());
		m_Grain.Set("GrainSize", look.GetGrainSize());

		m_Blur.Set("Power", look.GetBlurPower());

		if (WP_Settings.Get().m_bLookDepthOfField)
		{
			float focal = look.GetDofFocalLength();
			if (m_bDofHasFStop && m_Dof.m_Material && !m_Dof.TrySet("FStop", look.m_fAperture))
			{
				m_bDofHasFStop = false;
				WP_Log.Info("Photo look: depth-of-field shader takes no FStop, folding the aperture into the focal length");
			}

			// No f-number on this shader: blur grows with focal length squared over f-number, so fold it in.
			if (!m_bDofHasFStop)
				focal *= Math.Sqrt(DOF_FALLBACK_FSTOP / Math.Max(look.m_fAperture, 1));

			m_Dof.Set("FocusDistance", Math.Max(look.m_fFocusDistance, 0.5));
			m_Dof.Set("FocalLength", focal);
			m_Dof.Set("FocalLengthNear", focal);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Take the look off again: free the slots, and reset the camera EV if the look used it.
	void Clear()
	{
		if (!m_bApplied)
			return;

		m_bApplied = false;
		BaseWorld world = GetGame().GetWorld();
		if (!world || world != m_World)
			return;

		if (m_bUsedCameraEv)
			world.AdjustCameraEV(m_iCamera, 0);

		m_bUsedCameraEv = false;
		m_Dof.Detach(world, m_iCamera);
		m_Blur.Detach(world, m_iCamera);
		m_Colors.Detach(world, m_iCamera);
		m_Grain.Detach(world, m_iCamera);
	}

	//------------------------------------------------------------------------------------------------
	//! Names of passes whose material or parameters did not work, for the self-test. Empty = all fine.
	string GetBrokenPasses()
	{
		string broken;
		if (!m_Dof.IsWorking() && WP_Settings.Get().m_bLookDepthOfField)
			broken += "depth of field ";
		if (!m_Blur.IsWorking())
			broken += "motion blur ";
		if (!m_Colors.IsWorking())
			broken += "colours ";
		if (!m_Grain.IsWorking())
			broken += "grain ";
		return broken.Trim();
	}

	//------------------------------------------------------------------------------------------------
	protected void Attach(BaseWorld world, int camera)
	{
		if (m_bApplied)
			Clear();

		WP_Settings settings = WP_Settings.Get();
		m_World = world;
		m_iCamera = camera;
		m_bApplied = true;

		if (settings.m_bLookDepthOfField)
			m_Dof.Attach(world, camera, settings.m_iLookPriorityDof);

		m_Blur.Attach(world, camera, settings.m_iLookPriorityBlur);
		m_Colors.Attach(world, camera, settings.m_iLookPriorityColors);
		m_Grain.Attach(world, camera, settings.m_iLookPriorityGrain);
	}
}

//! Client: shows the look on the main view while the local player's camera is raised.
class WP_PhotoLookDriver
{
	protected static ref WP_PhotoLookDriver s_Instance;

	protected static bool s_bHooked;

	protected BaseWorld m_World;
	protected bool m_bRunning;

	protected WP_CameraComponent m_Camera;
	protected ref WP_PhotoLook m_Look = new WP_PhotoLook();
	protected ref WP_PhotoLookParams m_OnScreen;

	protected float m_fEvShift;			//!< smoothed
	protected float m_fLastUpdateMs = -1;
	//! Depth of field needs some focus distance before the camera has ever been focused.
	protected static const float UNFOCUSED_DISTANCE = 10;

	//------------------------------------------------------------------------------------------------
	static WP_PhotoLookDriver Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_Instance.m_World != world)
		{
			if (s_Instance)
				s_Instance.Stop();

			s_Instance = new WP_PhotoLookDriver();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! Subscribe to the camera's raise and lower events. Safe to call any number of times; does nothing on a
	//! dedicated server.
	static void EnsureHooked()
	{
		if (System.IsConsoleApp())
			return;

		// A static handler, so the subscription outlives the per-world instance (the camera's invokers are static too).
		if (s_bHooked)
			return;

		WP_CameraComponent.GetOnFocusChanged().Insert(OnFocusChangedStatic);
		s_bHooked = true;
	}

	//------------------------------------------------------------------------------------------------
	protected static void OnFocusChangedStatic(WP_CameraComponent camera, bool focused)
	{
		Get().OnFocusChanged(camera, focused);
	}

	//------------------------------------------------------------------------------------------------
	//! The look on the main view right now, or null if the camera is not raised.
	static WP_PhotoLookParams GetOnScreen()
	{
		if (!s_Instance || !s_Instance.m_bRunning)
			return null;

		return s_Instance.m_OnScreen;
	}

	//------------------------------------------------------------------------------------------------
	WP_PhotoLook GetLook()
	{
		return m_Look;
	}

	//------------------------------------------------------------------------------------------------
	protected void OnFocusChanged(WP_CameraComponent camera, bool focused)
	{
		if (focused && WP_Settings.Get().m_bLookEnabled)
			Start(camera);
		else
			Stop();
	}

	//------------------------------------------------------------------------------------------------
	protected void Start(WP_CameraComponent camera)
	{
		m_Camera = camera;
		m_fLastUpdateMs = -1;

		// Start on the right exposure rather than easing in from somewhere else.
		m_fEvShift = WP_PhotoLookParams.ExposureShift(WP_Exposure.GetExposureError(camera));

		if (!m_bRunning)
		{
			m_bRunning = true;
			GetGame().GetCallqueue().CallLater(Update, 0, true);
		}

		Update();
	}

	//------------------------------------------------------------------------------------------------
	protected void Stop()
	{
		if (m_bRunning)
		{
			GetGame().GetCallqueue().Remove(Update);
			m_bRunning = false;
		}

		m_Camera = null;
		m_OnScreen = null;
		m_Look.Clear();
	}

	//------------------------------------------------------------------------------------------------
	protected void Update()
	{
		// Covers every way the camera can leave the eye without a "lowered" event (dropped, deleted, owner died).
		if (!m_Camera || !m_Camera.IsRaised() || !m_Camera.IsLocalPlayerCamera() || !WP_Settings.Get().m_bLookEnabled)
		{
			Stop();
			return;
		}

		BaseWorld world = GetGame().GetWorld();
		float now = world.GetWorldTime();
		float dt;
		if (m_fLastUpdateMs >= 0)
			dt = Math.Max(now - m_fLastUpdateMs, 0) / 1000;

		m_fLastUpdateMs = now;

		WP_Settings settings = WP_Settings.Get();

		// Focus is wherever the camera's lens is (WP_CameraComponent runs the autofocus).
		float focus = m_Camera.GetFocusDistance();
		if (focus < 0)
			focus = UNFOCUSED_DISTANCE;

		WP_PhotoLookParams look = WP_PhotoLookParams.FromCamera(m_Camera, focus);

		// Exposure eases quickly so stepping a stop doesn't flash.
		float evBlend = 1 - Math.Pow(2, -dt * settings.m_fLookExposureRate);
		m_fEvShift = Math.Lerp(m_fEvShift, look.m_fEvShift, evBlend);
		look.m_fEvShift = m_fEvShift;

		m_OnScreen = look;
		m_Look.Apply(world.GetCurrentCameraId(), look);
	}
}
