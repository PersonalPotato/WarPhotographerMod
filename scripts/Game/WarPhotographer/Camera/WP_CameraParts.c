// War Photographer: the KE-100's moving extras: the back door, rewind knob and film cassette in the film change, and
// the lens moving off and on in the lens change. At rest the lens on the front is the lens item in the camera's lens
// mount (an attachment slot); this hides that item while its stand-in model moves.
// Owned by: Camera.
//
// The motion comes from the same Blender actions as the character clips (tools/anim/ke100/actions), turned into
// WP_KE100Parts.c by tools/anim/ke100/make_ke100_parts.py. Parts are bones on the camera model, turned with SetBone
// about angle slot 2 (the bone's local Z, the model's vertical axis for these parts; same as WP_AdvanceLever). The
// moving lens and the cassette are plain model entities (not children: the inventory screen lists a weapon's children as
// items and crashes on ones that aren't), placed every frame at the camera's transform times their local one.
// Everything here is visual and runs on every machine from the camera component's frame update.

enum WP_ECameraPartsAction
{
	NONE,
	FILM_OUT,
	FILM_IN,
	LENS
}

//! WP_KE100Parts' tables, parsed from their strings on first use.
class WP_KE100PartsData
{
	static ref array<float> s_aFilmOutDoor, s_aFilmOutKnob, s_aFilmOutLift, s_aFilmOutCas;
	static ref array<float> s_aFilmInDoor, s_aFilmInKnob, s_aFilmInLift, s_aFilmInCas;
	static ref array<int> s_aFilmOutCasVis, s_aFilmInCasVis;
	static ref array<float> s_aLensLens, s_aLensRest;

	//------------------------------------------------------------------------------------------------
	static void Load()
	{
		if (s_aLensRest)
			return;

		s_aFilmOutDoor = Floats(WP_KE100Parts.FILM_OUT_DOOR);
		s_aFilmOutKnob = Floats(WP_KE100Parts.FILM_OUT_KNOB);
		s_aFilmOutLift = Floats(WP_KE100Parts.FILM_OUT_LIFT);
		s_aFilmOutCas = Floats(WP_KE100Parts.FILM_OUT_CAS);
		s_aFilmOutCasVis = Ints(WP_KE100Parts.FILM_OUT_CAS_VIS);
		s_aFilmInDoor = Floats(WP_KE100Parts.FILM_IN_DOOR);
		s_aFilmInKnob = Floats(WP_KE100Parts.FILM_IN_KNOB);
		s_aFilmInLift = Floats(WP_KE100Parts.FILM_IN_LIFT);
		s_aFilmInCas = Floats(WP_KE100Parts.FILM_IN_CAS);
		s_aFilmInCasVis = Ints(WP_KE100Parts.FILM_IN_CAS_VIS);
		s_aLensLens = Floats(WP_KE100Parts.LENS_LENS);
		s_aLensRest = Floats(WP_KE100Parts.LENS_REST);
	}

	//------------------------------------------------------------------------------------------------
	protected static array<float> Floats(string text)
	{
		array<string> words = {};
		text.Split(" ", words, true);
		array<float> values = {};
		foreach (string w : words)
		{
			values.Insert(w.ToFloat());
		}
		return values;
	}

	//------------------------------------------------------------------------------------------------
	protected static array<int> Ints(string text)
	{
		array<string> words = {};
		text.Split(" ", words, true);
		array<int> values = {};
		foreach (string w : words)
		{
			values.Insert(w.ToInt());
		}
		return values;
	}
}

class WP_CameraParts
{
	static const ResourceName LENS_MODEL_28 = "{1A4158229B5E57F6}Assets/Items/WarPhotographer/Lenses/PM28/PM28.xob";
	static const ResourceName LENS_MODEL_50 = "{DEFF606F3081D569}Assets/Items/WarPhotographer/Lenses/PM50/PM50.xob";
	static const ResourceName LENS_MODEL_200 = "{4B7C4E942CB9449D}Assets/Items/WarPhotographer/Lenses/PM200/PM200.xob";
	static const ResourceName CASSETTE_MODEL = "{EDDD2D148187B094}Assets/Items/WarPhotographer/FilmRoll/WP_FilmRoll.xob";

