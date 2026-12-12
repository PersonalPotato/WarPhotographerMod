// War Photographer: automated in-game smoke test. Diag builds only, and only with the -wpSelfTest launch flag.
// Owned by: Debug (playtest tooling).
//
// Runs the server side end to end without input: spawns a press character (loadout), possesses it, spawns an AI
// subject, fires the shutter twice (alive, then dead), files the roll at a spawned press point, checks the gallery,
// then closes the game. Every check prints "[WarPhotographer] SELFTEST ..." to the log.
//
// ArmaReforgerSteamDiag.exe -addonsDir "<folder holding WarPhotographerMod>,<game addons>" -addons WarPhotographerMod
//   -world worlds/GameMaster/GM_Arland.ent -wpSelfTest -window

#ifdef ENABLE_DIAG
modded class SCR_BaseGameMode
{
	override void OnGameStart()
	{
		super.OnGameStart();

		if (System.IsCLIParam("wpSelfTest"))
			GetGame().GetCallqueue().CallLater(WP_SelfTest.Start, 8000);
		else if (System.IsCLIParam("wpPlaytest"))
			GetGame().GetCallqueue().CallLater(WP_SelfTest.StartPlaytest, 8000);

		// Capture format test (Capture/WP_CaptureSpike.c)
		if (System.IsCLIParam("wpCaptureSpike"))
			GetGame().GetCallqueue().CallLater(WP_CaptureSpike.Start, 8000);
	}
}

class WP_SelfTest
{
	protected static const ResourceName SUBJECT_PREFAB = "{DCB41B3746FDD1BE}Prefabs/Characters/Factions/OPFOR/USSR_Army/Character_USSR_Rifleman.et";
	protected static const ResourceName PRESS_POINT_PREFAB = "{4B54A4B6DD1BF16B}Prefabs/Items/WarPhotographer/WP_PressPoint.et";

	protected static ref WP_SelfTest s_Test;

	protected int m_iFailures;
	protected IEntity m_Photographer;
	protected IEntity m_Subject;
	protected int m_iPlayerId;
	protected float m_fCombatStart;

	//------------------------------------------------------------------------------------------------
	static void Start()
	{
		s_Test = new WP_SelfTest();
		s_Test.Step1_Spawn();
	}

	//------------------------------------------------------------------------------------------------
	//! -wpPlaytest: hands-on session only. The same press character (camera, film, kit) and AI subject as the self-test,
	//! possessed by the local player, and no automated checks or actions at all.
	static void StartPlaytest()
	{
		s_Test = new WP_SelfTest();
		vector photographerPos = s_Test.Ground(2853.8, 2969.4);
		s_Test.m_Photographer = s_Test.Spawn("{433317C095054D6A}Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et", photographerPos);
		s_Test.m_Subject = s_Test.Spawn(SUBJECT_PREFAB, s_Test.Ground(photographerPos[0], photographerPos[2] + 15), 180);

		PlayerController pc = GetGame().GetPlayerController();
		if (pc && s_Test.m_Photographer)
		{
			pc.SetControlledEntity(s_Test.m_Photographer);
			SCR_EditorManagerEntity editor = SCR_EditorManagerEntity.GetInstance();
			if (editor && editor.IsOpened())
				editor.Close(false, false);
		}

		Print("[WarPhotographer] Playtest set up at " + photographerPos.ToString(), LogLevel.NORMAL);
		GetGame().GetCallqueue().CallLater(s_Test.LogStorages, 3000);
	}

