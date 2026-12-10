// War Photographer: the camera item (plan: WP_CameraComponent).
// Owned by: Camera.
//
// Built on the binoculars gadget so raising, the optic view and inventory handling come from the base game.
// The gadget "activate" input (fire while the gadget is in hand) is the shutter.
//
// Client: reads the rendered camera transform and FOV, packs a WP_ShutterRequest, sends it through the player
// controller (Network module). Also owns the hand-held state: mounted lens and lens changes, exposure mode and values,
// the film advance lever, and sway / suppression shake (WP_CameraShake).
//
// Controls while the camera is in hand (action names are attributes, so they can be rebound in the prefab):
//   fire (raised)               shutter
//   reload, tap                 work the film advance lever (needed after every shot)
//   reload, hold                change to the next carried lens (about 3 s, can't shoot meanwhile)
//   fire mode (raised)          pick which exposure value the up/down input changes: mode, shutter, aperture
//   zoom in / zoom out (raised) change that value
// All of these are single buttons on a gamepad.
// Server: owns the frame counter. The loaded roll is a plain counter for now; the Filing module replaces it with a
// WP_FilmRollComponent item that holds the unfiled records.

//! Invoker signatures for the UI module.
void WP_CameraFocusChanged(WP_CameraComponent camera, bool focused);
typedef func WP_CameraFocusChanged;

void WP_CameraEvent(WP_CameraComponent camera);
typedef func WP_CameraEvent;

[EntityEditorProps(category: "GameScripted/WarPhotographer", description: "War Photographer camera", color: "0 0 255 255")]
class WP_CameraComponentClass : SCR_BinocularsComponentClass
{
}

class WP_CameraComponent : SCR_BinocularsComponent
{
	[Attribute(defvalue: WP_ELens.STANDARD_50.ToString(), uiwidget: UIWidgets.ComboBox, desc: "Lens mounted at spawn", enums: ParamEnumArray.FromEnum(WP_ELens), category: "WarPhotographer")]
	protected WP_ELens m_eLens;

	[Attribute(desc: "Lenses this camera's owner carries, in swap order. Empty = all lenses (prototype). The Loadout module will fill this from lens items later.", uiwidget: UIWidgets.ComboBox, enums: ParamEnumArray.FromEnum(WP_ELens), category: "WarPhotographer")]
	protected ref array<WP_ELens> m_aCarriedLenses;

	[Attribute(defvalue: WP_EExposureMode.AUTO.ToString(), uiwidget: UIWidgets.ComboBox, desc: "Exposure mode at spawn", enums: ParamEnumArray.FromEnum(WP_EExposureMode), category: "WarPhotographer")]
	protected WP_EExposureMode m_eExposureMode;

	[Attribute(defvalue: "5.6", desc: "Aperture at spawn (f-number), used in Manual", params: "1.4 22 0.1", category: "WarPhotographer")]
	protected float m_fAperture;

	[Attribute(defvalue: "0.004", desc: "Shutter speed at spawn in seconds (0.004 = 1/250), used in Manual and Shutter priority", params: "0.0005 1 0.0001", category: "WarPhotographer")]
	protected float m_fShutterSpeed;

	[Attribute(defvalue: "400", desc: "Film speed of the loaded roll (100, 400 or 1600)", params: "100 1600 1", category: "WarPhotographer")]
	protected int m_iIso;

	[Attribute(defvalue: "50", desc: "Shutter lag in milliseconds", params: "0 500 1", category: "WarPhotographer")]
	protected int m_iShutterLagMs;

	[Attribute(defvalue: "CharacterReload", desc: "Input action: tap = film advance lever, hold = change lens", category: "WarPhotographer Input")]
	protected string m_sActionAdvance;

	[Attribute(defvalue: "CharacterFireMode", desc: "Input action (raised): select which exposure value to change", category: "WarPhotographer Input")]
	protected string m_sActionSelectSetting;

	[Attribute(defvalue: "WeaponOpticsZoomIn", desc: "Input action (raised): exposure value up", category: "WarPhotographer Input")]
	protected string m_sActionValueUp;

	[Attribute(defvalue: "WeaponOpticsZoomOut", desc: "Input action (raised): exposure value down", category: "WarPhotographer Input")]
	protected string m_sActionValueDown;

	//! Frames left on the loaded roll. Authoritative on the server only.
	protected int m_iFramesLeft = WP_Const.FRAMES_PER_ROLL;