	static const float FPS = 30;
	//! Angle slot of SetBone that turns these bones about their local Z, and its sign (see WP_AdvanceLever).
	static const int AXIS = 2;
	static const float AWAIT_MOUNT_MS = 2000;
	static const float SIGN = 1;

	protected IEntity m_Owner;
	protected int m_iDoor = -1;
	protected int m_iKnob = -1;
	protected IEntity m_Lens;
	protected IEntity m_Cassette;
	protected WP_ELens m_eShownLens = -1;
	protected WP_ELens m_eNextLens = -1;

	protected vector m_LensLocal[4];
	protected vector m_CassetteLocal[4];
	protected bool m_bLogged;
	protected bool m_bWasShown;
	//! after a lens change: keep showing the new lens until the server has put its item in the mount (or this time)
	protected float m_fAwaitUntilMs;
	protected WP_ELens m_eAwaitLens = -1;

	protected WP_ECameraPartsAction m_eAction;
	protected float m_fStartMs;

	//------------------------------------------------------------------------------------------------
	void WP_CameraParts(IEntity owner)
	{
		m_Owner = owner;
		WP_KE100PartsData.Load();
		Math3D.MatrixIdentity4(m_LensLocal);
		Math3D.MatrixIdentity4(m_CassetteLocal);
		Animation anim = owner.GetAnimation();
		if (anim)
		{
			m_iDoor = anim.GetBoneIndex("i_back_door_WPCamera");
			m_iKnob = anim.GetBoneIndex("i_rewind_knob_WPCamera");
		}
	}

