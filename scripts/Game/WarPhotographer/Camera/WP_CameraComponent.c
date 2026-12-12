// War Photographer: the camera item (plan: WP_CameraComponent).
// Owned by: Camera.
//
// The camera is a sidearm (the prefab is built on the vanilla pistol), so it is held in two hands and drawn,
// holstered and raised like a pistol: the base game does the animation, the sight picture and the slot handling.
// It never fires: its only fire mode has no rounds per minute and it takes no magazine. Drawn = held, aiming down
// sights = raised to the eye; WP_LensFOVInfo gives the sights the mounted lens's field of view.
//
// Client: reads the rendered camera transform and FOV, packs a WP_ShutterRequest, sends it through the player
// controller (Network module). Also owns the hand-held state: mounted lens and lens changes, exposure mode and values,
// the film advance lever, and sway / suppression shake (WP_CameraShake).
//
// Controls while the camera is in hand (docs/CAMERA.md has the table; WP_ actions are defined in
// Configs/System/chimeraInputCommon.conf and can be rebound in the game's control settings; the action names are
// attributes here, so a prefab can point at others):
//   right mouse / LT               raise to the eye (aim down sights)
//   left mouse / RT (raised)       shutter
//   R / X, tap                     work the film advance lever (needed after every shot); on an empty roll, change film
//   R / X, hold                    change film early, leaving a part-used roll to file (about 4 s, can't shoot)
//   V / d-pad right                exposure mode: Auto -> Aperture priority -> Shutter priority -> Manual -> Auto
//   N / d-pad left, tap            pick which value the wheel changes (only Manual has two: shutter or aperture)
//   H, or N / d-pad left held      change to the next carried lens (about 3 s, can't shoot meanwhile)
//   mouse wheel / d-pad up, down   change the selected value (raised)
//   middle mouse / R3, hold        autofocus on the centre of the frame; let go and the focus stays there, so you can
//   (raised)                       focus on a subject and then reframe (WP_CameraFocus)
//
// The film in the camera is a WP_FilmRollComponent item in the photographer's inventory, marked loaded by the Filing
// module (WP_FilmRollComponent.FindLoadedRoll). The first shot loads a spare on its own (the camera comes loaded);
// after that, a reload asks the server to load the next fresh roll (WP_PhotoStore.LoadFreshRoll), and the exposed one
// stays in the inventory to file.
// All of these are single buttons on a gamepad.
// Server: owns the frame counter. The loaded roll is a plain counter for now; the Filing module replaces it with a
// WP_FilmRollComponent item that holds the unfiled records.

//! Invoker signatures for the UI module.
void WP_CameraFocusChanged(WP_CameraComponent camera, bool focused);
typedef func WP_CameraFocusChanged;

void WP_CameraEvent(WP_CameraComponent camera);
typedef func WP_CameraEvent;

[EntityEditorProps(category: "GameScripted/WarPhotographer", description: "War Photographer camera", color: "0 0 255 255")]
class WP_CameraComponentClass : ScriptComponentClass
{
}

class WP_CameraComponent : ScriptComponent
{
	[Attribute(defvalue: WP_ELens.STANDARD_50.ToString(), uiwidget: UIWidgets.ComboBox, desc: "Lens mounted at spawn", enums: ParamEnumArray.FromEnum(WP_ELens), category: "WarPhotographer")]
	protected WP_ELens m_eLens;
	protected AttachmentSlotComponent m_LensSlot;
	protected IEntity m_LastMountedLens;


	[Attribute(defvalue: WP_EExposureMode.AUTO.ToString(), uiwidget: UIWidgets.ComboBox, desc: "Exposure mode at spawn", enums: ParamEnumArray.FromEnum(WP_EExposureMode), category: "WarPhotographer")]
	protected WP_EExposureMode m_eExposureMode;

	[Attribute(defvalue: "5.6", desc: "Aperture at spawn (f-number), used in Manual and Aperture priority", params: "1.4 22 0.1", category: "WarPhotographer")]
	protected float m_fAperture;

	[Attribute(defvalue: "0.004", desc: "Shutter speed at spawn in seconds (0.004 = 1/250), used in Manual and Shutter priority", params: "0.0005 1 0.0001", category: "WarPhotographer")]
	protected float m_fShutterSpeed;

	[Attribute(defvalue: "400", desc: "Film speed of the loaded roll (100, 400 or 1600)", params: "100 1600 1", category: "WarPhotographer")]
	protected int m_iIso;

	[Attribute(defvalue: "50", desc: "Shutter lag in milliseconds", params: "0 500 1", category: "WarPhotographer")]
	protected int m_iShutterLagMs;

	[Attribute(defvalue: "WP_CameraAdvance", desc: "Input action: tap = film advance lever (or change film on an empty roll), hold = change film early. Its own action (R) because the game's CharacterReload only reports the press on release, so a hold never registered", category: "WarPhotographer Input")]
	protected string m_sActionAdvance;

	[Attribute(defvalue: "WP_CameraSetting", desc: "Input action: tap = select which exposure value the adjust input changes, hold = change lens", category: "WarPhotographer Input")]
	protected string m_sActionSelectSetting;

	[Attribute(defvalue: "WP_CameraMode", desc: "Input action: next exposure mode (Auto, Aperture priority, Shutter priority, Manual)", category: "WarPhotographer Input")]
	protected string m_sActionMode;

	[Attribute(defvalue: "WP_CameraLens", desc: "Input action: change to the next carried lens", category: "WarPhotographer Input")]
	protected string m_sActionLens;

	[Attribute(defvalue: "WP_CameraRaisedContext", desc: "Input context the camera activates every frame while raised; holds the adjust actions so the wheel changes exposure instead of movement speed", category: "WarPhotographer Input")]
	protected string m_sAdjustContext;

	[Attribute(defvalue: "WP_CameraAdjustUp", desc: "Input action (raised): selected exposure value up, one step per press (gamepad d-pad up)", category: "WarPhotographer Input")]
	protected string m_sActionValueUp;

	[Attribute(defvalue: "WP_CameraAdjustDown", desc: "Input action (raised): selected exposure value down, one step per press (gamepad d-pad down)", category: "WarPhotographer Input")]
	protected string m_sActionValueDown;

	[Attribute(defvalue: "WP_CameraWheelUp", desc: "Input action (raised), polled every frame: mouse wheel up, one step per notch", category: "WarPhotographer Input")]
	protected string m_sActionWheelUp;