	//! Client: a shutter press is waiting out the shutter lag.
	protected bool m_bShutterPending;

	//! Client: the film has been wound on and the shutter is cocked.
	protected bool m_bFilmAdvanced = true;
	protected bool m_bAdvancing;

	//! Client: a lens change is in progress, to this lens.
	protected bool m_bSwappingLens;
	protected WP_ELens m_eNextLens;

	//! Client: the advance input is held down and may turn into a lens change.
	protected bool m_bAdvanceHeld;

	//! Client: world time (ms) after which the raised camera can fire (slow-to-raise lenses).
	protected float m_fReadyTime;

	//! Client: exposure state (mode, selected value, stops).
	protected ref WP_ExposureState m_Exposure = new WP_ExposureState();

	//! Client: handling.
	protected ref WP_CameraShake m_Shake;
	protected float m_fSuppression;			//!< 0-1
	protected float m_fLastTickTime = -1;	//!< world time in ms
	protected vector m_vLastTickPos;
	protected float m_fLastValueInputTime;	//!< world time in ms, for repeat on held inputs
	protected bool m_bInputsHooked;
	protected bool m_bTicking;

	protected static ref ScriptInvokerBase<WP_CameraFocusChanged> s_OnFocusChanged;
	protected static ref ScriptInvokerBase<WP_CameraEvent> s_OnShutterFired;
	protected static ref ScriptInvokerBase<WP_CameraEvent> s_OnCameraStateChanged;

	protected static const float VALUE_REPEAT_MS = 180;
	protected static const float SUPPRESSION_POLL_WINDOW_MS = 250;

	//------------------------------------------------------------------------------------------------
	// Events for the UI module
	//------------------------------------------------------------------------------------------------
	//! Local player's camera raised to the eye (true) or lowered (false).
	static ScriptInvokerBase<WP_CameraFocusChanged> GetOnFocusChanged()
	{
		if (!s_OnFocusChanged)
			s_OnFocusChanged = new ScriptInvokerBase<WP_CameraFocusChanged>();

		return s_OnFocusChanged;
	}

	//------------------------------------------------------------------------------------------------
	//! Local player's shutter fired (right before the request goes to the server).
	static ScriptInvokerBase<WP_CameraEvent> GetOnShutterFired()
	{
		if (!s_OnShutterFired)
			s_OnShutterFired = new ScriptInvokerBase<WP_CameraEvent>();

		return s_OnShutterFired;
	}