	//------------------------------------------------------------------------------------------------
	void ~WP_CameraParts()
	{
		if (m_Lens)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Lens);
		if (m_Cassette)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Cassette);
	}

	//------------------------------------------------------------------------------------------------
	//! Start one of the part animations. nextLens: for LENS, the lens that goes on halfway through.
	void Play(WP_ECameraPartsAction action, WP_ELens nextLens = -1)
	{
		m_eAction = action;
		m_fStartMs = GetGame().GetWorld().GetWorldTime();
		m_eNextLens = nextLens;
	}

	//------------------------------------------------------------------------------------------------
	void Stop()
	{
		m_eAction = WP_ECameraPartsAction.NONE;
		SetPart(m_iDoor, 0, 0);
		SetPart(m_iKnob, 0, 0);
		ShowCassette(false);
		PlaceLens(WP_KE100PartsData.s_aLensRest, 0);
	}

	//------------------------------------------------------------------------------------------------
	//! Per frame from the camera component: play any part motion. mountedEntity: the lens item in the camera's lens
	//! mount, hidden while the lens change shows the lens moving.
	void Update(WP_ELens mounted, IEntity mountedEntity)
	{
		UpdateParts(mounted);
		HideMountedLens(mountedEntity, m_eAction == WP_ECameraPartsAction.LENS || m_fAwaitUntilMs > 0);
		Follow();
	}

	//------------------------------------------------------------------------------------------------
	//! Every frame, so it can't get stuck: the mounted lens shows when the camera does, except while the lens change
	//! shows its moving stand-in.
	protected void HideMountedLens(IEntity mountedEntity, bool hide)
	{
		if (!mountedEntity || !m_Owner)
			return;

		bool show = !hide && (m_Owner.GetFlags() & EntityFlags.VISIBLE) != 0;
		bool visible = (mountedEntity.GetFlags() & EntityFlags.VISIBLE) != 0;
		if (show && !visible)
			mountedEntity.SetFlags(EntityFlags.VISIBLE, true);
		else if (!show && visible)
			mountedEntity.ClearFlags(EntityFlags.VISIBLE, true);
	}

	//------------------------------------------------------------------------------------------------
	//! Lens and cassette to the camera's current transform.
	protected void Follow()
	{
		if (!m_Owner)
			return;

		vector cam[4];
		m_Owner.GetWorldTransform(cam);
		vector world[4];
		if (m_Lens)
		{
			Math3D.MatrixMultiply4(cam, m_LensLocal, world);
			m_Lens.SetWorldTransform(world);
		}

		if (m_Cassette)
		{
			Math3D.MatrixMultiply4(cam, m_CassetteLocal, world);
			m_Cassette.SetWorldTransform(world);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void UpdateParts(WP_ELens mounted)
	{
		if (!m_Owner)
			return;

		// camera put away (in a pouch or the inventory): hide the extras with it
		bool shown = (m_Owner.GetFlags() & EntityFlags.VISIBLE) != 0;
		if (!m_bLogged || shown != m_bWasShown)
		{
			m_bLogged = true;
			m_bWasShown = shown;
			Print(string.Format("[WarPhotographer] Camera parts: camera visible %1, lens model %2", shown, m_Lens != null));
		}

		// the lens at rest is the item in the camera's lens mount; this model only moves it during a lens change
		if (m_fAwaitUntilMs > 0 && (mounted == m_eAwaitLens || GetGame().GetWorld().GetWorldTime() > m_fAwaitUntilMs))
			m_fAwaitUntilMs = 0;

		bool lensShown = m_eAction == WP_ECameraPartsAction.LENS || m_fAwaitUntilMs > 0;
		SetShown(m_Lens, shown && lensShown);
		if (!shown)
		{
			SetShown(m_Cassette, false);
			return;
		}

		if (m_eAction == WP_ECameraPartsAction.NONE)
			return;

		float frame = (GetGame().GetWorld().GetWorldTime() - m_fStartMs) / 1000 * FPS;
		int count = FrameCount(m_eAction);
		if (frame >= count - 1)
		{
			if (m_eAction == WP_ECameraPartsAction.LENS && m_eNextLens != -1)
				mounted = m_eNextLens;

			// film out ends with the back open and the cassette out: hold that until film in starts
			if (m_eAction == WP_ECameraPartsAction.FILM_OUT)
			{
				ApplyFrame(count - 1);
				return;
			}

			if (m_eAction == WP_ECameraPartsAction.LENS && m_eNextLens != -1)
			{
				m_eAwaitLens = m_eNextLens;
				m_fAwaitUntilMs = GetGame().GetWorld().GetWorldTime() + AWAIT_MOUNT_MS;
			}

			m_eAction = WP_ECameraPartsAction.NONE;
			Stop();
			ShowLens(mounted);
			return;
		}

		// the old lens comes off in the first half, the new one goes on in the second
		if (m_eAction == WP_ECameraPartsAction.LENS)
		{
			if (frame >= count / 2 && m_eNextLens != -1)
				ShowLens(m_eNextLens);
			else if (m_eNextLens == -1 || mounted != m_eNextLens)
				ShowLens(mounted);
		}

		ApplyFrame(frame);
	}

	//------------------------------------------------------------------------------------------------
	protected int FrameCount(WP_ECameraPartsAction action)
	{
		switch (action)
		{
			case WP_ECameraPartsAction.FILM_OUT: return WP_KE100Parts.FILM_OUT_FRAMES;
			case WP_ECameraPartsAction.FILM_IN: return WP_KE100Parts.FILM_IN_FRAMES;
			case WP_ECameraPartsAction.LENS: return WP_KE100Parts.LENS_FRAMES;
		}
		return 1;
	}

	//------------------------------------------------------------------------------------------------
	protected void ApplyFrame(float frame)
	{
		switch (m_eAction)
		{
			case WP_ECameraPartsAction.FILM_OUT:
			{
				SetPart(m_iDoor, Sample(WP_KE100PartsData.s_aFilmOutDoor, frame), 0);
				SetPart(m_iKnob, Sample(WP_KE100PartsData.s_aFilmOutKnob, frame), Sample(WP_KE100PartsData.s_aFilmOutLift, frame));
				PlaceCassette(WP_KE100PartsData.s_aFilmOutCas, WP_KE100PartsData.s_aFilmOutCasVis, frame);
				break;
			}
			case WP_ECameraPartsAction.FILM_IN:
			{
				SetPart(m_iDoor, Sample(WP_KE100PartsData.s_aFilmInDoor, frame), 0);
				SetPart(m_iKnob, Sample(WP_KE100PartsData.s_aFilmInKnob, frame), Sample(WP_KE100PartsData.s_aFilmInLift, frame));
				PlaceCassette(WP_KE100PartsData.s_aFilmInCas, WP_KE100PartsData.s_aFilmInCasVis, frame);
				break;
			}
			case WP_ECameraPartsAction.LENS:
			{
				PlaceLens(WP_KE100PartsData.s_aLensLens, frame);
				break;
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	protected static float Sample(array<float> values, float frame)
	{
		int last = values.Count() - 1;
		if (frame <= 0)
			return values[0];
		if (frame >= last)
			return values[last];

		int i = Math.Floor(frame);
		float t = frame - i;
		return values[i] + (values[i + 1] - values[i]) * t;
	}

	//------------------------------------------------------------------------------------------------
	protected void SetPart(int bone, float angle, float lift)
	{
		if (bone < 0 || !m_Owner.GetAnimation())
			return;

		vector angles = vector.Zero;
		angles[AXIS] = angle * SIGN;
		vector trans = vector.Zero;
		trans[AXIS] = lift;
		m_Owner.GetAnimation().SetBone(m_Owner, bone, angles, trans, 1);
	}

	//------------------------------------------------------------------------------------------------
	//! 12 floats per frame (X axis, Y axis, Z axis, position), nearest frame.
	protected static void ReadMatrix(array<float> values, float frame, out vector mat[4])
	{
		int frames = values.Count() / 12;
		int i = Math.Clamp(Math.Round(frame), 0, frames - 1) * 12;
		for (int r = 0; r < 4; r++)
		{
			mat[r] = Vector(values[i + r * 3], values[i + r * 3 + 1], values[i + r * 3 + 2]);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void PlaceLens(array<float> values, float frame)
	{
		if (!m_Lens)
			return;

		ReadMatrix(values, frame, m_LensLocal);
	}

	//------------------------------------------------------------------------------------------------
	protected void PlaceCassette(array<float> values, array<int> visible, float frame)
	{
		int i = Math.Clamp(Math.Round(frame), 0, visible.Count() - 1);
		ShowCassette(visible[i] != 0);
		if (!m_Cassette)
			return;

		ReadMatrix(values, frame, m_CassetteLocal);
	}

	//------------------------------------------------------------------------------------------------
	protected void ShowCassette(bool show)
	{
		if (show && !m_Cassette)
			m_Cassette = SpawnModel(CASSETTE_MODEL);

		if (!m_Cassette)
			return;

		SetShown(m_Cassette, show);
	}

	//------------------------------------------------------------------------------------------------
	protected static void SetShown(IEntity entity, bool show)
	{
		if (!entity)
			return;

		if (show)
			entity.SetFlags(EntityFlags.VISIBLE, false);
		else
			entity.ClearFlags(EntityFlags.VISIBLE, false);
	}

	//------------------------------------------------------------------------------------------------
	protected void ShowLens(WP_ELens lens)
	{
		if (lens == m_eShownLens && m_Lens)
			return;

		if (m_Lens)
			SCR_EntityHelper.DeleteEntityAndChildren(m_Lens);

		m_Lens = SpawnModel(LensModel(lens));
		m_eShownLens = lens;
		PlaceLens(WP_KE100PartsData.s_aLensRest, 0);
	}

	//------------------------------------------------------------------------------------------------
	protected static ResourceName LensModel(WP_ELens lens)
	{
		switch (lens)
		{
			case WP_ELens.WIDE_28: return LENS_MODEL_28;
			case WP_ELens.TELE_200: return LENS_MODEL_200;
		}
		return LENS_MODEL_50;
	}

	//------------------------------------------------------------------------------------------------
	protected IEntity SpawnModel(ResourceName model)
	{
		Resource res = Resource.Load(model);
		if (!res || !res.IsValid())
		{
			Print("[WarPhotographer] Camera parts: can't load " + model, LogLevel.WARNING);
			return null;
		}

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		m_Owner.GetTransform(params.Transform);
		IEntity entity = GetGame().SpawnEntity(GenericEntity, m_Owner.GetWorld(), params);
		if (!entity)
			return null;

		VObject obj = res.GetResource().ToVObject();
		entity.SetObject(obj, "");
		entity.SetFlags(EntityFlags.VISIBLE, false);
		Print(string.Format("[WarPhotographer] Camera parts: spawned %1 (mesh %2)", model, obj != null));
		return entity;
	}
}