	[Attribute(defvalue: "WP_CameraWheelDown", desc: "Input action (raised), polled every frame: mouse wheel down, one step per notch", category: "WarPhotographer Input")]
	protected string m_sActionWheelDown;

	[Attribute(defvalue: "CharacterFire", desc: "Input action (raised): shutter release", category: "WarPhotographer Input")]
	protected string m_sActionShutter;

	[Attribute(defvalue: "WP_CameraFocus", desc: "Input action (raised): hold to autofocus on the centre of the frame; let go to keep that focus", category: "WarPhotographer Input")]
	protected string m_sActionFocus;

	[Attribute(defvalue: "WP_CameraOrientation", desc: "Input action (raised): turn the camera on its side (2:3 portrait frame) or back level (3:2)", category: "WarPhotographer Input")]
	protected string m_sActionOrientation;

	//! Whoever carries the camera (updated every frame), and whether it is drawn and raised.
	protected IEntity m_CharacterOwner;
	protected bool m_bHeld;
	bool m_bFocused;

	//! Client: a film change is in progress.
	protected bool m_bChangingRoll;

	//! Client: a shutter press is waiting out the shutter lag.
	protected bool m_bShutterPending;

	//! Client: the film has been wound on and the shutter is cocked.
	protected bool m_bFilmAdvanced = true;
	protected bool m_bAdvancing;

	//! Client: a lens change is in progress, to this lens.
	protected bool m_bSwappingLens;
	protected WP_ELens m_eNextLens;

	//! Client: an input is held down and may turn into its hold action.
	protected bool m_bAdvanceHeld;
	protected ref WP_AdvanceLever m_AdvanceLever;
	protected ref WP_CameraParts m_Parts;
	protected float m_fLastAdvanceMs = -10000;
	protected bool m_bSelectHeld;

	//! Client: world time (ms) after which the raised camera can fire (slow-to-raise lenses).
	protected float m_fReadyTime;

	//! Client: where the lens is focused (metres, -1 = not yet), where autofocus is heading, and the focus button.
	protected float m_fFocusDistance = -1;
	protected float m_fFocusTarget = -1;
	protected float m_fNextFocusTraceMs;
	protected bool m_bFocusHeld;

	//! Client: the camera is turned on its side, so the frame is 2:3 instead of 3:2.
	protected bool m_bPortrait;

	//! Client: the character or vehicle autofocus locked on to; focus follows it while it stays locked.
	protected IEntity m_FocusSubject;

	//! Client: mouse wheel edge detection. A direction is armed once its value has dropped back to (near) zero.
	protected bool m_bWheelUpArmed = true;
	protected bool m_bWheelDownArmed = true;
	protected static const float WHEEL_STEP_THRESHOLD = 0.5;
	protected static const float WHEEL_REARM_THRESHOLD = 0.2;

	//! Client: exposure state (mode, selected value, stops).
	protected ref WP_ExposureState m_Exposure = new WP_ExposureState();

	//! Client: handling.
	protected ref WP_CameraShake m_Shake;
	protected float m_fSuppression;			//!< 0-1
	protected float m_fLastTickTime = -1;	//!< world time in ms
	protected vector m_vLastTickPos;
	protected bool m_bInputsHooked;
	protected bool m_bTicking;

	protected static ref ScriptInvokerBase<WP_CameraFocusChanged> s_OnFocusChanged;
	protected static ref ScriptInvokerBase<WP_CameraEvent> s_OnShutterFired;
	protected static ref ScriptInvokerBase<WP_CameraEvent> s_OnCameraStateChanged;

	protected static const float FOCUS_TRACE_INTERVAL_MS = 100;
	//! Focus counts as locked within this many stops (log2 of the distance ratio) of the target.
	protected static const float FOCUS_LOCK_TOLERANCE = 0.1;
	protected static const float SUPPRESSION_POLL_WINDOW_MS = 250;
	//! Sound events in Sounds/WarPhotographer/Camera/WP_Camera_KE100.acp, played on the prefab's WeaponSoundComponent.
	protected static const string SOUND_SHUTTER = "SOUND_WP_SHUTTER";
	protected static const string SOUND_WIND = "SOUND_WP_WIND";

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
	//! Lens, lens change, exposure mode or values, selected value, orientation or film advance changed on the local player's camera.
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
		SetEventMask(owner, EntityEvent.FRAME);

		m_Exposure.SetFromValues(m_eExposureMode, m_fAperture, m_fShutterSpeed, m_iIso);
		// Make sure the server starts recording events as soon as a camera exists in the world.
		if (Replication.IsServer() || !Replication.IsRunning())
			GetGame().GetCallqueue().CallLater(HookEventBuffer, 0);

		// Clients: exposure, depth of field, blur and grain on the view while raised (does nothing on a dedicated server).
		WP_PhotoLookDriver.EnsureHooked();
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
	bool IsLocalPlayerCamera()
	{
		return m_CharacterOwner && m_CharacterOwner == SCR_PlayerController.GetLocalControlledEntity();
	}