	//------------------------------------------------------------------------------------------------
	//! Lens, lens change, exposure mode or values, selected value or film advance changed on the local player's camera.
	static ScriptInvokerBase<WP_CameraEvent> GetOnCameraStateChanged()
	{
		if (!s_OnCameraStateChanged)
			s_OnCameraStateChanged = new ScriptInvokerBase<WP_CameraEvent>();

		return s_OnCameraStateChanged;
	}

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);

		m_Exposure.SetFromValues(m_eExposureMode, m_fAperture, m_fShutterSpeed, m_iIso);
		if (!CanMountLens(m_eLens))
			m_eLens = GetCarriedLenses()[0];

		// Make sure the server starts recording events as soon as a camera exists in the world.
		if (Replication.IsServer() || !Replication.IsRunning())
			GetGame().GetCallqueue().CallLater(HookEventBuffer, 0);
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		StopTick();
		UnhookInputs();
		StopShake();
		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	protected void HookEventBuffer()
	{
		WP_EventBuffer.EnsureHooked();
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsLocalPlayerCamera()
	{
		return m_CharacterOwner && m_CharacterOwner == SCR_PlayerController.GetLocalControlledEntity();
	}

	//------------------------------------------------------------------------------------------------
	// Gadget state
	//------------------------------------------------------------------------------------------------
	override void ModeSwitch(EGadgetMode mode, IEntity charOwner)
	{
		super.ModeSwitch(mode, charOwner);

		if (mode == EGadgetMode.IN_HAND && charOwner && charOwner == SCR_PlayerController.GetLocalControlledEntity())
			HookInputs();
	}

	//------------------------------------------------------------------------------------------------
	override void ModeClear(EGadgetMode mode)
	{
		if (mode == EGadgetMode.IN_HAND)
		{
			UnhookInputs();
			CancelLensSwap();
			StopTick();
			StopShake();
		}

		super.ModeClear(mode);
	}

	//------------------------------------------------------------------------------------------------
	override void ToggleFocused(bool enable)
	{
		super.ToggleFocused(enable);

		if (!IsLocalPlayerCamera())
			return;

		if (enable)
		{
			ApplyLensFov();
			// The optic may reset its FOV once its activation animation finishes; set it again after that.
			GetGame().GetCallqueue().CallLater(ApplyLensFov, 300);
			m_fReadyTime = GetGame().GetWorld().GetWorldTime() + WP_LensData.GetRaiseDelay(m_eLens) * 1000;
			StartShake();
			StartTick();
			ShowStatusHint();
		}
		else
		{
			GetGame().GetCallqueue().Remove(ApplyLensFov);
			StopShake();
			StopTick();
		}

		GetOnFocusChanged().Invoke(this, enable);
	}

	//------------------------------------------------------------------------------------------------
	// Shutter
	//------------------------------------------------------------------------------------------------
	//! Gadget activate input = shutter. Only works while the camera is raised to the eye.
	override void ActivateAction()
	{
		if (!m_bFocused || m_bShutterPending)
			return;

		if (!IsLocalPlayerCamera())
			return;

		if (m_bSwappingLens)
		{
			ShowHint("Changing lens.", 1.5);
			return;
		}

		if (!m_bFilmAdvanced)
		{
			// Like a real SLR: the shutter release does nothing until the lever has wound the film on.
			if (!m_bAdvancing)
				ShowHint("Wind the film on first.", 1.5);
			return;
		}

		if (GetGame().GetWorld().GetWorldTime() < m_fReadyTime)
			return;

		m_bShutterPending = true;
		GetGame().GetCallqueue().CallLater(FireShutter, m_iShutterLagMs);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: capture what the player actually sees and send it to the server.
	protected void FireShutter()
	{
		m_bShutterPending = false;

		if (!m_bFocused || m_bSwappingLens || !m_bFilmAdvanced)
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
		request.m_fAspect = WP_LensData.FRAME_ASPECT;
		request.m_eLens = m_eLens;
		request.m_eExposureMode = GetExposureMode();
		request.m_fFocusDistance = MeasureFocusDistance(mat);
		request.m_fAperture = GetAperture();
		request.m_fShutterSpeed = GetShutterSpeed();
		request.m_iIso = GetIso();
		if (m_Shake)
			request.m_fCameraShake = m_Shake.GetAngularSpeed();

		WP_Log.Debug(string.Format("Shutter: pos %1 ang %2 vfov %3 focus %4 lens %5 %6 %7 shake %8 deg/s", request.m_vPosition, request.m_vAngles, request.m_fVerticalFov, request.m_fFocusDistance, WP_LensData.GetName(m_eLens), WP_Exposure.FormatShutter(request.m_fShutterSpeed), WP_Exposure.FormatAperture(request.m_fAperture), request.m_fCameraShake));

		// The shot is taken: the lever must be worked before the next one.
		m_bFilmAdvanced = false;

		GetOnShutterFired().Invoke(this);
		GetOnCameraStateChanged().Invoke(this);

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
	// Film advance lever
	//------------------------------------------------------------------------------------------------
	//! Client: one stroke of the advance lever. Winds the film on and cocks the shutter.
	void WorkAdvanceLever()
	{
		if (m_bFilmAdvanced || m_bAdvancing || m_bShutterPending)
			return;

		m_bAdvancing = true;
		int delayMs = WP_Settings.Get().m_fFilmAdvanceTime * 1000;
		GetGame().GetCallqueue().CallLater(FinishAdvance, delayMs);
	}

	//------------------------------------------------------------------------------------------------
	protected void FinishAdvance()
	{
		m_bAdvancing = false;
		m_bFilmAdvanced = true;
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	// Lenses
	//------------------------------------------------------------------------------------------------
	//! Lenses available to this camera, in swap order. Never empty.
	array<WP_ELens> GetCarriedLenses()
	{
		if (m_aCarriedLenses && !m_aCarriedLenses.IsEmpty())
			return m_aCarriedLenses;

		return WP_LensData.ALL_LENSES;
	}

	//------------------------------------------------------------------------------------------------
	//! Can this camera have this lens on? Server uses it to validate the lens a shutter request reports.
	bool CanMountLens(WP_ELens lens)
	{
		return GetCarriedLenses().Contains(lens);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: start changing to the next carried lens.
	void StartLensSwap()
	{
		if (m_bSwappingLens || m_bShutterPending)
			return;

		array<WP_ELens> lenses = GetCarriedLenses();
		if (lenses.Count() < 2)
		{
			ShowHint("No other lens to change to.", 2);
			return;
		}

		int index = lenses.Find(m_eLens);
		m_eNextLens = lenses[(index + 1) % lenses.Count()];
		m_bSwappingLens = true;

		float swapTime = WP_Settings.Get().m_fLensSwapTime;
		int delayMs = swapTime * 1000;
		GetGame().GetCallqueue().CallLater(FinishLensSwap, delayMs);
		ShowHint(string.Format("Changing to the %1 lens...", WP_LensData.GetName(m_eNextLens)), swapTime);
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	protected void FinishLensSwap()
	{
		if (!m_bSwappingLens)
			return;

		m_bSwappingLens = false;
		m_eLens = m_eNextLens;
		ApplyLensFov();

		// Heavier lens: start the raise delay over if already at the eye.
		if (m_bFocused)
			m_fReadyTime = GetGame().GetWorld().GetWorldTime() + WP_LensData.GetRaiseDelay(m_eLens) * 1000;

		ShowStatusHint();
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	protected void CancelLensSwap()
	{
		if (!m_bSwappingLens)
			return;

		GetGame().GetCallqueue().Remove(FinishLensSwap);
		m_bSwappingLens = false;
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	//! Match the optic's zoom to the mounted lens' field of view.
	protected void ApplyLensFov()
	{
		if (!m_Optic)
			return;

		m_Optic.SetFovZoomed(WP_LensData.GetVerticalFov(m_eLens));
	}

	//------------------------------------------------------------------------------------------------
	// Exposure
	//------------------------------------------------------------------------------------------------
	protected void SelectNextSetting()
	{
		m_Exposure.SelectNext();
		ShowStatusHint();
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	protected void StepSelectedSetting(int direction)
	{
		if (!m_Exposure.Step(direction, m_eLens))
			return;

		// A mode change can make the selected value read-only (e.g. Manual -> Auto).
		if (!m_Exposure.IsEditable(m_Exposure.m_eSelected))
			m_Exposure.m_eSelected = WP_EExposureSetting.MODE;

		ShowStatusHint();
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	// Input (local player only, while the camera is in hand)
	//------------------------------------------------------------------------------------------------
	protected void HookInputs()
	{
		if (m_bInputsHooked)
			return;

		InputManager input = GetGame().GetInputManager();
		if (!input)
			return;

		input.AddActionListener(m_sActionAdvance, EActionTrigger.DOWN, OnAdvanceDown);
		input.AddActionListener(m_sActionAdvance, EActionTrigger.UP, OnAdvanceUp);
		input.AddActionListener(m_sActionSelectSetting, EActionTrigger.DOWN, OnSelectSetting);
		input.AddActionListener(m_sActionValueUp, EActionTrigger.VALUE, OnValueUp);
		input.AddActionListener(m_sActionValueDown, EActionTrigger.VALUE, OnValueDown);
		m_bInputsHooked = true;
	}

	//------------------------------------------------------------------------------------------------
	protected void UnhookInputs()
	{
		if (!m_bInputsHooked)
			return;

		InputManager input = GetGame().GetInputManager();
		if (input)
		{
			input.RemoveActionListener(m_sActionAdvance, EActionTrigger.DOWN, OnAdvanceDown);
			input.RemoveActionListener(m_sActionAdvance, EActionTrigger.UP, OnAdvanceUp);
			input.RemoveActionListener(m_sActionSelectSetting, EActionTrigger.DOWN, OnSelectSetting);
			input.RemoveActionListener(m_sActionValueUp, EActionTrigger.VALUE, OnValueUp);
			input.RemoveActionListener(m_sActionValueDown, EActionTrigger.VALUE, OnValueDown);
		}

		GetGame().GetCallqueue().Remove(OnAdvanceHeld);
		m_bAdvanceHeld = false;
		m_bInputsHooked = false;
	}

	//------------------------------------------------------------------------------------------------
	protected void OnAdvanceDown(float value = 0.0, EActionTrigger reason = 0)
	{
		m_bAdvanceHeld = true;
		GetGame().GetCallqueue().Remove(OnAdvanceHeld);
		int holdMs = WP_Settings.Get().m_fLensSwapHoldTime * 1000;
		GetGame().GetCallqueue().CallLater(OnAdvanceHeld, holdMs);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnAdvanceUp(float value = 0.0, EActionTrigger reason = 0)
	{
		if (!m_bAdvanceHeld)
			return;

		// Released before the hold time: a tap, so work the lever.
		m_bAdvanceHeld = false;
		GetGame().GetCallqueue().Remove(OnAdvanceHeld);
		WorkAdvanceLever();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnAdvanceHeld()
	{
		if (!m_bAdvanceHeld)
			return;

		m_bAdvanceHeld = false;
		StartLensSwap();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnSelectSetting(float value = 0.0, EActionTrigger reason = 0)
	{
		if (m_bFocused)
			SelectNextSetting();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnValueUp(float value = 0.0, EActionTrigger reason = 0)
	{
		HandleValueInput(value, 1);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnValueDown(float value = 0.0, EActionTrigger reason = 0)
	{
		HandleValueInput(value, -1);
	}

	//------------------------------------------------------------------------------------------------
	//! Mouse wheel ticks and held gamepad buttons both arrive as values; step at most every VALUE_REPEAT_MS.
	protected void HandleValueInput(float value, int direction)
	{
		if (!m_bFocused || Math.AbsFloat(value) < 0.5)
			return;

		float now = GetGame().GetWorld().GetWorldTime();
		if (now - m_fLastValueInputTime < VALUE_REPEAT_MS)
			return;

		m_fLastValueInputTime = now;
		StepSelectedSetting(direction);
	}

	//------------------------------------------------------------------------------------------------
	// Handling: sway and suppression shake (local player only, while raised)
	//------------------------------------------------------------------------------------------------
	protected void StartShake()
	{
		if (!m_Shake)
			m_Shake = new WP_CameraShake();

		m_Shake.SetActive(true);
		UpdateShakeInputs(0);
		SCR_CameraShakeManagerComponent.AddCameraShake(m_Shake);
	}

	//------------------------------------------------------------------------------------------------
	protected void StopShake()
	{
		// An inactive shake reports not running, so the shake manager drops it.
		if (m_Shake)
			m_Shake.SetActive(false);
	}

	//------------------------------------------------------------------------------------------------
	protected void StartTick()
	{
		if (m_bTicking)
			return;

		m_fLastTickTime = -1;
		m_bTicking = true;
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void StopTick()
	{
		if (!m_bTicking)
			return;

		GetGame().GetCallqueue().Remove(Tick);
		m_bTicking = false;
	}

	//------------------------------------------------------------------------------------------------
	protected void Tick()
	{
		float now = GetGame().GetWorld().GetWorldTime();
		float timeSlice;
		if (m_fLastTickTime >= 0)
			timeSlice = (now - m_fLastTickTime) / 1000;

		m_fLastTickTime = now;
		UpdateSuppression(timeSlice);
		UpdateShakeInputs(timeSlice);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: add suppression to the local photographer's camera (0-1 scale). For other modules, e.g. a server
	//! near-miss notice sent through Network.
	static void AddLocalSuppression(float amount)
	{
		IEntity player = SCR_PlayerController.GetLocalControlledEntity();
		if (!player)
			return;

		SCR_GadgetManagerComponent gadgets = SCR_GadgetManagerComponent.GetGadgetManager(player);
		if (!gadgets)
			return;

		IEntity held = gadgets.GetHeldGadget();
		if (!held)
			return;

		WP_CameraComponent camera = WP_CameraComponent.Cast(held.FindComponent(WP_CameraComponent));
		if (camera)
			camera.m_fSuppression = Math.Clamp(camera.m_fSuppression + amount, 0, 1);
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateSuppression(float timeSlice)
	{
		WP_Settings settings = WP_Settings.Get();
		m_fSuppression = Math.Max(m_fSuppression - settings.m_fSuppressionDecay * timeSlice, 0);

		// Where this machine is the server (single player, listen host) the event buffer knows about incoming fire.
		// Dedicated-server clients get suppression through AddLocalSuppression once Network forwards it.
		if (Replication.IsRunning() && !Replication.IsServer())
			return;

		ChimeraCharacter character = ChimeraCharacter.Cast(m_CharacterOwner);
		if (!character || timeSlice <= 0)
			return;

		float now = GetGame().GetWorld().GetWorldTime();
		int events = WP_EventBuffer.Get().CountIncomingFire(character.EyePosition(), settings.m_fIncomingFireRadius, now - timeSlice * 1000);
		if (events > 0)
			m_fSuppression = Math.Clamp(m_fSuppression + events * settings.m_fSuppressionPerEvent, 0, 1);
	}

	//------------------------------------------------------------------------------------------------
	//! Sway from stance, fatigue, movement and lens; shake from suppression.
	protected void UpdateShakeInputs(float timeSlice)
	{
		if (!m_Shake || !m_CharacterOwner)
			return;

		WP_Settings settings = WP_Settings.Get();
		float sway = settings.m_fSwayAmplitude * WP_LensData.GetSwayFactor(m_eLens);

		CharacterControllerComponent controller = CharacterControllerComponent.Cast(m_CharacterOwner.FindComponent(CharacterControllerComponent));
		if (controller)
		{
			switch (controller.GetStance())
			{
				case ECharacterStance.CROUCH: sway *= settings.m_fSwayCrouchFactor; break;
				case ECharacterStance.PRONE: sway *= settings.m_fSwayProneFactor; break;
			}
		}

		CharacterStaminaComponent stamina = CharacterStaminaComponent.Cast(m_CharacterOwner.FindComponent(CharacterStaminaComponent));
		if (stamina)
			sway *= 1 + settings.m_fSwayFatigueFactor * (1 - Math.Clamp(stamina.GetStamina(), 0, 1));

		// Movement from position change, so it works whatever the character is doing.
		vector pos = m_CharacterOwner.GetOrigin();
		if (timeSlice > 0)
		{
			float speed = vector.Distance(pos, m_vLastTickPos) / timeSlice;
			if (speed < 15) // ignore teleports
				sway *= 1 + settings.m_fSwayMoveFactor * speed;
		}

		m_vLastTickPos = pos;

		m_Shake.SetAmplitudes(sway, settings.m_fSuppressionShake * m_fSuppression);
	}

	//------------------------------------------------------------------------------------------------
	// Hints (prototype readout until the UI module's viewfinder shows this)
	//------------------------------------------------------------------------------------------------
	protected void ShowHint(string text, float duration)
	{
		if (IsLocalPlayerCamera())
			SCR_HintManagerComponent.ShowCustomHint(text, "Camera", duration);
	}

	//------------------------------------------------------------------------------------------------
	protected void ShowStatusHint()
	{
		string selected = typename.EnumToString(WP_EExposureSetting, m_Exposure.m_eSelected);
		float meter = -m_Exposure.GetExposureError(m_eLens); // + = more light than needed
		string text = string.Format("%1 lens | %2\n%3  %4  ISO %5\nAdjusting: %6 | meter %7 EV",
			WP_LensData.GetName(m_eLens),
			WP_Exposure.FormatMode(GetExposureMode()),
			WP_Exposure.FormatShutter(GetShutterSpeed()),
			WP_Exposure.FormatAperture(GetAperture()),
			GetIso(),
			selected,
			meter.ToString(-1, 1));

		if (!m_bFilmAdvanced)
			text += "\nWind the film on.";

		ShowHint(text, 2.5);
	}

	//------------------------------------------------------------------------------------------------
	// Server-side roll handling (placeholder until the Filing module owns the loaded roll)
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
	// Getters (client values; on the server only the lens list and frame counter mean anything)
	//------------------------------------------------------------------------------------------------
	WP_ELens GetLens()
	{
		return m_eLens;
	}

	//------------------------------------------------------------------------------------------------
	WP_EExposureMode GetExposureMode()
	{
		return m_Exposure.m_eMode;
	}

	//------------------------------------------------------------------------------------------------
	//! Aperture in use (f-number), resolved for Auto and Shutter priority.
	float GetAperture()
	{
		return m_Exposure.GetAperture(m_eLens);
	}

	//------------------------------------------------------------------------------------------------
	//! Shutter speed in use (seconds), resolved for Auto.
	float GetShutterSpeed()
	{
		return m_Exposure.GetShutterSpeed(m_eLens);
	}

	//------------------------------------------------------------------------------------------------
	int GetIso()
	{
		return m_Exposure.m_iIso;
	}

	//------------------------------------------------------------------------------------------------
	//! Which exposure value the up/down input changes.
	WP_EExposureSetting GetSelectedSetting()
	{
		return m_Exposure.m_eSelected;
	}

	//------------------------------------------------------------------------------------------------
	//! False after a shot until the advance lever has been worked.
	bool IsFilmAdvanced()
	{
		return m_bFilmAdvanced;
	}

	//------------------------------------------------------------------------------------------------
	bool IsSwappingLens()
	{
		return m_bSwappingLens;
	}

	//------------------------------------------------------------------------------------------------
	//! Suppression on the local photographer, 0-1.
	float GetSuppression()
	{
		return m_fSuppression;
	}
}