	//------------------------------------------------------------------------------------------------
	//! Playtest: list what each of the photographer's storages holds, flagging entities with no inventory item
	//! component (the inventory screen crashes on those).
	protected void LogStorages()
	{
		if (!m_Photographer)
			return;

		InventoryStorageManagerComponent manager = InventoryStorageManagerComponent.Cast(m_Photographer.FindComponent(InventoryStorageManagerComponent));
		if (!manager)
			return;

		array<BaseInventoryStorageComponent> storages = {};
		manager.GetStorages(storages);
		foreach (BaseInventoryStorageComponent storage : storages)
		{
			array<IEntity> items = {};
			storage.GetAll(items);
			string owner = "?";
			if (storage.GetOwner() && storage.GetOwner().GetPrefabData())
				owner = storage.GetOwner().GetPrefabData().GetPrefabName();
			foreach (IEntity item : items)
			{
				string name = item.ClassName();
				if (item.GetPrefabData())
					name = item.GetPrefabData().GetPrefabName();
				bool ok = item.FindComponent(InventoryItemComponent) != null;
				Print(string.Format("[WarPhotographer] Storage %1 (%2) holds %3 %4", storage.ClassName(), owner, name, ok), LogLevel.NORMAL);
				if (!ok)
					Print("[WarPhotographer] ^ NO InventoryItemComponent: this crashes the inventory screen", LogLevel.WARNING);
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] SELFTEST PASS " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] SELFTEST FAIL " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	protected IEntity Spawn(ResourceName prefab, vector pos, float yaw = 0)
	{
		Resource res = Resource.Load(prefab);
		if (!res || !res.IsValid())
			return null;

		EntitySpawnParams params = new EntitySpawnParams();
		params.TransformMode = ETransformMode.WORLD;
		vector rot[3];
		Math3D.AnglesToMatrix(Vector(yaw, 0, 0), rot);
		params.Transform[0] = rot[0];
		params.Transform[1] = rot[1];
		params.Transform[2] = rot[2];
		params.Transform[3] = pos;
		return GetGame().SpawnEntityPrefab(res, GetGame().GetWorld(), params);
	}

	//------------------------------------------------------------------------------------------------
	//! Spawn checks for loose items: remove them again so they don't lie around in a hands-on session.
	protected void CheckSpawnAndRemove(IEntity spawned, string what)
	{
		Check(spawned != null, what);
		if (spawned)
			SCR_EntityHelper.DeleteEntityAndChildren(spawned);
	}

	//------------------------------------------------------------------------------------------------
	protected vector Ground(float x, float z)
	{
		return Vector(x, GetGame().GetWorld().GetSurfaceY(x, z), z);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step1_Spawn()
	{
		// Fixed open field on Arland with a clear line of sight 15 m north (the GM start camera moves between runs).
		vector origin = "2853.8 0 2969.4";

		vector photographerPos = Ground(origin[0], origin[2]);
		Print("[WarPhotographer] SELFTEST start at " + photographerPos.ToString(), LogLevel.NORMAL);

		// Every mod prefab must load and spawn
		CheckSpawnAndRemove(Spawn("{3E76772B9F838D99}Prefabs/Items/WarPhotographer/WP_Camera_SLR.et", photographerPos + "2 0.5 2"), "spawn camera prefab");
		CheckSpawnAndRemove(Spawn(WP_FilmRollComponent.DEFAULT_PREFAB, photographerPos + "2 0.5 3"), "spawn film roll prefab");
		CheckSpawnAndRemove(Spawn(WP_PressKit.VEST_PREFAB, photographerPos + "2 0.5 4"), "spawn press vest prefab");
		Check(Spawn("{D12467644ED2C82E}Prefabs/Characters/WarPhotographer/WP_Character_Press_USSR.et", photographerPos + "-3 0 -3") != null, "spawn USSR press character");

		m_Photographer = Spawn("{433317C095054D6A}Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et", photographerPos);
		Check(m_Photographer != null, "spawn US press character");
		if (!m_Photographer)
		{
			Finish();
			return;
		}

		// Subject 15 m north, facing the photographer
		m_Subject = Spawn(SUBJECT_PREFAB, Ground(photographerPos[0], photographerPos[2] + 15), 180);
		Check(m_Subject != null, "spawn AI subject");

		PlayerController pc = GetGame().GetPlayerController();
		Check(pc != null, "local player controller exists");
		if (pc)
		{
			Check(pc.SetControlledEntity(m_Photographer), "possess press character");
			// The Game Master world starts in the editor; close it so the view is the photographer's own eyes.
			SCR_EditorManagerEntity editor = SCR_EditorManagerEntity.GetInstance();
			if (editor && editor.IsOpened())
				editor.Close(false, false);
			m_iPlayerId = pc.GetPlayerId();
		}

		GetGame().GetCallqueue().CallLater(Step2_CheckKit, 3000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step2_CheckKit()
	{
		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(m_Photographer.FindComponent(InventoryStorageManagerComponent));
		Check(inventory != null, "photographer has inventory");
		if (inventory)
			Check(WP_PressKit.HasCamera(inventory), "press kit gave a camera");

		Check(WP_FilmRollComponent.CountFreshRolls(m_Photographer) > 0, string.Format("press kit gave film (%1 fresh rolls)", WP_FilmRollComponent.CountFreshRolls(m_Photographer)));
		Check(GetGame().GetPlayerManager().GetPlayerControlledEntity(m_iPlayerId) == m_Photographer, "player manager sees the possessed photographer");

		Shoot("alive subject");
		GetGame().GetCallqueue().CallLater(Step3_KillAndShoot, 1500);
	}

	//------------------------------------------------------------------------------------------------
	protected WP_CameraComponent FindCamera()
	{
		array<IEntity> items = {};
		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(m_Photographer.FindComponent(InventoryStorageManagerComponent));
		if (!inventory)
			return null;

		inventory.GetItems(items);
		foreach (IEntity item : items)
		{
			WP_CameraComponent camera = WP_CameraComponent.Cast(item.FindComponent(WP_CameraComponent));
			if (camera)
				return camera;
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	protected void Shoot(string label)
	{
		WP_CameraComponent camera = FindCamera();
		Check(camera != null, "find camera in inventory (" + label + ")");
		if (!camera || !m_Subject)
			return;

		ChimeraCharacter photographer = ChimeraCharacter.Cast(m_Photographer);
		vector eye = photographer.EyePosition();
		vector target = m_Subject.GetOrigin() + "0 1.2 0";
		vector dir = (target - eye).Normalized();

		vector rot[3];
		Math3D.DirectionAndUpMatrix(dir, "0 1 0", rot);

		WP_ShutterRequest request = new WP_ShutterRequest();
		request.m_CameraId = Replication.FindItemId(RplComponent.Cast(camera.GetOwner().FindComponent(RplComponent)));
		request.m_vPosition = eye;
		request.m_vAngles = Math3D.MatrixToAngles(rot);
		request.m_fVerticalFov = WP_LensData.GetVerticalFov(camera.GetLens());
		request.m_fAspect = WP_LensData.FRAME_ASPECT;
		request.m_eLens = camera.GetLens();
		request.m_eExposureMode = WP_EExposureMode.AUTO;
		request.m_fFocusDistance = vector.Distance(eye, target);
		request.m_fAperture = 5.6;
		request.m_fShutterSpeed = 0.004;
		request.m_iIso = 400;

		WP_PhotoService.Get().HandleShutter(m_iPlayerId, request);

		WP_FilmRollComponent roll = WP_FilmRollComponent.FindLoadedRoll(m_Photographer);
		Check(roll != null && roll.HasPhotos(), "shutter (" + label + ") put a photo on the loaded roll");
		if (roll && roll.HasPhotos())
		{
			array<ref WP_PhotoRecord> records = roll.GetRecords();
			WP_PhotoRecord last = records[records.Count() - 1];
			Print("[WarPhotographer] SELFTEST photo: " + last.m_sMainSubject + " | " + last.FormatBreakdown(), LogLevel.NORMAL);
			Check(last.m_fSubject > 0, "subject was seen in frame (" + label + ")");
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void Step3_KillAndShoot()
	{
		SCR_CharacterDamageManagerComponent damage = SCR_CharacterDamageManagerComponent.Cast(m_Subject.FindComponent(SCR_CharacterDamageManagerComponent));
		Check(damage != null, "subject has damage manager");
		if (damage)
			damage.Kill(Instigator.CreateInstigatorGM());

		GetGame().GetCallqueue().CallLater(Step3b_ShootDead, 200);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step3b_ShootDead()
	{
		Shoot("just killed subject");
		GetGame().GetCallqueue().CallLater(Step4_File, 1000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4_File()
	{
		IEntity pressPoint = Spawn(PRESS_POINT_PREFAB, m_Photographer.GetOrigin() + "3 0 0");
		Check(pressPoint != null, "spawn press point prefab");
		if (pressPoint)
		{
			WP_PressPointComponent press = WP_PressPointComponent.Cast(pressPoint.FindComponent(WP_PressPointComponent));
			Check(press != null, "press point has its component");
			if (press)
			{
				int before = WP_GalleryManager.Get().GetPhotos().Count();
				press.FileFilm(m_Photographer);
				int after = WP_GalleryManager.Get().GetPhotos().Count();
				Check(after > before, string.Format("filing moved photos to the gallery (%1 -> %2)", before, after));
				Print("[WarPhotographer] SELFTEST gallery file: " + WP_GalleryManager.Get().GetFilePath(), LogLevel.NORMAL);

				// Contact sheet and selects (picture desk rules, wire format, front page candidates, the screen)
				m_iFailures += WP_SelectsTests.Run(m_iPlayerId, m_Photographer);
			}
		}

		// Scoring rules on made-up snapshots (repeat shots, body decay, tag variety, camera shake)
		if (m_Subject)
			m_iFailures += WP_ScorerTests.Run(m_Subject);

		// Exposure modes and the mode button (Camera)
		m_iFailures += WP_ExposureTests.Run();

		// Image formats and the server's upload rules (Capture)
		m_iFailures += WP_ImageTests.Run(m_iPlayerId);

		// Front page wire format and re-shoot inputs (UI)
		m_iFailures += WP_FrontPageTests.Run();

		Step4a_PoseModels();
	}

	//------------------------------------------------------------------------------------------------
	protected CharacterControllerComponent GetController()
	{
		return CharacterControllerComponent.Cast(m_Photographer.FindComponent(CharacterControllerComponent));
	}

	//------------------------------------------------------------------------------------------------
	//! Two press characters stand in front of the photographer (one facing, one side on) and draw and raise
	//! the camera, so screenshots show the hold from outside. Only with -wpSelfTestPose.
	protected ref array<IEntity> m_aPoseModels = {};
	protected IEntity m_BinocModel;
	protected int m_iLensShot;
	protected ref array<IEntity> m_aVestModels = {};
	protected IEntity m_Binoculars;

	protected void Step4a_PoseModels()
	{
		if (!System.IsCLIParam("wpSelfTestPose"))
		{
			Step4b_RaiseCamera();
			return;
		}

		vector pos = m_Photographer.GetOrigin();
		m_aPoseModels.Insert(Spawn("{433317C095054D6A}Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et", Ground(pos[0] - 0.8, pos[2] + 2.6), 180));
		m_aPoseModels.Insert(Spawn("{433317C095054D6A}Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et", Ground(pos[0] + 0.9, pos[2] + 2.6), 90));
		// Vest models: one facing the photographer, one facing away, close up, to check the press vest front and back
		m_aVestModels.Insert(Spawn("{433317C095054D6A}Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et", Ground(pos[0] - 0.45, pos[2] + 1.6), 180));
		m_aVestModels.Insert(Spawn("{433317C095054D6A}Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et", Ground(pos[0] + 0.45, pos[2] + 1.6), 0));
		m_aVestModels.Insert(Spawn(WP_PressKit.VEST_PREFAB, Ground(pos[0], pos[2] + 1.0), 0));

		// Third model: vanilla binoculars, to compare the binocular raise with the sidearm hold
		m_BinocModel = Spawn("{433317C095054D6A}Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et", Ground(pos[0] + 2.4, pos[2] + 3.2), 90);
		GetGame().GetCallqueue().CallLater(Step4a0_VestShot, 3000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4a0_VestShot()
	{
		Print("[WarPhotographer] SELFTEST screenshot vest " + System.MakeScreenshot("$profile:WarPhotographer/pose_vest.bmp"), LogLevel.NORMAL);
		foreach (IEntity vestModel : m_aVestModels)
		{
			if (vestModel)
				SCR_EntityHelper.DeleteEntityAndChildren(vestModel);
		}

		m_aVestModels.Clear();
		Step4a1_PoseDraw();
	}

	//------------------------------------------------------------------------------------------------
	protected CharacterControllerComponent PoseController(IEntity model)
	{
		return CharacterControllerComponent.Cast(model.FindComponent(CharacterControllerComponent));
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4a1_PoseDraw()
	{
		foreach (IEntity model : m_aPoseModels)
		{
			if (!model)
				continue;

			array<IEntity> items = {};
			InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(model.FindComponent(InventoryStorageManagerComponent));
			if (inventory)
				inventory.GetItems(items);

			foreach (IEntity item : items)
			{
				if (item.FindComponent(WP_CameraComponent))
					Print("[WarPhotographer] SELFTEST pose model draws camera " + PoseController(model).SelectWeapon(BaseWeaponComponent.Cast(item.FindComponent(BaseWeaponComponent))), LogLevel.NORMAL);
			}
		}

		if (m_BinocModel)
		{
			m_Binoculars = Spawn("{F2539FA5706E51E4}Prefabs/Items/Equipment/Binoculars/Binoculars_B12/Binoculars_B12.et", m_BinocModel.GetOrigin() + "0 1 0");
			InventoryStorageManagerComponent binocInventory = InventoryStorageManagerComponent.Cast(m_BinocModel.FindComponent(InventoryStorageManagerComponent));
			Print("[WarPhotographer] SELFTEST binocular model takes binoculars " + binocInventory.TryInsertItem(m_Binoculars), LogLevel.NORMAL);
		}

		GetGame().GetCallqueue().CallLater(Step4a2_PoseShot, 3000, false, "pose_drawn", 0);
	}

	//------------------------------------------------------------------------------------------------
	//! stage 0: drawn, 1: weapon raised, 2: aiming
	protected void Step4a2_PoseShot(string name, int stage)
	{
		Print("[WarPhotographer] SELFTEST screenshot " + name + " " + System.MakeScreenshot("$profile:WarPhotographer/" + name + ".bmp"), LogLevel.NORMAL);
		if (stage >= 2)
		{
			foreach (IEntity model : m_aPoseModels)
			{
				if (model)
					SCR_EntityHelper.DeleteEntityAndChildren(model);
			}

			if (m_BinocModel)
				SCR_EntityHelper.DeleteEntityAndChildren(m_BinocModel);

			foreach (IEntity vestModel : m_aVestModels)
			{
				if (vestModel)
					SCR_EntityHelper.DeleteEntityAndChildren(vestModel);
			}

			Step4b_RaiseCamera();
			return;
		}

		SCR_GadgetManagerComponent binocGadgets;
		if (m_BinocModel)
			binocGadgets = SCR_GadgetManagerComponent.GetGadgetManager(m_BinocModel);
		if (binocGadgets && m_Binoculars)
		{
			if (stage == 0)
				binocGadgets.SetGadgetMode(m_Binoculars, EGadgetMode.IN_HAND);
			else
				binocGadgets.SetGadgetMode(m_Binoculars, EGadgetMode.IN_HAND, true);
		}

		foreach (IEntity model : m_aPoseModels)
		{
			if (!model)
				continue;

			if (stage == 0)
				PoseController(model).SetWeaponRaised(true);
			else
				PoseController(model).SetWeaponADS(true);
		}

		string next = "pose_raised";
		if (stage == 1)
			next = "pose_aiming";

		GetGame().GetCallqueue().CallLater(Step4a2_PoseShot, 2500, false, next, stage + 1);
	}

	//------------------------------------------------------------------------------------------------
	//! Where the camera and both hands sit relative to the head (head space: x right, y up, z forward).
	protected void PrintHold(IEntity character, string label)
	{
		WP_CameraComponent camera = FindCamera();
		if (!character || !camera)
			return;

		Animation anim = character.GetAnimation();
		vector head[4];
		anim.GetBoneMatrix(anim.GetBoneIndex("Head"), head);
		vector world[4];
		character.GetWorldTransform(world);
		vector headWorld[4];
		Math3D.MatrixMultiply4(world, head, headWorld);

		string line = "[WarPhotographer] SELFTEST hold " + label + ":";
		array<string> bones = {"RightHand", "LeftHand", "RightHandProp"};
		foreach (string bone : bones)
		{
			vector m[4];
			anim.GetBoneMatrix(anim.GetBoneIndex(bone), m);
			vector pos = character.CoordToParent(m[3]);
			line += " " + bone + " " + pos.InvMultiply4(headWorld).ToString();
		}

		line += " camera " + camera.GetOwner().GetOrigin().InvMultiply4(headWorld).ToString();
		Print(line, LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	//! Write every bone's model-space matrix (and the camera's) to $profile:WarPhotographer/<fileName>, for building
	//! animations off the in-game pose (tools/anim). Only with -wpSelfTestPose.
	protected void DumpPose(IEntity character, string fileName)
	{
		WP_CameraComponent camera = FindCamera();
		if (!character || !System.IsCLIParam("wpSelfTestPose"))
			return;

		FileHandle file = FileIO.OpenFile("$profile:WarPhotographer/" + fileName, FileMode.WRITE);
		if (!file)
			return;

		Animation anim = character.GetAnimation();
		array<string> names = {};
		anim.GetBoneNames(names);
		foreach (string name : names)
		{
			vector m[4];
			if (anim.GetBoneMatrix(anim.GetBoneIndex(name), m))
				file.WriteLine(string.Format("%1 %2 %3 %4 %5", name, FormatVec(m[0]), FormatVec(m[1]), FormatVec(m[2]), FormatVec(m[3])));
		}

		if (camera)
		{
			vector world[4];
			character.GetWorldTransform(world);
			vector cam[4];
			camera.GetOwner().GetWorldTransform(cam);
			vector local[4];
			Math3D.MatrixInvMultiply4(world, cam, local);
			file.WriteLine(string.Format("@Camera %1 %2 %3 %4", FormatVec(local[0]), FormatVec(local[1]), FormatVec(local[2]), FormatVec(local[3])));
		}

		file.Close();
		Print("[WarPhotographer] SELFTEST pose dumped to " + fileName, LogLevel.NORMAL);
	}

	//------------------------------------------------------------------------------------------------
	protected static string FormatVec(vector v)
	{
		return string.Format("%1 %2 %3", v[0].ToString(), v[1].ToString(), v[2].ToString());
	}

	//------------------------------------------------------------------------------------------------
	//! The camera is a sidearm: draw it, check it counts as held, then aim down sights and check it is raised.
	protected void Step4b_RaiseCamera()
	{
		WP_CameraComponent camera = FindCamera();
		CharacterControllerComponent controller = GetController();
		if (!camera || !controller)
		{
			Check(false, "camera and character controller for the draw test");
			Step5_Combat();
			return;
		}

		BaseWeaponComponent weapon = BaseWeaponComponent.Cast(camera.GetOwner().FindComponent(BaseWeaponComponent));
		Check(weapon != null, "camera is a weapon item (two-handed sidearm)");
		Step4b1_Draw(0);
	}

	//------------------------------------------------------------------------------------------------
	//! Draw the camera; the character may still be busy (e.g. finishing a gesture), so try a few times.
	protected void Step4b1_Draw(int attempt)
	{
		WP_CameraComponent camera = FindCamera();
		BaseWeaponComponent weapon;
		if (camera)
			weapon = BaseWeaponComponent.Cast(camera.GetOwner().FindComponent(BaseWeaponComponent));

		bool drawn = weapon && GetController().SelectWeapon(weapon);
		if (!drawn && attempt < 5)
		{
			GetGame().GetCallqueue().CallLater(Step4b1_Draw, 1000, false, attempt + 1);
			return;
		}

		Check(drawn, string.Format("draw the camera like a pistol (attempt %1)", attempt + 1));
		// The pose check measures the hold to the millimetre: keep the mouse from turning the view under it
		if (System.IsCLIParam("wpSelfTestPose"))
			GetController().SetDisableViewControls(true);

		GetGame().GetCallqueue().CallLater(Step4c_CheckHeld, 3000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c_CheckHeld()
	{
		WP_CameraComponent camera = FindCamera();
		Check(camera && camera.IsHeld(), "camera counts as held once drawn");
		PrintHold(m_Photographer, "drawn");
		DumpPose(m_Photographer, "pose_drawn.txt");
		GetController().SetInThirdPersonView(true);
		GetGame().GetCallqueue().CallLater(Step4c1_ThirdPersonShot, 1500);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c1_ThirdPersonShot()
	{
		Print("[WarPhotographer] SELFTEST screenshot third person " + System.MakeScreenshot("$profile:WarPhotographer/selftest_third.bmp"), LogLevel.NORMAL);
		GetController().SetWeaponADS(true);
		GetGame().GetCallqueue().CallLater(Step4c1b_ThirdPersonRaised, 1500);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c1b_ThirdPersonRaised()
	{
		Print("[WarPhotographer] SELFTEST screenshot third person raised " + System.MakeScreenshot("$profile:WarPhotographer/selftest_third_raised.bmp"), LogLevel.NORMAL);
		GetController().SetWeaponADS(false);
		GetController().SetInThirdPersonView(false);
		GetGame().GetCallqueue().CallLater(Step4c1c_FirstPerson, 1500);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c1c_FirstPerson()
	{
		Print("[WarPhotographer] SELFTEST screenshot " + System.MakeScreenshot("$profile:WarPhotographer/selftest_held.bmp"), LogLevel.NORMAL);
		GetController().SetWeaponADS(true);
		GetGame().GetCallqueue().CallLater(Step4c2_CheckRaised, 2000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c2_CheckRaised()
	{
		WP_CameraComponent camera = FindCamera();
		Check(camera && camera.IsRaised(), "aiming down sights raises the camera to the eye");
		PrintHold(m_Photographer, "aiming");
		DumpPose(m_Photographer, "pose_aiming.txt");
		if (camera)
			Print(string.Format("[WarPhotographer] SELFTEST raised: lens %1, lens FOV %2, camera FOV %3", WP_LensData.GetName(camera.GetLens()), camera.GetLensFov(), GetGame().GetCameraManager().CurrentCamera().GetVerticalFOV()), LogLevel.NORMAL);
		SightsComponent sights = GetController().GetWeaponManagerComponent().GetCurrentSights();
		if (sights)
			Print(string.Format("[WarPhotographer] SELFTEST sights FOV info %1, fov %2", sights.GetFOVInfo(), sights.GetFOVInfo() != null), LogLevel.NORMAL);

		Print("[WarPhotographer] SELFTEST screenshot " + System.MakeScreenshot("$profile:WarPhotographer/selftest_raised.bmp"), LogLevel.NORMAL);
		// The pose check moves the photographer about, so that run skips the photo look shots
		if (System.IsCLIParam("wpSelfTestPose"))
		{
			Step4c2a_OutsideShot(0);
			return;
		}

		GetGame().GetCallqueue().CallLater(Step4c2a_LookChecks, 1000);
	}

	//------------------------------------------------------------------------------------------------
	//! Photo look: the maths, that the effects loaded, then one screenshot per setting (look_*.bmp) to compare.
	protected void Step4c2a_LookChecks()
	{
		float maxEv = WP_Settings.Get().m_fLookMaxEv;
		Check(WP_PhotoLookParams.ExposureShift(2) == -2 && WP_PhotoLookParams.ExposureShift(-1) == 1, "photo look: 2 stops under darkens by 2, 1 over brightens by 1");
		Check(WP_PhotoLookParams.ExposureShift(100) == -maxEv, "photo look: brightness shift is clamped");

		WP_PhotoLookParams maths = new WP_PhotoLookParams();
		maths.m_iIso = 100;
		float grain100 = maths.GetGrainIntensity();
		maths.m_iIso = 1600;
		Check(maths.GetGrainIntensity() > grain100, "photo look: ISO 1600 is grainier than ISO 100");
		maths.m_fShutterSpeed = 0.125;
		float slowBlur = maths.GetBlurPower();
		maths.m_fShutterSpeed = 0.001;
		Check(maths.GetBlurPower() < slowBlur, "photo look: 1/8 blurs more than 1/1000");

		Check(WP_PhotoLookDriver.GetOnScreen() != null, "photo look is on while the camera is raised");
		string broken = WP_PhotoLookDriver.Get().GetLook().GetBrokenPasses();
		Check(broken.IsEmpty(), "photo look effects load and take their parameters (broken: " + broken + ")");

		Step4c2b_LookShot(0);
	}

	//------------------------------------------------------------------------------------------------
	//! Every shot is metered with the exposure triangle (shutter solved for the aperture and film speed), except
	//! over2 / under2 on purpose and slow_shutter: f/16 at 1/8 can't be exposed correctly in daylight, so that shot
	//! switches the brightness shift off to show the blur. A US soldier stands 3 m in front of the camera for the
	//! aperture shots, so autofocus locks on him and the trees behind show the depth of field. dof_strong
	//! exaggerates the blur to show whether the shader responds at all; dof_slot8 tries vanilla's DOF slot instead
	//! of ours, in case the engine runs only one bokeh pass per camera.
	protected static const ref array<string> LOOK_SHOTS = {"correct", "over2", "under2", "wide_open", "stopped_down", "slow_shutter", "iso1600", "dof_strong", "dof_slot8"};
	protected static const ResourceName NEAR_SUBJECT_PREFAB = "{26A9756790131354}Prefabs/Characters/Factions/BLUFOR/US_Army/Character_US_Rifleman.et";

	protected float m_fLookExposureScale = -1;
	protected float m_fLookDofScale;
	protected int m_iLookPriorityDof;
	protected IEntity m_NearSubject;
	protected static const float NEAR_SUBJECT_DISTANCE = 3;
	protected static const float NEAR_SUBJECT_CHEST = 1.3;
	protected float m_fHeldFocus = -1;

	//------------------------------------------------------------------------------------------------
	//! Put the look tunables back as they were before the look shots, and re-attach the passes if a slot moved.
	protected void RestoreLookSettings()
	{
		WP_Settings settings = WP_Settings.Get();
		if (m_fLookExposureScale < 0)
		{
			m_fLookExposureScale = settings.m_fLookExposureScale;
			m_fLookDofScale = settings.m_fLookDofScale;
			m_iLookPriorityDof = settings.m_iLookPriorityDof;
			return;
		}

		settings.m_fLookExposureScale = m_fLookExposureScale;
		settings.m_fLookDofScale = m_fLookDofScale;
		if (settings.m_iLookPriorityDof != m_iLookPriorityDof)
		{
			settings.m_iLookPriorityDof = m_iLookPriorityDof;
			WP_PhotoLookDriver.Get().GetLook().Clear();
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Index of the shutter stop nearest to a speed in seconds.
	protected int ShutterStop(float seconds)
	{
		return WP_Exposure.FindNearestStop(WP_Exposure.SHUTTER_STOPS, seconds);
	}

	//------------------------------------------------------------------------------------------------
	//! Stand a soldier 3 m in front of the photographer, facing him, and keep the photographer's aim on the
	//! soldier's chest for the aperture shots (the start view pitches up, which put the soldier below the frame).
	protected void SpawnNearSubject()
	{
		if (m_NearSubject)
			return;

		CameraBase view = GetGame().GetCameraManager().CurrentCamera();
		if (!view)
			return;

		vector mat[4];
		view.GetWorldCameraTransform(mat);
		vector flat = Vector(mat[2][0], 0, mat[2][2]).Normalized();
		vector spot = mat[3] + flat * NEAR_SUBJECT_DISTANCE;
		m_NearSubject = Spawn(NEAR_SUBJECT_PREFAB, Ground(spot[0], spot[2]), flat.ToYaw() + 180);
		Check(m_NearSubject != null, string.Format("photo look: spawn a soldier %1 m ahead for the depth-of-field shots", NEAR_SUBJECT_DISTANCE));
		if (!m_NearSubject)
			return;

		GetGame().GetCallqueue().CallLater(AimAtNearSubject, 0, true);
	}

	//------------------------------------------------------------------------------------------------
	//! Every frame while the near subject stands: point the photographer's aim at its chest (like
	//! CharacterCinematicTrack does), since player input would otherwise keep the start pitch.
	protected void AimAtNearSubject()
	{
		CameraBase view = GetGame().GetCameraManager().CurrentCamera();
		CharacterControllerComponent controller = GetController();
		if (!m_NearSubject || !view || !controller)
		{
			GetGame().GetCallqueue().Remove(AimAtNearSubject);
			return;
		}

		vector mat[4];
		view.GetWorldCameraTransform(mat);
		vector chest = m_NearSubject.GetOrigin() + Vector(0, NEAR_SUBJECT_CHEST, 0);
		vector aim[4];
		Math3D.DirectionAndUpMatrix(vector.Direction(mat[3], chest).Normalized(), "0 1 0", aim);
		vector rot[3];
		rot[0] = aim[0];
		rot[1] = aim[1];
		rot[2] = aim[2];
		vector angles = Math3D.MatrixToAngles(rot);
		controller.GetInputContext().SetAimingAngles(Vector(angles[0] * Math.DEG2RAD, angles[1] * Math.DEG2RAD, 0));
	}

	//------------------------------------------------------------------------------------------------
	//! View pitch in degrees (+ = up), for the log.
	protected float GetViewPitch()
	{
		CameraBase view = GetGame().GetCameraManager().CurrentCamera();
		if (!view)
			return 0;

		vector mat[4];
		view.GetWorldCameraTransform(mat);
		vector rot[3];
		rot[0] = mat[0];
		rot[1] = mat[1];
		rot[2] = mat[2];
		return Math3D.MatrixToAngles(rot)[1];
	}

	//------------------------------------------------------------------------------------------------
	//! Set Manual exposure for one look screenshot. The base is ISO 100 at 1/250 with the aperture the meter wants.
	protected void Step4c2b_LookShot(int index)
	{
		RestoreLookSettings();

		WP_CameraComponent camera = FindCamera();
		if (!camera || index >= LOOK_SHOTS.Count())
		{
			if (camera)
				camera.GetExposureState().SetFromValues(WP_EExposureMode.AUTO, 5.6, 0.004, 400);

			GetGame().GetCallqueue().Remove(AimAtNearSubject);
			if (m_NearSubject)
				SCR_EntityHelper.DeleteEntityAndChildren(m_NearSubject);

			GetGame().GetCallqueue().CallLater(Step4c3_Lower, 500);
			return;
		}

		WP_Settings settings = WP_Settings.Get();
		WP_ExposureState state = camera.GetExposureState();
		int last = WP_Exposure.APERTURE_STOPS.Count() - 1;
		int slowest = WP_Exposure.SHUTTER_STOPS.Count() - 1;
		int widest = WP_Exposure.FindNearestStop(WP_Exposure.APERTURE_STOPS, WP_LensData.GetMaxAperture(camera.GetLens()));
		float sceneEv = WP_Exposure.GetCurrentSceneEv();
		int base = ShutterStop(0.004);
		float baseAperture = WP_Exposure.SolveAperture(sceneEv, WP_Exposure.SHUTTER_STOPS[base], 100, 1, 64);
		int ap = WP_Exposure.FindNearestStop(WP_Exposure.APERTURE_STOPS, baseAperture);
		int sh = base;
		int iso = 100;

		// Aperture shots: open up or stop down, and meter the shutter for it
		if (index == 3 || index == 7 || index == 8)
			ap = widest;
		else if (index == 4)
			ap = last;

		// Focus button: held for the first aperture shot (autofocus on the soldier), let go from the next one on, so
		// the rest also check that the focus stays put.
		camera.SetFocusButton(index == 3);
		if (index == 4)
			m_fHeldFocus = camera.GetFocusDistance();

		if (index >= 3 && index <= 8 && index != 5)
		{
			SpawnNearSubject();
			if (index == 6)
				iso = 1600;

			sh = ShutterStop(WP_Exposure.SolveShutter(sceneEv, WP_Exposure.APERTURE_STOPS[ap], iso));
		}

		switch (index) // order of LOOK_SHOTS
		{
			case 1: sh = Math.ClampInt(base + 2, 0, slowest); break;
			case 2: sh = Math.ClampInt(base - 2, 0, slowest); break;
			case 5: sh = slowest; ap = last; settings.m_fLookExposureScale = 0; break;
			case 7: settings.m_fLookDofScale = 8; break;
			case 8:
			{
				settings.m_fLookDofScale = 8;
				settings.m_iLookPriorityDof = 8;
				WP_PhotoLookDriver.Get().GetLook().Clear();
				break;
			}
		}

		state.SetFromValues(WP_EExposureMode.MANUAL, WP_Exposure.APERTURE_STOPS[ap], WP_Exposure.SHUTTER_STOPS[sh], iso);
		GetGame().GetCallqueue().CallLater(Step4c2c_LookScreenshot, 1500, false, index);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c2c_LookScreenshot(int index)
	{
		string name = "look_" + LOOK_SHOTS[index];
		WP_PhotoLookParams look = WP_PhotoLookDriver.GetOnScreen();
		string described = "none";
		if (look)
			described = look.Describe();

		float meter;
		WP_CameraComponent camera = FindCamera();
		if (camera)
			meter = -WP_Exposure.GetExposureError(camera);

		Print(string.Format("[WarPhotographer] SELFTEST %1: %2 | meter %3 EV | screenshot %4", name, described, meter.ToString(-1, 1), System.MakeScreenshot("$profile:WarPhotographer/" + name + ".bmp")), LogLevel.NORMAL);

		// The first aperture shot: autofocus should be on the soldier, not the background
		if (index == 3 && m_NearSubject && camera)
		{
			float focus = camera.GetFocusDistance();
			vector viewMat[4];
			GetGame().GetWorld().GetCurrentCamera(viewMat);
			float toSubject = vector.Distance(viewMat[3], m_NearSubject.GetOrigin() + Vector(0, NEAR_SUBJECT_CHEST, 0));
			Print(string.Format("[WarPhotographer] SELFTEST photo look: view pitch %1 deg, soldier %2 m away, focus %3 m", GetViewPitch().ToString(-1, 1), toSubject.ToString(-1, 1), focus.ToString(-1, 1)), LogLevel.NORMAL);
			Check(focus > 0 && focus < toSubject + 1.5 && camera.IsFocusLocked(), string.Format("photo look: autofocus locks on the soldier %1 m away (focus %2 m)", toSubject.ToString(-1, 1), focus.ToString(-1, 1)));
		}

		// 1 cm of slack rather than exact float equality. The details say why it failed if it does: autofocus back on
		// (the button held again, by input or script) or the lens moved with autofocus off.
		if (index == 4 && camera && WP_Settings.Get().m_bAutofocusNeedsButton)
		{
			float nowFocus = camera.GetFocusDistance();
			bool stayed = !camera.IsAutofocusing() && Math.AbsFloat(nowFocus - m_fHeldFocus) < 0.01;
			Check(stayed, string.Format("focus stays where it was after letting go of the focus button (held %1 m, now %2 m, autofocusing %3, button held %4, subject %5)", m_fHeldFocus.ToString(-1, 2), nowFocus.ToString(-1, 2), camera.IsAutofocusing(), camera.IsFocusButtonHeld(), camera.GetFocusSubject()));
		}
		Step4c2b_LookShot(index + 1);
	}

	protected CameraBase m_OutsideCamera;
	protected int m_iOutsideView;
	protected int m_iProneTicks;
	protected int m_iProneSpot;
	protected vector m_vProneStart;

	//------------------------------------------------------------------------------------------------
	//! Point the outside camera at the photographer's head: front-right three quarters, or the right side.
	protected void AimOutsideCamera()
	{
		if (!m_OutsideCamera || !m_Photographer)
			return;

		vector character[4];
		m_Photographer.GetWorldTransform(character);
		vector head = m_Photographer.GetOrigin() + "0 1.5 0";
		Animation anim = m_Photographer.GetAnimation();
		vector bone[4];
		if (anim && anim.GetBoneMatrix(anim.GetBoneIndex("Head"), bone))
			head = m_Photographer.CoordToParent(bone[3]);

		vector offset = character[0] * 0.9 + character[2] * 1.3;
		if (m_iOutsideView == 1 || m_iOutsideView >= 9)
			offset = character[0] * 1.4 + character[2] * 0.1;

		vector eye = head + offset + "0 0.15 0";
		vector look[4];
		Math3D.DirectionAndUpMatrix((head - eye).Normalized(), "0 1 0", look);
		look[3] = eye;
		m_OutsideCamera.SetWorldTransform(look);
	}

	//------------------------------------------------------------------------------------------------
	//! Pose check: film the photographer from outside while he aims, then go back to his view. Only with -wpSelfTestPose.
	//! Views: 0 front, 1 side, 2 walking, 3 leaning left, 4 leaning right, 5 crouched, 6 crouched leaning left,
	//! 7 crouched leaning right, 8 prone, 9 prone from the side, 10 looking up, 11 looking down (both from the side).
	protected void Step4c2a_OutsideShot(int view)
	{
		CameraManager cameras = GetGame().GetCameraManager();
		if (view >= 12 || !m_Photographer)
		{
			GetGame().GetCallqueue().Remove(Step4c2c_WalkTick);
			GetController().SetDisableViewControls(false);
			GetController().SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOERECTED);
			if (m_OutsideCamera)
				SCR_EntityHelper.DeleteEntityAndChildren(m_OutsideCamera);

			cameras.SetCamera(GetGame().GetPlayerController().GetPlayerCamera());
			GetGame().GetCallqueue().CallLater(Step4c3_Lower, 4000);
			return;
		}

		if (!m_OutsideCamera)
		{
			m_OutsideCamera = CameraBase.Cast(GetGame().SpawnEntity(CameraBase, GetGame().GetWorld()));
			GetGame().GetCallqueue().CallLater(Step4c2c_WalkTick, 0, true);
		}

		if (!m_OutsideCamera)
		{
			Check(false, "pose check: spawn an outside camera");
			GetGame().GetCallqueue().CallLater(Step4c3_Lower, 1000);
			return;
		}

		m_iOutsideView = view;
		AimOutsideCamera();
		m_OutsideCamera.SetVerticalFOV(40);
		cameras.SetCamera(m_OutsideCamera);

		int wait = 1000;
		if (view == 2 || view == 3 || view == 4 || view == 6 || view == 7)
		{
			wait = 1500;
		}
		else if (view == 5)
		{
			wait = 4000;
		}
		else if (view == 8)
		{
			m_vProneStart = m_Photographer.GetOrigin();
			wait = 6000;
		}
		else if (view == 10)
		{
			wait = 5000;
		}
		else if (view == 11)
		{
			wait = 2000;
		}

		GetGame().GetCallqueue().CallLater(Step4c2b_OutsideShotTake, wait, false, view);
	}

	//------------------------------------------------------------------------------------------------
	//! Every frame of the pose check: hold the movement and lean the view calls for, and keep the camera on the head.
	protected void Step4c2c_WalkTick()
	{
		CharacterControllerComponent controller = GetController();
		if (controller)
		{
			if (m_iOutsideView == 2)
				controller.SetMovement(1, "0 0 1");
			else
				controller.SetMovement(0, vector.Zero);

			float lean = 0;
			if (m_iOutsideView == 3 || m_iOutsideView == 6)
				lean = -1;
			else if (m_iOutsideView == 4 || m_iOutsideView == 7)
				lean = 1;

			controller.SetWantedLeaning(lean);

			// Keys and mouse still reach the test window, so hold the view level and the stance each view calls for
			controller.SetDisableViewControls(true);
			vector aim = vector.Zero;
			if (m_iOutsideView == 10)
				aim[1] = 30 * Math.DEG2RAD;
			else if (m_iOutsideView == 11)
				aim[1] = -30 * Math.DEG2RAD;

			controller.GetInputContext().SetAimingAngles(aim);
			ECharacterStance wanted = PoseViewStance(m_iOutsideView);
			if (controller.GetStance() != wanted && !controller.IsChangingStance())
			{
				if (wanted == ECharacterStance.STAND)
				{
					controller.SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOERECTED);
				}
				else if (wanted == ECharacterStance.CROUCH)
				{
					controller.SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOCROUCH);
				}
				else
				{
					// Prone: lower the camera and lie down. The engine refuses prone where it finds no room (slope,
					// trees), so try spots further and further out until one allows it.
					controller.SetWeaponADS(false);
					m_iProneTicks++;
					if (controller.CanChangeStance(ECharacterStanceChange.STANCECHANGE_TOPRONE))
					{
						controller.SetStanceChange(ECharacterStanceChange.STANCECHANGE_TOPRONE);
					}
					else if (m_iProneTicks % 20 == 0)
					{
						m_iProneSpot++;
						vector mat[4];
						m_Photographer.GetWorldTransform(mat);
						float angle = m_iProneSpot * 2.4;
						float radius = 4 * Math.Sqrt(m_iProneSpot);
						vector spot = m_vProneStart + Vector(Math.Cos(angle) * radius, 0, Math.Sin(angle) * radius);
						spot[1] = GetGame().GetWorld().GetSurfaceY(spot[0], spot[2]);
						mat[3] = spot;
						BaseGameEntity body = BaseGameEntity.Cast(m_Photographer);
						if (body)
							body.Teleport(mat);
					}
				}
			}
			else if (controller.GetStance() == wanted && !controller.IsWeaponADS() && !controller.IsChangingStance() && m_iOutsideView != 2)
			{
				controller.SetWeaponADS(true);
			}
		}

		AimOutsideCamera();
	}

	//------------------------------------------------------------------------------------------------
	protected ECharacterStance PoseViewStance(int view)
	{
		if (view >= 10)
			return ECharacterStance.STAND;

		if (view >= 8)
			return ECharacterStance.PRONE;

		if (view >= 5)
			return ECharacterStance.CROUCH;

		return ECharacterStance.STAND;
	}

	//------------------------------------------------------------------------------------------------
	protected int m_iPoseWaits;
	protected void Step4c2b_OutsideShotTake(int view)
	{
		// Not in the stance yet, or the camera is not up yet: give it a little longer
		CharacterControllerComponent controller = GetController();
		bool ready = controller.GetStance() == PoseViewStance(view) && !controller.IsChangingStance() && (controller.IsWeaponADS() || view == 2);
		if (!ready && m_iPoseWaits < 30)
		{
			m_iPoseWaits++;
			int settle = 500;
			if (view >= 8)
				settle = 2500;

			GetGame().GetCallqueue().CallLater(Step4c2b_OutsideShotTake, settle, false, view);
			return;
		}

		// Had to wait: let the pose finish blending in before recording it
		if (m_iPoseWaits > 0)
		{
			m_iPoseWaits = 0;
			GetGame().GetCallqueue().CallLater(Step4c2b_OutsideShotTake, 2000, false, view);
			return;
		}

		array<string> dumps = {"pose_aiming.txt", "", "", "pose_lean_l.txt", "pose_lean_r.txt", "pose_crouch.txt", "pose_cro_lean_l.txt", "pose_cro_lean_r.txt", "pose_prone.txt", "", "pose_up.txt", "pose_down.txt"};
		if (dumps[view] != "")
			DumpPose(m_Photographer, dumps[view]);

		Print(string.Format("[WarPhotographer] SELFTEST pose view %1: stance %2, raised %3, lean %4, aim %5, obstruction %6, prone spot %7", view, controller.GetStance(), controller.IsWeaponADS(), controller.GetCurrentLeanAmount(), controller.GetInputContext().GetAimingAngles(), controller.GetObstructionAlpha(), m_iProneSpot), LogLevel.NORMAL);
		Print("[WarPhotographer] SELFTEST screenshot " + System.MakeScreenshot("$profile:WarPhotographer/pose_face_" + view + ".bmp"), LogLevel.NORMAL);
		Step4c2a_OutsideShot(view + 1);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c3_Lower()
	{
		GetController().SetWeaponADS(false);
		m_iLensShot = 0;
		GetGame().GetCallqueue().CallLater(Step4c4_LensSwap, 1000);
	}

	//------------------------------------------------------------------------------------------------
	//! Change to each carried lens in turn, raise, and check the view's field of view matches a 35mm frame.
	protected void Step4c4_LensSwap()
	{
		WP_CameraComponent camera = FindCamera();
		if (!camera || m_iLensShot >= camera.GetCarriedLenses().Count())
		{
			Step4d_LeverAxis(0);
			return;
		}

		camera.StartLensSwap();
		int delayMs = WP_Settings.Get().m_fLensSwapTime * 1000 + 500;
		GetGame().GetCallqueue().CallLater(Step4c4_LensRaise, delayMs);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c4_LensRaise()
	{
		GetController().SetWeaponADS(true);
		GetGame().GetCallqueue().CallLater(Step4c4_LensShot, 2500);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4c4_LensShot()
	{
		WP_CameraComponent camera = FindCamera();
		if (camera)
		{
			WP_ELens lens = camera.GetLens();
			float expected = WP_LensData.GetVerticalFov(lens);
			float actual = GetGame().GetCameraManager().CurrentCamera().GetVerticalFOV();
			float horizontal = 2 * Math.Atan2(Math.Tan(actual * 0.5 * Math.DEG2RAD) * WP_LensData.FRAME_ASPECT, 1) * Math.RAD2DEG;
			Check(camera.IsRaised() && Math.AbsFloat(actual - expected) < 0.5, string.Format("%1 lens view: vertical FOV %2 (35mm frame %3), frame width %4", WP_LensData.GetName(lens), actual, expected, horizontal));
			Print("[WarPhotographer] SELFTEST screenshot " + System.MakeScreenshot("$profile:WarPhotographer/lens_" + WP_LensData.GetName(lens) + ".bmp"), LogLevel.NORMAL);
			vector sightsMat[4];
			float sightsFov;
			GetController().GetWeaponManagerComponent().GetCurrentSightsCameraTransform(sightsMat, sightsFov);
			SightsComponent sights = GetController().GetWeaponManagerComponent().GetCurrentSights();
			float infoFov = -1;
			if (sights && sights.GetFOVInfo())
				infoFov = sights.GetFOVInfo().GetFOV();
			Print(string.Format("[WarPhotographer] SELFTEST lens FOV detail: lens %1, sights info %2, sights camera %3, first-person setting %4", camera.GetLensFov(), infoFov, sightsFov, GetGame().GetCameraManager().GetFirstPersonFOV()), LogLevel.NORMAL);
		}

		GetController().SetWeaponADS(false);
		m_iLensShot++;
		GetGame().GetCallqueue().CallLater(Step4c4_LensSwap, 1500);
	}

	//------------------------------------------------------------------------------------------------
	//! Find which SetBone angle turns the lever about the vertical, and which way swings the tip out to the right.
	protected void Step4d_LeverAxis(int axis)
	{
		WP_CameraComponent camera = FindCamera();
		if (!camera)
		{
			Step5_Combat();
			return;
		}

		WP_AdvanceLever lever = camera.GetAdvanceLever();
		if (axis == 0)
		{
			Check(lever.IsValid(), "camera model has the advance lever bone");
			if (!lever.IsValid())
			{
				Step5_Combat();
				return;
			}

			lever.SetAngle(0);
			GetGame().GetCallqueue().CallLater(Step4e_LeverRest, 200);
			return;
		}

		WP_AdvanceLever.s_iAxis = axis - 1;
		WP_AdvanceLever.s_fSign = 1;
		lever.SetAngle(90);
		GetGame().GetCallqueue().CallLater(Step4f_LeverRead, 1000, false, axis);
	}

	protected vector m_vLeverRest[4];
	protected int m_iLeverAxisFound = -1;
	protected float m_fLeverSignFound;

	//------------------------------------------------------------------------------------------------
	protected void Step4e_LeverRest()
	{
		FindCamera().GetAdvanceLever().GetBoneMatrix(m_vLeverRest);
		Print(string.Format("[WarPhotographer] SELFTEST lever rest: x %1 y %2 z %3 pos %4", m_vLeverRest[0], m_vLeverRest[1], m_vLeverRest[2], m_vLeverRest[3]), LogLevel.NORMAL);
		Step4d_LeverAxis(1);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step4f_LeverRead(int axis)
	{
		WP_AdvanceLever lever = FindCamera().GetAdvanceLever();
		vector mat[4];
		lever.GetBoneMatrix(mat);

		// Where the lever tip (model -Z from the pivot at rest) points after turning 90 degrees
		vector tip = "0 0 -1";
		vector rotated = mat[0] * (tip * m_vLeverRest[0]) + mat[1] * (tip * m_vLeverRest[1]) + mat[2] * (tip * m_vLeverRest[2]);
		float turned = Math.Atan2(rotated[0], -rotated[2]) * Math.RAD2DEG;
		Print(string.Format("[WarPhotographer] SELFTEST lever angle[%1]=90: tip points %2, turned %3 deg, length %4", axis - 1, rotated, turned, rotated.Length()), LogLevel.NORMAL);

		if (Math.AbsFloat(rotated[1]) < 0.1 && Math.AbsFloat(rotated[0]) > 0.5)
		{
			m_iLeverAxisFound = axis - 1;
			m_fLeverSignFound = 1;
			if (rotated[0] < 0)
				m_fLeverSignFound = -1;
		}

		lever.SetAngle(0);
		if (axis < 3)
		{
			Step4d_LeverAxis(axis + 1);
			return;
		}

		Check(m_iLeverAxisFound >= 0, string.Format("lever turns about the vertical: angle[%1], sign %2", m_iLeverAxisFound, m_fLeverSignFound));
		if (m_iLeverAxisFound >= 0)
		{
			WP_AdvanceLever.s_iAxis = m_iLeverAxisFound;
			WP_AdvanceLever.s_fSign = m_fLeverSignFound;
		}

		Step5_Combat();
	}

	//------------------------------------------------------------------------------------------------
	//! Start a firefight and a blast, then check the event buffer saw shots, hits, deaths and the explosion.
	protected void Step5_Combat()
	{
		m_fCombatStart = GetGame().GetWorld().GetWorldTime();
		vector p = m_Photographer.GetOrigin();
		Check(Spawn("{84E5BBAB25EA23E5}Prefabs/Groups/BLUFOR/Group_US_FireTeam.et", Ground(p[0] - 30, p[2] + 60), 90) != null, "spawn US AI fire team");
		Check(Spawn("{E552DABF3636C2AD}Prefabs/Groups/OPFOR/Group_USSR_RifleSquad.et", Ground(p[0] + 30, p[2] + 60), 270) != null, "spawn USSR AI squad");

		IEntity dummy = Spawn(SUBJECT_PREFAB, Ground(p[0] + 15, p[2] - 15));
		Check(dummy != null, "spawn blast dummy");
		if (dummy)
			Check(Spawn("{2F690C7C59FB4DBF}Prefabs/Weapons/Warheads/Explosions/Explosion_Tnt_Small.et", dummy.GetOrigin() + "1.5 0.3 0") != null, "spawn small TNT explosion");

		GetGame().GetCallqueue().CallLater(Step6_CheckEvents, 40000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Step6_CheckEvents()
	{
		WP_EventBuffer buffer = WP_EventBuffer.Get();
		int shots = buffer.CountEvents(WP_EEventType.SHOT, m_fCombatStart);
		int hits = buffer.CountEvents(WP_EEventType.HIT, m_fCombatStart);
		int deaths = buffer.CountEvents(WP_EEventType.DEATH, m_fCombatStart);
		int blasts = buffer.CountEvents(WP_EEventType.EXPLOSION, m_fCombatStart);
		Print(string.Format("[WarPhotographer] SELFTEST events in 40 s: %1 shots, %2 hits, %3 deaths, %4 explosions", shots, hits, deaths, blasts), LogLevel.NORMAL);
		// Informational only: whether the AI squads find each other and the blast hurts the dummy varies run to run.
		if (shots + hits + deaths + blasts == 0)
			Print("[WarPhotographer] SELFTEST NOTE no combat events seen; check the hooks by hand", LogLevel.WARNING);
		Finish();
	}

	//------------------------------------------------------------------------------------------------
	protected void Close()
	{
		GetGame().RequestClose();
	}

	//------------------------------------------------------------------------------------------------
	protected void Finish()
	{
		if (m_iFailures == 0)
			Print("[WarPhotographer] SELFTEST DONE: all checks passed", LogLevel.NORMAL);
		else
			Print(string.Format("[WarPhotographer] SELFTEST DONE: %1 failures", m_iFailures), LogLevel.ERROR);

		if (!System.IsCLIParam("wpSelfTestStay"))
			GetGame().GetCallqueue().CallLater(Close, 2000);
	}
}
#endif