	//------------------------------------------------------------------------------------------------
	// Hand state: drawn = held, aiming down sights = raised to the eye
	//------------------------------------------------------------------------------------------------
	override void EOnFrame(IEntity owner, float timeSlice)
	{
		SyncMountedLens();
		GetParts().Update(m_eLens, GetMountedLensEntity());

		IEntity character = GetCarrier();
		m_CharacterOwner = character;

		bool held;
		bool raised;
		if (character)
		{
			CharacterControllerComponent controller = CharacterControllerComponent.Cast(character.FindComponent(CharacterControllerComponent));
			if (controller)
			{
				BaseWeaponManagerComponent weapons = controller.GetWeaponManagerComponent();
				if (weapons && weapons.GetCurrentWeapon() && weapons.GetCurrentWeapon().GetOwner() == owner)
				{
					held = true;
					raised = controller.IsWeaponADS();
				}
			}
		}

		if (character)
		{
			CharacterControllerComponent carryController = CharacterControllerComponent.Cast(character.FindComponent(CharacterControllerComponent));
			if (carryController)
				UpdateCarry(carryController, held, raised);
		}

		if (held != m_bHeld)
			OnHeldChanged(held);

		if (raised != m_bFocused)
			OnRaisedChanged(raised);

		// While at the eye, turn on the camera's own input context (Configs/System/chimeraInputCommon.conf). It sits
		// above the movement context, so the wheel adjusts exposure instead of movement speed. Contexts have to be
		// asked for every frame.
		if (m_bFocused && m_bInputsHooked && !m_sAdjustContext.IsEmpty())
		{
			InputManager input = GetGame().GetInputManager();
			if (input)
			{
				input.ActivateContext(m_sAdjustContext);
				PollWheel(input);
			}
		}
		else
		{
			m_bWheelUpArmed = true;
			m_bWheelDownArmed = true;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! True while the camera is drawn (in the hands).
	bool IsHeld()
	{
		return m_bHeld;
	}

	//------------------------------------------------------------------------------------------------
	protected void OnHeldChanged(bool held)
	{
		m_bHeld = held;
		if (held)
		{
			if (IsLocalPlayerCamera())
				HookInputs();

			return;
		}

		if (m_bFocused)
			OnRaisedChanged(false);

		UnhookInputs();
		CancelLensSwap();
		CancelRollChange();
		StopTick();
		StopShake();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnRaisedChanged(bool enable)
	{
		m_bFocused = enable;
		if (!IsLocalPlayerCamera())
			return;

		if (enable)
		{
			m_fReadyTime = GetGame().GetWorld().GetWorldTime() + WP_LensData.GetRaiseDelay(m_eLens) * 1000;
			StartShake();
			StartTick();
		}
		else
		{
			StopShake();
			StopTick();
			m_FocusSubject = null;
		}

		GetOnFocusChanged().Invoke(this, enable);
	}

	//------------------------------------------------------------------------------------------------
	// Shutter
	//------------------------------------------------------------------------------------------------
	//------------------------------------------------------------------------------------------------
	//! True while the camera is up at the eye.
	bool IsRaised()
	{
		return m_bFocused;
	}

	//------------------------------------------------------------------------------------------------
	//! Shutter release (fire input while raised).
	void PressShutter()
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

		if (m_bChangingRoll)
		{
			ShowHint("Changing film.", 1.5);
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
		// No shutter clip: a gesture takes the player out of the viewfinder, and the finger press is all it would show.
		GetGame().GetCallqueue().CallLater(FireShutter, m_iShutterLagMs);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: capture what the player actually sees and send it to the server.
	protected void FireShutter()
	{
		m_bShutterPending = false;

		if (!m_bFocused || m_bSwappingLens || m_bChangingRoll || !m_bFilmAdvanced)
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
		request.m_fAspect = WP_LensData.GetFrameAspect(m_bPortrait);
		request.m_bPortrait = m_bPortrait;
		request.m_eLens = m_eLens;
		request.m_eExposureMode = GetExposureMode();
		// The lens stays where it was focused (focus, then reframe); a camera never focused yet measures now.
		request.m_fFocusDistance = m_fFocusDistance;
		if (request.m_fFocusDistance < 0)
			request.m_fFocusDistance = MeasureFocusDistance(mat, camera.GetVerticalFOV());
		request.m_fAperture = GetAperture();
		request.m_fShutterSpeed = GetShutterSpeed();
		request.m_iIso = GetIso();
		if (m_Shake)
			request.m_fCameraShake = m_Shake.GetAngularSpeed();

		WP_Log.Debug(string.Format("Shutter: pos %1 ang %2 vfov %3 focus %4 lens %5 %6 %7 shake %8 deg/s", request.m_vPosition, request.m_vAngles, request.m_fVerticalFov, request.m_fFocusDistance, WP_LensData.GetName(m_eLens), WP_Exposure.FormatShutter(request.m_fShutterSpeed), WP_Exposure.FormatAperture(request.m_fAperture), request.m_fCameraShake));

		// The shot is taken: the lever must be worked before the next one.
		m_bFilmAdvanced = false;

		PlayCameraSound(SOUND_SHUTTER);
		GetOnShutterFired().Invoke(this);
		GetOnCameraStateChanged().Invoke(this);

		// The real image, taken this frame on this machine (Capture). Optional: the shot scores either way.
		int shotId = WP_CaptureService.Get().Capture(request.m_bPortrait);
		if (shotId > 0)
			request.m_iClientShotId = shotId;

		controller.WP_SendShutter(request);
	}

	//------------------------------------------------------------------------------------------------
	// Autofocus
	//------------------------------------------------------------------------------------------------
	//! Distance to the nearest thing in the focus area of the view (WP_Autofocus).
	protected float MeasureFocusDistance(vector mat[4], float verticalFov)
	{
		array<IEntity> exclude = {GetOwner()};
		if (m_CharacterOwner)
			exclude.Insert(m_CharacterOwner);

		return WP_Autofocus.Measure(mat, verticalFov, exclude);
	}

	//------------------------------------------------------------------------------------------------
	//! Does autofocus keep a lock on a subject right now? While the focus button is held, or always with
	//! m_bAutofocusNeedsButton off. Letting go of the button keeps the focus distance but drops the subject.
	protected bool IsTrackingSubject()
	{
		return m_bFocused && (m_bFocusHeld || !WP_Settings.Get().m_bAutofocusNeedsButton);
	}

	//------------------------------------------------------------------------------------------------
	//! The character or vehicle autofocus is locked on to, or null. Locked when the focus area finds one; dropped when
	//! the focus button is let go, the camera comes down, or the subject dies, is deleted or leaves the frame.
	IEntity GetFocusSubject()
	{
		return m_FocusSubject;
	}

	//------------------------------------------------------------------------------------------------
	//! World point to focus on and draw the brackets at for the locked subject (chest, or vehicle centre).
	//! Only meaningful while GetFocusSubject() is not null.
	vector GetFocusSubjectPoint()
	{
		if (!m_FocusSubject)
			return vector.Zero;

		return WP_Autofocus.GetSubjectPoint(m_FocusSubject);
	}

	//------------------------------------------------------------------------------------------------
	//! Is autofocus driving the lens right now? While the focus button is held, always on with
	//! m_bAutofocusNeedsButton off, and once on a camera that has never been focused.
	bool IsAutofocusing()
	{
		if (!m_bFocused)
			return false;

		return m_bFocusHeld || !WP_Settings.Get().m_bAutofocusNeedsButton || m_fFocusDistance < 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Autofocus has arrived at what is in the focus area (the viewfinder brackets go green).
	bool IsFocusLocked()
	{
		if (!IsAutofocusing() || m_fFocusDistance < 0 || m_fFocusTarget < 0)
			return false;

		float ratio = Math.Max(m_fFocusDistance, 0.1) / Math.Max(m_fFocusTarget, 0.1);
		return Math.AbsFloat(Math.Log2(ratio)) < FOCUS_LOCK_TOLERANCE;
	}

	//------------------------------------------------------------------------------------------------
	//! Where the lens is focused, in metres; -1 if it has never been focused.
	float GetFocusDistance()
	{
		return m_fFocusDistance;
	}

	//------------------------------------------------------------------------------------------------
	//! Press or release the focus button. The input does this; the self-test calls it directly.
	void SetFocusButton(bool held)
	{
		m_bFocusHeld = held;
		m_fNextFocusTraceMs = 0;
		if (held)
			return;

		// Let go: the lens stays exactly where it is. Nothing moves it until autofocus runs again.
		m_FocusSubject = null;
		if (m_fFocusDistance >= 0)
			m_fFocusTarget = m_fFocusDistance;
	}

	//------------------------------------------------------------------------------------------------
	//! Is the focus button held (by the player, or by the self-test)?
	bool IsFocusButtonHeld()
	{
		return m_bFocusHeld;
	}

	//------------------------------------------------------------------------------------------------
	//! Client, every frame while raised: trace the focus area every FOCUS_TRACE_INTERVAL_MS and ease the lens there
	//! in distance ratio (log space), so near and far moves take the same time, like a focus motor.
	protected void UpdateAutofocus(float timeSlice)
	{
		if (!IsAutofocusing())
			return;

		float now = GetGame().GetWorld().GetWorldTime();
		if (now >= m_fNextFocusTraceMs || m_fFocusTarget < 0)
		{
			CameraBase view = GetGame().GetCameraManager().CurrentCamera();
			if (!view)
				return;

			vector mat[4];
			view.GetWorldCameraTransform(mat);
			float verticalFov = view.GetVerticalFOV();
			m_fFocusTarget = UpdateFocusTarget(mat, verticalFov);
			m_fNextFocusTraceMs = now + FOCUS_TRACE_INTERVAL_MS;
		}

		if (m_fFocusDistance < 0)
		{
			m_fFocusDistance = m_fFocusTarget;
			return;
		}

		float blend = 1 - Math.Pow(2, -timeSlice * WP_Settings.Get().m_fAutofocusRate);
		float logFocus = Math.Lerp(Math.Log2(Math.Max(m_fFocusDistance, 0.1)), Math.Log2(Math.Max(m_fFocusTarget, 0.1)), blend);
		m_fFocusDistance = Math.Pow(2, logFocus);
	}

	//------------------------------------------------------------------------------------------------
	//! Where autofocus should head: the locked subject while there is one and it is still in the frame, otherwise the
	//! focus area (which locks on to a new subject if it finds one).
	protected float UpdateFocusTarget(vector mat[4], float verticalFov)
	{
		bool tracking = IsTrackingSubject();
		if (!tracking)
			m_FocusSubject = null;

		if (m_FocusSubject)
		{
			if (!WP_Autofocus.IsSubjectAlive(m_FocusSubject))
			{
				m_FocusSubject = null;
			}
			else
			{
				vector point = WP_Autofocus.GetSubjectPoint(m_FocusSubject);
				if (WP_Autofocus.IsInFrame(mat, verticalFov, point, WP_LensData.GetFrameAspect(m_bPortrait)))
					return Math.Clamp(vector.Distance(mat[3], point), WP_Autofocus.MIN_DISTANCE, WP_Autofocus.RANGE);

				m_FocusSubject = null;
			}
		}

		array<IEntity> exclude = {GetOwner()};
		if (m_CharacterOwner)
			exclude.Insert(m_CharacterOwner);

		IEntity subject;
		float distance = WP_Autofocus.MeasureWithSubject(mat, verticalFov, exclude, subject);
		if (tracking && subject && WP_Autofocus.IsSubjectAlive(subject))
			m_FocusSubject = subject;

		return distance;
	}

	//------------------------------------------------------------------------------------------------
	// Hand actions (KE-100 animations)
	//------------------------------------------------------------------------------------------------
	// The action clips sit in the camera's player anim set (WP_Camera_Player.asi) on the vanilla commanding-gesture
	// lines, per stance (Erc/Cro/Pne, Ras and Low): Halt = shutter, MoveOut = wind, Move = film out, Mount = film in,
	// Mount2 = lens change. The character graph plays them over everything (raised or not) on CMD_Gestures 2..6.
	// Gesture 2 (Halt) is the lowered carry hold, arms only (WP_KE100_<Stance>_carryArms), kept playing while the camera
	// is out and not at the eye so walking and running keep the camera at the chest. The shutter has no clip.
	protected static const int ACTION_CARRY = 2;
	protected static const bool CARRY_GESTURE = false;
	protected static const int ACTION_WIND = 3;
	protected static const int ACTION_FILM_OUT = 4;
	protected static const int ACTION_FILM_IN = 5;
	protected static const int ACTION_LENS = 6;
	// Clip lengths at 30 fps (tools/anim/ke100/actions): shutter 15, wind 25, film out 101, film in 127, lens 113 frames.
	protected static const int ACTION_WIND_MS = 833;
	protected static const int ACTION_FILM_OUT_MS = 3367;
	protected static const int ACTION_FILM_IN_MS = 4233;
	protected static const int ACTION_LENS_MS = 3767;
	protected TAnimGraphCommand m_iGestureCommand = -1;
	protected bool m_bCarrying;
	protected float m_fCarryRetryMs;
	protected float m_fCarryHoldOffMs;
	protected bool m_bCarryLogPlaying;

	//------------------------------------------------------------------------------------------------
	//! Play one of the hand actions on the character holding the camera.
	protected void PlayAction(int action, int durationMs)
	{
		if (!m_CharacterOwner)
			return;

		CharacterControllerComponent controller = CharacterControllerComponent.Cast(m_CharacterOwner.FindComponent(CharacterControllerComponent));
		if (!controller)
			return;

		if (controller.TryStartCharacterGesture(action, durationMs))
		{
			Print(string.Format("[WarPhotographer] Action %1 started as a character gesture", action), LogLevel.NORMAL);
			return;
		}

		// The gesture API refuses some states (it is meant for the commanding menu): drive the graph directly.
		CharacterAnimationComponent anim = controller.GetAnimationComponent();
		if (!anim)
			return;

		if (m_iGestureCommand == -1)
			m_iGestureCommand = anim.BindCommand("CMD_Gestures");

		anim.CallCommand(m_iGestureCommand, action, 0.0);
		Print(string.Format("[WarPhotographer] Action %1 sent to the anim graph (gesture refused)", action), LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	//! Keep the lowered carry hold playing over locomotion while the camera is held and not raised (local player).
	protected void UpdateCarry(CharacterControllerComponent controller, bool held, bool raised)
	{
		// Off: the game refuses this gesture almost every time while a weapon is ready (tested 2026-12-11). The carry
		// hold is in the locomotion lines instead.
		if (!CARRY_GESTURE)
			return;

		float now = GetGame().GetWorld().GetWorldTime();
		bool want = held && !raised && IsLocalPlayerCamera();

		// Like the vanilla loiter: aiming, raising or firing cancels the gesture so the camera can come up.
		InputManager input = GetGame().GetInputManager();
		if (want && input && (input.GetActionValue("CharacterWeaponADS") || input.GetActionValue("CharacterRaiseWeapon") || input.GetActionValue("CharacterFire")))
		{
			m_fCarryHoldOffMs = now + 600;
		}

		if (now < m_fCarryHoldOffMs)
			want = false;

		if (!want)
		{
			if (m_bCarrying)
			{
				m_bCarrying = false;
				if (controller.IsPlayingGesture())
					controller.StopCharacterGesture();
			}
			return;
		}

		// Another gesture (one of the hand actions) is playing: let it finish, then take over again.
		bool playing = controller.IsPlayingGesture();
		if (playing != m_bCarryLogPlaying)
		{
			m_bCarryLogPlaying = playing;
			Print(string.Format("[WarPhotographer] Gesture playing: %1", playing), LogLevel.NORMAL);
		}

		if (playing || now < m_fCarryRetryMs)
			return;

		m_fCarryRetryMs = now + 500;
		m_bCarrying = controller.TryStartCharacterGesture(ACTION_CARRY, 0);
		Print(string.Format("[WarPhotographer] Carry gesture start: %1 (can use item %2)", m_bCarrying, controller.CanUseItem()), LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	protected void PlayFilmIn()
	{
		if (!m_bChangingRoll)
			return;

		PlayAction(ACTION_FILM_IN, ACTION_FILM_IN_MS);
		GetParts().Play(WP_ECameraPartsAction.FILM_IN);
	}

	//------------------------------------------------------------------------------------------------
	// Film advance lever
	//------------------------------------------------------------------------------------------------
	//! Client: one stroke of the advance lever. Winds the film on and cocks the shutter.
	void WorkAdvanceLever()
	{
		if (m_bFilmAdvanced || m_bAdvancing || m_bShutterPending || m_bChangingRoll)
			return;

		m_bAdvancing = true;
		m_fLastAdvanceMs = GetGame().GetWorld().GetWorldTime();
		PlayAction(ACTION_WIND, ACTION_WIND_MS);
		GetAdvanceLever().Play(WP_Settings.Get().m_fFilmAdvanceTime);
		PlayCameraSound(SOUND_WIND);
		int delayMs = WP_Settings.Get().m_fFilmAdvanceTime * 1000;
		GetGame().GetCallqueue().CallLater(FinishAdvance, delayMs);
	}

	//------------------------------------------------------------------------------------------------
	//! The lever on the model, created on first use (the model's bones are ready by then).
	WP_AdvanceLever GetAdvanceLever()
	{
		if (!m_AdvanceLever)
			m_AdvanceLever = new WP_AdvanceLever(GetOwner());

		return m_AdvanceLever;
	}

	//------------------------------------------------------------------------------------------------
	//! Client: plays one of the camera's sounds at the camera. Only this machine hears it for now; other players would
	//! need it sent over the network.
	protected void PlayCameraSound(string eventName)
	{
		if (!WP_Settings.Get().m_bCameraSounds)
			return;

		SoundComponent sound = SoundComponent.Cast(GetOwner().FindComponent(SoundComponent));
		if (sound)
			sound.SoundEvent(eventName);
	}

	//------------------------------------------------------------------------------------------------
	//! Lens model, back door, rewind knob and film cassette on the model, created on first use.
	WP_CameraParts GetParts()
	{
		if (!m_Parts)
			m_Parts = new WP_CameraParts(GetOwner());

		return m_Parts;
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
	//! The lens on the camera plus the spare lens items its carrier has, in swap order (wide to long).
	array<WP_ELens> GetCarriedLenses()
	{
		array<WP_LensItemComponent> spares = {};
		WP_LensItemComponent.FindCarriedBy(GetCarrier(), spares);

		array<WP_ELens> lenses = {};
		foreach (WP_ELens lens : WP_LensData.ALL_LENSES)
		{
			bool carried = lens == m_eLens;
			foreach (WP_LensItemComponent spare : spares)
			{
				if (spare.GetLens() == lens)
					carried = true;
			}

			if (carried)
				lenses.Insert(lens);
		}

		return lenses;
	}

	//------------------------------------------------------------------------------------------------
	//! The camera's lens mount (an attachment slot, like a rifle's optics rail), or null.
	AttachmentSlotComponent GetLensSlot()
	{
		if (m_LensSlot)
			return m_LensSlot;

		BaseWeaponComponent weapon = BaseWeaponComponent.Cast(GetOwner().FindComponent(BaseWeaponComponent));
		if (!weapon)
			return null;

		array<AttachmentSlotComponent> slots = {};
		weapon.GetAttachments(slots);
		foreach (AttachmentSlotComponent slot : slots)
		{
			if (WP_AttachmentLensMount.Cast(slot.GetAttachmentSlotType()))
			{
				m_LensSlot = slot;
				break;
			}
		}

		return m_LensSlot;
	}

	//------------------------------------------------------------------------------------------------
	//! The lens item on the camera, or null.
	IEntity GetMountedLensEntity()
	{
		AttachmentSlotComponent slot = GetLensSlot();
		if (!slot)
			return null;

		return slot.GetAttachedEntity();
	}

	//------------------------------------------------------------------------------------------------
	//! When the item in the lens mount changes (spawned with the camera, swapped on the server, moved in the
	//! inventory screen), take the lens from it. Not mid swap: the client sets the new lens before the server moves
	//! the items.
	protected void SyncMountedLens()
	{
		IEntity mounted = GetMountedLensEntity();
		if (mounted == m_LastMountedLens || m_bSwappingLens)
			return;

		m_LastMountedLens = mounted;
		WP_LensItemComponent lens = WP_LensItemComponent.FromEntity(mounted);
		string mountedName = "none";
		if (lens)
			mountedName = WP_LensData.GetName(lens.GetLens());
		WP_Log.Debug(string.Format("Lens mount: %1 (slot %2)", mountedName, GetLensSlot() != null));
		if (!lens || lens.GetLens() == m_eLens)
			return;

		m_eLens = lens.GetLens();
		ApplyLensFov();
		GetOnCameraStateChanged().Invoke(this);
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
		if (m_bSwappingLens || m_bChangingRoll || m_bShutterPending)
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
		PlayAction(ACTION_LENS, ACTION_LENS_MS);
		GetParts().Play(WP_ECameraPartsAction.LENS, m_eNextLens);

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
		WP_ELens oldLens = m_eLens;
		m_eLens = m_eNextLens;
		ApplyLensFov();

		// swap the items: the new lens leaves the inventory, the old one goes in
		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		RplComponent rpl = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (controller && rpl)
			controller.WP_SendSwapLens(Replication.FindItemId(rpl), oldLens, m_eLens);

		// Heavier lens: start the raise delay over if already at the eye.
		if (m_bFocused)
			m_fReadyTime = GetGame().GetWorld().GetWorldTime() + WP_LensData.GetRaiseDelay(m_eLens) * 1000;

		ShowHint(string.Format("%1 lens on.", WP_LensData.GetName(m_eLens)), 1.5);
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
		// Nothing to push: WP_LensFOVInfo reads the mounted lens every frame while the sights are up.
	}

	//------------------------------------------------------------------------------------------------
	//! Vertical field of view of the mounted lens as the camera is held, in degrees, for WP_LensFOVInfo. Taller in
	//! portrait, so the frame's long side keeps the lens's full angle.
	float GetLensFov()
	{
		return WP_LensData.GetFrameVerticalFov(m_eLens, m_bPortrait);
	}

	//------------------------------------------------------------------------------------------------
	// Orientation
	//------------------------------------------------------------------------------------------------
	//! Is the camera turned on its side? The viewfinder masks to a 2:3 frame and the shutter request says so.
	bool IsPortrait()
	{
		return m_bPortrait;
	}

	//------------------------------------------------------------------------------------------------
	//! Client: turn the camera on its side, or back level. The field of view follows at once (WP_LensFOVInfo reads
	//! GetLensFov every frame).
	void SetPortrait(bool portrait)
	{
		if (m_bPortrait == portrait)
			return;

		m_bPortrait = portrait;
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	void ToggleOrientation()
	{
		SetPortrait(!m_bPortrait);
	}

	//------------------------------------------------------------------------------------------------
	// Film roll
	//------------------------------------------------------------------------------------------------
	//! Whoever carries the camera (null if it's on the ground or in a box).
	protected IEntity GetCarrier()
	{
		IEntity carrier = GetOwner().GetRootParent();
		if (carrier == GetOwner())
			return null;

		return carrier;
	}

	//------------------------------------------------------------------------------------------------
	//! The roll in the camera, if any. Works on the server and on the carrier's client (Filing replicates it).
	WP_FilmRollComponent GetLoadedRoll()
	{
		IEntity carrier = GetCarrier();
		if (!carrier)
			return null;

		return WP_FilmRollComponent.FindLoadedRoll(carrier);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: true when there is no roll in the camera or it has no frames left, so a tap on reload changes film.
	protected bool IsRollFinished()
	{
		WP_FilmRollComponent roll = GetLoadedRoll();
		return !roll || roll.GetFramesLeft() <= 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Frames left on the roll in the camera, or -1 if no roll is loaded yet. Works on the carrier's client.
	int GetFramesLeftClient()
	{
		WP_FilmRollComponent roll = GetLoadedRoll();
		if (!roll)
			return -1;

		return roll.GetFramesLeft();
	}

	//------------------------------------------------------------------------------------------------
	//! Client: start changing film. The camera can't shoot until it's done and the lever has been worked.
	void StartRollChange()
	{
		if (m_bChangingRoll || m_bSwappingLens || m_bShutterPending || m_bAdvancing)
			return;

		if (WP_FilmRollComponent.CountFreshRolls(m_CharacterOwner) <= 0)
		{
			ShowHint("No fresh film. Pick some up at a press point.", 3);
			return;
		}

		m_bChangingRoll = true;
		PlayAction(ACTION_FILM_OUT, ACTION_FILM_OUT_MS);
		GetParts().Play(WP_ECameraPartsAction.FILM_OUT);
		GetGame().GetCallqueue().Remove(PlayFilmIn);
		GetGame().GetCallqueue().CallLater(PlayFilmIn, ACTION_FILM_OUT_MS);
		float changeTime = WP_Settings.Get().m_fRollChangeTime;
		int delayMs = changeTime * 1000;
		GetGame().GetCallqueue().CallLater(FinishRollChange, delayMs);
		ShowHint("Changing film...", changeTime);
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	protected void FinishRollChange()
	{
		if (!m_bChangingRoll)
			return;

		m_bChangingRoll = false;

		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerController());
		RplComponent rpl = RplComponent.Cast(GetOwner().FindComponent(RplComponent));
		if (controller && rpl)
			controller.WP_SendLoadRoll(Replication.FindItemId(rpl));

		// New film has to be wound on to the first frame.
		m_bFilmAdvanced = false;
		ShowHint("Film loaded. Wind on.", 2);
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	protected void CancelRollChange()
	{
		if (!m_bChangingRoll)
			return;

		GetGame().GetCallqueue().Remove(FinishRollChange);
		GetGame().GetCallqueue().Remove(PlayFilmIn);
		GetParts().Stop();
		m_bChangingRoll = false;
		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: swap the roll in the camera for a fresh spare. The old roll stays in the inventory for filing.
	bool ServerLoadFreshRoll(int playerId)
	{
		IEntity carrier = GetCarrier();
		if (!carrier || GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(carrier) != playerId)
			return false;

		WP_FilmRollComponent fresh = WP_PhotoStore.Get().LoadFreshRoll(carrier);
		if (!fresh)
			return false;

		WP_Log.Debug(string.Format("Player %1 loaded a fresh roll.", playerId));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: the photographer changed from oldLens to newLens. Take the newLens spare out of the inventory and put
	//! an oldLens item in. In single player the client already set m_eLens, so either value is accepted as current.
	bool ServerSwapLens(int playerId, WP_ELens oldLens, WP_ELens newLens)
	{
		IEntity carrier = GetCarrier();
		if (!carrier || GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(carrier) != playerId)
			return false;

		if (oldLens == newLens || (m_eLens != oldLens && m_eLens != newLens))
			return false;

		WP_LensItemComponent spare = WP_LensItemComponent.FindCarried(carrier, newLens);
		if (!spare)
		{
			WP_Log.Warning(string.Format("Lens swap: player %1 has no %2 lens to put on", playerId, WP_LensData.GetName(newLens)));
			return false;
		}

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(carrier.FindComponent(InventoryStorageManagerComponent));
		if (!inventory)
			return false;

		IEntity spareEntity = spare.GetOwner();

		// the lens mount: the spare and the mounted lens change places as items
		AttachmentSlotComponent slot = GetLensSlot();
		if (slot)
		{
			IEntity mountedEntity = slot.GetAttachedEntity();
			bool moved;
			if (mountedEntity)
				moved = inventory.TrySwapItemStorages(mountedEntity, spareEntity);
			else
				moved = inventory.TryMoveItemToStorage(spareEntity, BaseInventoryStorageComponent.Cast(GetOwner().FindComponent(BaseInventoryStorageComponent)));

			if (moved)
			{
				m_eLens = newLens;
				WP_Log.Debug(string.Format("Player %1 changed lens %2 -> %3", playerId, WP_LensData.GetName(oldLens), WP_LensData.GetName(newLens)));
				return true;
			}

			WP_Log.Warning(string.Format("Lens swap: could not move the %1 lens onto the camera, swapping without the mount", WP_LensData.GetName(newLens)));
		}

		if (!inventory.TryDeleteItem(spareEntity))
			SCR_EntityHelper.DeleteEntityAndChildren(spareEntity);

		m_eLens = newLens;
		if (!inventory.TrySpawnPrefabToStorage(WP_LensItemComponent.GetPrefab(oldLens)))
		{
			// no room: drop it at the photographer's feet rather than lose it
			EntitySpawnParams params = new EntitySpawnParams();
			params.TransformMode = ETransformMode.WORLD;
			carrier.GetTransform(params.Transform);
			Resource res = Resource.Load(WP_LensItemComponent.GetPrefab(oldLens));
			if (res && res.IsValid())
				GetGame().SpawnEntityPrefab(res, carrier.GetWorld(), params);
		}

		WP_Log.Debug(string.Format("Player %1 changed lens %2 -> %3", playerId, WP_LensData.GetName(oldLens), WP_LensData.GetName(newLens)));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: handle a lens swap request from a client (called by the Network module).
	static void ServerHandleSwapLens(int playerId, RplId cameraId, WP_ELens oldLens, WP_ELens newLens)
	{
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(cameraId));
		if (!rpl || !rpl.GetEntity())
			return;

		WP_CameraComponent camera = WP_CameraComponent.Cast(rpl.GetEntity().FindComponent(WP_CameraComponent));
		if (camera)
			camera.ServerSwapLens(playerId, oldLens, newLens);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: handle a load-roll request from a client (called by the Network module).
	static void ServerHandleLoadRoll(int playerId, RplId cameraId)
	{
		RplComponent rpl = RplComponent.Cast(Replication.FindItem(cameraId));
		if (!rpl || !rpl.GetEntity())
			return;

		WP_CameraComponent camera = WP_CameraComponent.Cast(rpl.GetEntity().FindComponent(WP_CameraComponent));
		if (camera)
			camera.ServerLoadFreshRoll(playerId);
	}

	//------------------------------------------------------------------------------------------------
	// Exposure
	//------------------------------------------------------------------------------------------------
	protected void SelectNextSetting()
	{
		WP_EExposureSetting before = m_Exposure.m_eSelected;
		m_Exposure.SelectNext();
		if (m_Exposure.m_eSelected == before)
		{
			// Auto and the priority modes have one value (or none) to set; say so rather than do nothing.
			if (m_Exposure.m_eMode == WP_EExposureMode.AUTO)
				ShowHint("Auto sets shutter and aperture. Press the mode button for more control.", 2.5);
			return;
		}

		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	//! Mode button: Auto -> Aperture priority -> Shutter priority -> Manual -> Auto. Works with the camera lowered too.
	void CycleExposureMode()
	{
		m_Exposure.CycleMode(m_eLens);
		if (!m_bFocused)
			ShowHint(WP_Exposure.FormatMode(m_Exposure.m_eMode), 1.5);

		GetOnCameraStateChanged().Invoke(this);
	}

	//------------------------------------------------------------------------------------------------
	protected void StepSelectedSetting(int direction)
	{
		if (!m_Exposure.Step(direction, m_eLens))
			return;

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
		input.AddActionListener(m_sActionSelectSetting, EActionTrigger.DOWN, OnSelectDown);
		input.AddActionListener(m_sActionSelectSetting, EActionTrigger.UP, OnSelectUp);
		input.AddActionListener(m_sActionValueUp, EActionTrigger.DOWN, OnValueUp);
		input.AddActionListener(m_sActionValueDown, EActionTrigger.DOWN, OnValueDown);
		input.AddActionListener(m_sActionMode, EActionTrigger.DOWN, OnModeDown);
		input.AddActionListener(m_sActionLens, EActionTrigger.DOWN, OnLensDown);
		input.AddActionListener(m_sActionShutter, EActionTrigger.DOWN, OnShutterDown);
		input.AddActionListener(m_sActionFocus, EActionTrigger.DOWN, OnFocusDown);
		input.AddActionListener(m_sActionFocus, EActionTrigger.UP, OnFocusUp);
		input.AddActionListener(m_sActionOrientation, EActionTrigger.DOWN, OnOrientationDown);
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
			input.RemoveActionListener(m_sActionSelectSetting, EActionTrigger.DOWN, OnSelectDown);
			input.RemoveActionListener(m_sActionSelectSetting, EActionTrigger.UP, OnSelectUp);
			input.RemoveActionListener(m_sActionShutter, EActionTrigger.DOWN, OnShutterDown);
			input.RemoveActionListener(m_sActionValueUp, EActionTrigger.DOWN, OnValueUp);
			input.RemoveActionListener(m_sActionValueDown, EActionTrigger.DOWN, OnValueDown);
			input.RemoveActionListener(m_sActionMode, EActionTrigger.DOWN, OnModeDown);
			input.RemoveActionListener(m_sActionLens, EActionTrigger.DOWN, OnLensDown);
			input.RemoveActionListener(m_sActionFocus, EActionTrigger.DOWN, OnFocusDown);
			input.RemoveActionListener(m_sActionFocus, EActionTrigger.UP, OnFocusUp);
			input.RemoveActionListener(m_sActionOrientation, EActionTrigger.DOWN, OnOrientationDown);
		}

		GetGame().GetCallqueue().Remove(OnAdvanceHeld);
		GetGame().GetCallqueue().Remove(OnSelectHeld);
		m_bAdvanceHeld = false;
		m_bSelectHeld = false;
		m_bFocusHeld = false;
		m_bInputsHooked = false;
	}

	//------------------------------------------------------------------------------------------------
	protected void OnFocusDown(float value = 0.0, EActionTrigger reason = 0)
	{
		WP_Log.Debug(string.Format("Focus button down (input, value %1)", value));
		SetFocusButton(true);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnFocusUp(float value = 0.0, EActionTrigger reason = 0)
	{
		WP_Log.Debug(string.Format("Focus button up (input, value %1)", value));
		SetFocusButton(false);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnShutterDown(float value = 0.0, EActionTrigger reason = 0)
	{
		if (m_bFocused)
			PressShutter();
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

		// Released before the hold time: a tap.
		m_bAdvanceHeld = false;
		GetGame().GetCallqueue().Remove(OnAdvanceHeld);

		if (!m_bFilmAdvanced)
		{
			WorkAdvanceLever();
			return;
		}

		// The same R press may already have worked the lever through the gadget activate input.
		if (GetGame().GetWorld().GetWorldTime() - m_fLastAdvanceMs < 800)
			return;

		if (IsRollFinished())
		{
			StartRollChange();
			return;
		}

		ShowHint("Hold to change a part-used roll.", 2);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnAdvanceHeld()
	{
		if (!m_bAdvanceHeld)
			return;

		m_bAdvanceHeld = false;
		StartRollChange();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnSelectDown(float value = 0.0, EActionTrigger reason = 0)
	{
		m_bSelectHeld = true;
		GetGame().GetCallqueue().Remove(OnSelectHeld);
		int holdMs = WP_Settings.Get().m_fLensSwapHoldTime * 1000;
		GetGame().GetCallqueue().CallLater(OnSelectHeld, holdMs);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnSelectUp(float value = 0.0, EActionTrigger reason = 0)
	{
		if (!m_bSelectHeld)
			return;

		// Released before the hold time: a tap, so pick the next exposure value.
		m_bSelectHeld = false;
		GetGame().GetCallqueue().Remove(OnSelectHeld);
		SelectNextSetting();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnSelectHeld()
	{
		if (!m_bSelectHeld)
			return;

		m_bSelectHeld = false;
		StartLensSwap();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnModeDown(float value = 0.0, EActionTrigger reason = 0)
	{
		CycleExposureMode();
	}

	//------------------------------------------------------------------------------------------------
	//! Only at the eye: the action lives in WP_CameraRaisedContext, and its gamepad button means something else lowered.
	protected void OnOrientationDown(float value = 0.0, EActionTrigger reason = 0)
	{
		if (m_bFocused)
			ToggleOrientation();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnLensDown(float value = 0.0, EActionTrigger reason = 0)
	{
		StartLensSwap();
	}

	//------------------------------------------------------------------------------------------------
	protected void OnValueUp(float value = 0.0, EActionTrigger reason = 0)
	{
		HandleValueInput(1);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnValueDown(float value = 0.0, EActionTrigger reason = 0)
	{
		HandleValueInput(-1);
	}

	//------------------------------------------------------------------------------------------------
	//! Mouse wheel, every frame while raised: one step each time a direction's value rises past the threshold, and
	//! not again until it has dropped back near zero. Listeners didn't work for the wheel: VALUE fired every frame
	//! while the value lingered (one scroll ran to the end of the range), and DOWN fired once per raise.
	protected void PollWheel(InputManager input)
	{
		m_bWheelUpArmed = PollWheelDirection(input, m_sActionWheelUp, m_bWheelUpArmed, 1);
		m_bWheelDownArmed = PollWheelDirection(input, m_sActionWheelDown, m_bWheelDownArmed, -1);
	}

	//------------------------------------------------------------------------------------------------
	//! Returns the new armed state for one wheel direction.
	protected bool PollWheelDirection(InputManager input, string action, bool armed, int direction)
	{
		if (action.IsEmpty())
			return armed;

		float value = Math.AbsFloat(input.GetActionValue(action));
		if (armed && value >= WHEEL_STEP_THRESHOLD)
		{
			HandleValueInput(direction);
			return false;
		}

		if (!armed && value <= WHEEL_REARM_THRESHOLD)
			return true;

		return armed;
	}

	//------------------------------------------------------------------------------------------------
	//! One step per d-pad press (DOWN edge).
	protected void HandleValueInput(int direction)
	{
		if (m_bFocused)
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
		UpdateAutofocus(timeSlice);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: add suppression to the local photographer's camera (0-1 scale). For other modules, e.g. a server
	//! near-miss notice sent through Network.
	static void AddLocalSuppression(float amount)
	{
		IEntity player = SCR_PlayerController.GetLocalControlledEntity();
		if (!player)
			return;

		CharacterControllerComponent controller = CharacterControllerComponent.Cast(player.FindComponent(CharacterControllerComponent));
		if (!controller || !controller.GetWeaponManagerComponent())
			return;

		BaseWeaponComponent held = controller.GetWeaponManagerComponent().GetCurrentWeapon();
		if (!held)
			return;

		WP_CameraComponent camera = WP_CameraComponent.Cast(held.GetOwner().FindComponent(WP_CameraComponent));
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
	// Server-side frame count
	//------------------------------------------------------------------------------------------------
	//! Server: is there a frame to shoot? The photo itself lands on the loaded roll through WP_PhotoStore.AddUnfiled.
	bool ConsumeFrame()
	{
		return GetFramesLeft() > 0;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: frames left on the film in the camera. With no roll loaded yet, the first shot will load a spare (or,
	//! in the prototype, Filing spawns one), so that counts as a full roll.
	int GetFramesLeft()
	{
		IEntity carrier = GetCarrier();
		WP_FilmRollComponent roll = GetLoadedRoll();
		if (roll)
			return roll.GetFramesLeft();

		if (carrier && WP_FilmRollComponent.CountFreshRolls(carrier) > 0)
			return WP_Const.FRAMES_PER_ROLL;

		if (WP_Settings.Get().m_bSpawnRollWhenOutOfFilm)
			return WP_Const.FRAMES_PER_ROLL;

		return 0;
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
	//! Shutter speed in use (seconds), resolved for Auto and Aperture priority.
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
	//! Client exposure state. For debug and self-test code that sets exposure values directly.
	WP_ExposureState GetExposureState()
	{
		return m_Exposure;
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
	bool IsChangingRoll()
	{
		return m_bChangingRoll;
	}

	//------------------------------------------------------------------------------------------------
	//! Suppression on the local photographer, 0-1.
	float GetSuppression()
	{
		return m_fSuppression;
	}
}
