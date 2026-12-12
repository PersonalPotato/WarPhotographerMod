// War Photographer: takes the real photo at the shutter, on the photographer's own machine.
// Owned by: Capture.
//
// Camera calls Capture() in the same frame it reads the camera transform for the shutter request, so the picture and
// the score describe the same instant. Then:
//   1. hide the viewfinder overlay (WP_Viewfinder.SetHiddenForCapture) and the game HUD; the photo look stays on
//   2. next frame (UI visibility applies a frame late), System.MakeScreenshot to shots/raw_<shotId>.bmp
//   3. once the file exists and stops growing, bring the overlay and HUD back (2 to 4 frames in all: the SLR's
//      mirror blackout)
//   4. in the background, a few ms per frame: crop the film frame (WP_FilmFrame.GetRect with the shot's orientation),
//      shrink to m_iPhotoWidth x m_iPhotoHeight (swapped for portrait), give it
//      the film stock look (WP_FilmLookJob), write shots/<shotId>.dds as BC1, then a
//      <shotId>.done marker, and delete the raw BMP
//   5. GetOnShotReady() fires with (shotId, path)
// Shot ids are this machine's own; the shutter request carries them so the photo id can be matched later (plan
// step 3). Nothing in scoring or filing waits on any of this: a shot with no image falls back to the captioned frame.
// Client-only: Capture() refuses on a headless server (System.IsConsoleApp).

void WP_ShotReady(int shotId, string path);
typedef func WP_ShotReady;

class WP_CaptureShot
{
	int m_iShotId;
	bool m_bPortrait;
	string m_sRawName;		//!< path without ".bmp", for MakeScreenshot (which always appends it)
	string m_sRawPath;		//!< the file MakeScreenshot actually writes
	string m_sImagePath;
	string m_sDonePath;
}

class WP_CaptureService
{
	protected static ref WP_CaptureService s_Instance;
	protected static BaseWorld s_World;

	protected string m_sFolder;
	protected int m_iNextShotId = 1;
	protected bool m_bCaptureWorks = true;	//!< false once a screenshot never appeared on this machine
	protected bool m_bTicking;

	// The grab (one at a time)
	protected ref WP_CaptureShot m_Grabbing;
	protected bool m_bScreenshotRequested;
	protected int m_iGrabStarted;
	protected int m_iLastSize = -1;
	protected bool m_bHidHud;
	//! Top-level UI widgets this grab hid (hints, menus such as the Game Master editor, the HUD layer), shown again after.
	protected ref array<Widget> m_aHiddenUi = {};
	//! Bisecting on the PC: -wpCaptureHideIdx=0,2 hides only those top-level widgets (index among all workspace
	//! children, as the debug log lists them). Empty = all.
	protected ref array<int> m_aHideOnlyIdx = {};
	//! The Game Master editor's own "hide interface" (entity browser, weather panel, icons, compass), if this grab used it.
	protected SCR_MenuEditorComponent m_HiddenEditorMenu;
	//! World frame the UI was hidden on. The screenshot waits m_iCaptureHideFrames frames after it, because a widget
	//! hidden this frame can still be in the frame the engine grabs (PC run 2: viewfinder lines, name tags, GM panels).
	protected int m_iHideFrame;
	protected int m_iHideStarted;
	//! Ticks of this service since the hide. World frame numbers run faster than rendered frames (PC run 3: +2 in
	//! 9 ms at 140 fps), so the wait counts our own ticks and milliseconds as well.
	protected int m_iHideTicks;
	protected int m_iHideFramesWanted;
	protected int m_iHideTicksWanted;
	protected int m_iHideMsWanted;

	// Background processing (one shot at a time, the rest queue)
	protected ref array<ref WP_CaptureShot> m_aQueue = {};
	protected ref WP_CaptureShot m_Processing;
	protected ref WP_BmpReader m_Reader;
	protected ref WP_ImageScaleJob m_ScaleJob;
	protected ref WP_FilmLookJob m_FilmJob;
	protected ref WP_DdsWriteJob m_WriteJob;
	protected ref WP_Image m_ScaledImage;
	protected int m_iProcessStarted;

	protected ref map<int, string> m_mReady = new map<int, string>();
	protected ref map<int, int> m_mPhotoOfShot = new map<int, int>();	//!< shot id -> photo id, from the shutter result
	protected ref set<int> m_sRefused = new set<int>();					//!< shots the server refused: no photo, drop the image
	protected ref ScriptInvokerBase<WP_ShotReady> m_OnShotReady = new ScriptInvokerBase<WP_ShotReady>();

	//------------------------------------------------------------------------------------------------
	//! The service for this world. Statics survive between Workbench play sessions, so a new world starts fresh.
	static WP_CaptureService Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_World != world)
		{
			if (s_Instance)
				s_Instance.Shutdown();

			s_World = world;
			s_Instance = new WP_CaptureService();
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	void WP_CaptureService()
	{
		WP_Settings settings = WP_Settings.Get();
		m_sFolder = settings.m_sCaptureFolder + "/shots";
		FileIO.MakeDirectory("$profile:WarPhotographer");
		FileIO.MakeDirectory(settings.m_sCaptureFolder);
		FileIO.MakeDirectory(m_sFolder);
		DeleteOldShots();
	}

	//------------------------------------------------------------------------------------------------
	//! Take the photo for a shutter press now. Returns the shot id, or -1 if no image will be made for this shot
	//! (capture off, not working on this machine, a headless server, or a grab or queue already full).
	int Capture(bool portrait)
	{
		WP_Settings settings = WP_Settings.Get();
		if (!settings.m_bCaptureEnabled || !m_bCaptureWorks || System.IsConsoleApp())
			return -1;

		if (m_Grabbing)
		{
			WP_Log.Debug("Capture: still grabbing the last shot, no image for this one");
			return -1;
		}

		if (m_aQueue.Count() >= settings.m_iCaptureQueueMax)
		{
			WP_Log.Debug("Capture: queue full, no image for this shot");
			return -1;
		}

		WP_CaptureShot shot = new WP_CaptureShot();
		shot.m_iShotId = m_iNextShotId;
		m_iNextShotId++;
		shot.m_bPortrait = portrait;
		shot.m_sRawName = string.Format("%1/raw_%2", m_sFolder, shot.m_iShotId);
		shot.m_sRawPath = shot.m_sRawName + ".bmp";
		shot.m_sImagePath = string.Format("%1/%2.dds", m_sFolder, shot.m_iShotId);
		shot.m_sDonePath = string.Format("%1/%2.done", m_sFolder, shot.m_iShotId);
		FileIO.DeleteFile(shot.m_sRawPath);
		FileIO.DeleteFile(shot.m_sDonePath);

		m_Grabbing = shot;
		m_bScreenshotRequested = false;
		m_iLastSize = -1;
		HideOverlay();
		m_iHideFrame = GetFrameNumber();
		m_iHideStarted = System.GetTickCount();
		m_iHideTicks = 0;
		ReadHideWait();
		StartTicking();
		return shot.m_iShotId;
	}

	//------------------------------------------------------------------------------------------------
	//! (shotId, path) once a shot's image file is complete on this machine.
	ScriptInvokerBase<WP_ShotReady> GetOnShotReady()
	{
		return m_OnShotReady;
	}

	//------------------------------------------------------------------------------------------------
	//! Path of a finished shot's image, or empty if it isn't ready (or never will be).
	string GetImagePath(int shotId)
	{
		string path;
		m_mReady.Find(shotId, path);
		return path;
	}

	//------------------------------------------------------------------------------------------------
	//! The server's answer to a shutter press, from the shutter result (Network). photoId 0: the shot was refused, so
	//! its image is dropped. Otherwise the image is registered for that photo (WP_PhotoThumbnail) as soon as it is
	//! ready, so the contact sheet and front page show it.
	void LinkShot(int shotId, int photoId)
	{
		if (shotId <= 0)
			return;

		if (photoId <= 0)
		{
			m_sRefused.Insert(shotId);
			string refusedPath;
			if (m_mReady.Find(shotId, refusedPath))
			{
				m_mReady.Remove(shotId);
				FileIO.DeleteFile(refusedPath);
			}

			return;
		}

		m_mPhotoOfShot.Set(shotId, photoId);
		string path;
		if (m_mReady.Find(shotId, path))
			RegisterImage(shotId, photoId, path);
	}

	//------------------------------------------------------------------------------------------------
	//! The shot whose image belongs to photoId on this machine, 0 if none (Capture upload).
	int GetShotOfPhoto(int photoId)
	{
		if (photoId <= 0)
			return 0;

		foreach (int shotId, int linkedPhotoId : m_mPhotoOfShot)
		{
			if (linkedPhotoId == photoId)
				return shotId;
		}

		return 0;
	}

	//------------------------------------------------------------------------------------------------
	//! True while shotId is still being grabbed or processed, so its image may yet appear.
	bool IsShotInProgress(int shotId)
	{
		if (m_Grabbing && m_Grabbing.m_iShotId == shotId)
			return true;

		if (m_Processing && m_Processing.m_iShotId == shotId)
			return true;

		foreach (WP_CaptureShot queued : m_aQueue)
		{
			if (queued.m_iShotId == shotId)
				return true;
		}

		return false;
	}

	//------------------------------------------------------------------------------------------------
	//! Folder of this session's shot images (wire copies for uploads go here too).
	string GetFolder()
	{
		return m_sFolder;
	}

	//------------------------------------------------------------------------------------------------
	//! Photo id this machine's shot became, or 0 if not known (yet).
	int GetPhotoId(int shotId)
	{
		int photoId;
		m_mPhotoOfShot.Find(shotId, photoId);
		return photoId;
	}

	//------------------------------------------------------------------------------------------------
	protected void RegisterImage(int shotId, int photoId, string path)
	{
		WP_PhotoThumbnail.Register(photoId, path);
		WP_Log.Debug(string.Format("Capture: shot %1 is photo #%2: %3", shotId, photoId, path));
	}

	//------------------------------------------------------------------------------------------------
	//! False once a screenshot failed to appear on this machine; later shots then make no image.
	bool CanCapture()
	{
		return m_bCaptureWorks && !System.IsConsoleApp();
	}

	//------------------------------------------------------------------------------------------------
	protected void StartTicking()
	{
		if (m_bTicking)
			return;

		m_bTicking = true;
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void Shutdown()
	{
		if (m_bTicking)
			GetGame().GetCallqueue().Remove(Tick);

		m_bTicking = false;
		if (m_Reader)
			m_Reader.Close();

		if (m_Grabbing)
			ShowOverlay();
	}

	//------------------------------------------------------------------------------------------------
	protected void Tick()
	{
		if (m_Grabbing)
			StepGrab();

		if (m_Processing || !m_aQueue.IsEmpty())
			StepProcess(WP_Settings.Get().m_iCaptureSliceMs);

		if (!m_Grabbing && !m_Processing && m_aQueue.IsEmpty())
		{
			GetGame().GetCallqueue().Remove(Tick);
			m_bTicking = false;
		}
	}

	//------------------------------------------------------------------------------------------------
	// The grab
	//------------------------------------------------------------------------------------------------
	protected void HideOverlay()
	{
		WP_Viewfinder.SetHiddenForCapture(true);

		m_bHidHud = false;
		SCR_HUDManagerComponent hud = GetGame().GetHUDManager();
		if (hud && hud.IsVisible())
		{
			hud.SetVisible(false);
			m_bHidHud = true;
		}

		// The HUD manager doesn't own everything on screen: the hint box (our own score hint after the last shot), open
		// menus such as the Game Master editor and other mods' widgets sit straight under the workspace. Hide every
		// visible top-level widget and remember which, so only those come back.
		m_aHiddenUi.Clear();
		if (!WP_Settings.Get().m_bCaptureHideAllUi)
			return;

		// The Game Master editor fades most of its UI by opacity, not visibility, so use its own hide, instantly
		m_HiddenEditorMenu = null;
		SCR_MenuEditorComponent editorMenu = SCR_MenuEditorComponent.Cast(SCR_BaseEditorComponent.GetInstance(SCR_MenuEditorComponent));
		if (editorMenu)
			WP_Log.Debug(string.Format("Capture: GM editor menu component found, menu %1, visible %2", editorMenu.GetMenu() != null, editorMenu.IsVisible()));

		if (editorMenu && editorMenu.GetMenu() && editorMenu.IsVisible())
		{
			editorMenu.SetVisible(false, true);
			m_HiddenEditorMenu = editorMenu;
		}

		ReadHideFilter();
		HideTopLevelWidgets(true);
	}

	//------------------------------------------------------------------------------------------------
	protected void ReadHideFilter()
	{
		m_aHideOnlyIdx.Clear();
		string value;
		if (!System.GetCLIParam("wpCaptureHideIdx", value))
			return;

		array<string> parts = {};
		value.Split(",", parts, true);
		foreach (string part : parts)
		{
			m_aHideOnlyIdx.Insert(part.ToInt());
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Hide every visible child of the workspace and remember it. Called again on each frame of the wait, so a widget
	//! that shows itself mid-grab (a new hint, a name tag layer) is caught too.
	protected void HideTopLevelWidgets(bool log = false)
	{
		WorkspaceWidget workspace = GetGame().GetWorkspace();
		if (!workspace)
			return;

		int index = 0;
		Widget child = workspace.GetChildren();
		while (child)
		{
			// Never hide the world view (top-level #0 on the PC, a RenderTargetWidget): with it hidden the engine keeps
			// presenting the last frame, UI and all, and the screenshot grabs that frozen frame (PC bisect, 10 Dec).
			// Hiding the whole workspace crashed the game, so that's out too.
			bool worldView = RenderTargetWidget.Cast(child) != null;
			bool wanted = !worldView && (m_aHideOnlyIdx.IsEmpty() || m_aHideOnlyIdx.Contains(index));
			bool hide = wanted && child.IsVisible();
			if (log)
			{
				WP_Log.Debug(string.Format("Capture: top-level #%1 name '%2' type %3 z %4 visible %5 hide %6",
					index, child.GetName(), child.ClassName(), child.GetZOrder(), child.IsVisible(), hide));
			}

			if (hide)
			{
				child.SetVisible(false);
				m_aHiddenUi.Insert(child);
			}
			child = child.GetSibling();
			index++;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The wait between hiding the UI and the screenshot, from WP_Settings. Launch parameters -wpCaptureHideMs=,
	//! -wpCaptureHideTicks= and -wpCaptureHideFrames= override it, to tune on a PC without a rebuild.
	protected void ReadHideWait()
	{
		WP_Settings settings = WP_Settings.Get();
		m_iHideMsWanted = settings.m_iCaptureHideMs;
		m_iHideTicksWanted = settings.m_iCaptureHideTicks;
		m_iHideFramesWanted = settings.m_iCaptureHideFrames;

		string value;
		if (System.GetCLIParam("wpCaptureHideMs", value))
			m_iHideMsWanted = value.ToInt();
		if (System.GetCLIParam("wpCaptureHideTicks", value))
			m_iHideTicksWanted = value.ToInt();
		if (System.GetCLIParam("wpCaptureHideFrames", value))
			m_iHideFramesWanted = value.ToInt();
	}

	//------------------------------------------------------------------------------------------------
	protected int GetFrameNumber()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!world)
			return 0;

		return world.GetFrameNumber();
	}

	//------------------------------------------------------------------------------------------------
	protected void ShowOverlay()
	{
		foreach (Widget hidden : m_aHiddenUi)
		{
			if (hidden)
				hidden.SetVisible(true);
		}
		m_aHiddenUi.Clear();

		if (m_HiddenEditorMenu)
			m_HiddenEditorMenu.SetVisible(true, true);
		m_HiddenEditorMenu = null;

		WP_Viewfinder.SetHiddenForCapture(false);

		SCR_HUDManagerComponent hud = GetGame().GetHUDManager();
		if (hud && m_bHidHud)
			hud.SetVisible(true);

		m_bHidHud = false;
	}

	//------------------------------------------------------------------------------------------------
	protected void StepGrab()
	{
		// Wait a couple of frames after hiding, so the frame the engine grabs was drawn without the UI. Keep hiding
		// anything that shows itself meanwhile.
		if (!m_bScreenshotRequested)
		{
			WP_Settings settings = WP_Settings.Get();
			m_iHideTicks++;
			int hideMs = System.GetTickCount() - m_iHideStarted;
			int hideFrames = GetFrameNumber() - m_iHideFrame;
			bool waited = hideFrames >= m_iHideFramesWanted && m_iHideTicks > m_iHideTicksWanted && hideMs >= m_iHideMsWanted;
			if (!waited && hideMs < settings.m_iCaptureHideMaxMs)
			{
				if (settings.m_bCaptureHideAllUi)
					HideTopLevelWidgets();

				SCR_HUDManagerComponent hud = GetGame().GetHUDManager();
				if (hud && hud.IsVisible())
				{
					hud.SetVisible(false);
					m_bHidHud = true;
				}
				return;
			}

			WP_Log.Debug(string.Format("Capture: shot %1 grab after %2 ticks, %3 world frames, %4 ms; hid %5 top-level widgets, GM editor UI hidden %6",
				m_Grabbing.m_iShotId, m_iHideTicks, hideFrames, hideMs, m_aHiddenUi.Count(), m_HiddenEditorMenu != null));

			m_bScreenshotRequested = true;
			m_iGrabStarted = System.GetTickCount();
			if (!System.MakeScreenshot(m_Grabbing.m_sRawName))
				EndGrab(false, "MakeScreenshot refused the path " + m_Grabbing.m_sRawName);

			return;
		}

		int size = FileSize(m_Grabbing.m_sRawPath);
		if (size > 0 && size == m_iLastSize)
		{
			EndGrab(true, string.Empty);
			return;
		}

		m_iLastSize = size;
		if (System.GetTickCount() - m_iGrabStarted > WP_Settings.Get().m_iCaptureFileWaitMs)
			EndGrab(false, "the screenshot file never appeared");
	}

	//------------------------------------------------------------------------------------------------
	protected void EndGrab(bool ok, string why)
	{
		ShowOverlay();

		if (ok)
		{
			WP_Log.Debug(string.Format("Capture: shot %1 grabbed in %2 ms", m_Grabbing.m_iShotId, System.GetTickCount() - m_iGrabStarted));
			m_aQueue.Insert(m_Grabbing);
		}
		else
		{
			// Most likely a platform that can't write screenshots: stop trying, shots keep their captioned frame
			m_bCaptureWorks = false;
			WP_Log.Warning("Capture: no image for this or later shots on this machine: " + why);
		}

		m_Grabbing = null;
	}

	//------------------------------------------------------------------------------------------------
	// Background processing
	//------------------------------------------------------------------------------------------------
	protected void StepProcess(int budgetMs)
	{
		if (!m_Processing)
		{
			m_Processing = m_aQueue[0];
			m_aQueue.RemoveOrdered(0);
			m_iProcessStarted = System.GetTickCount();
			if (!StartScale())
			{
				FinishShot(false);
				return;
			}
		}

		if (m_ScaleJob)
		{
			if (!m_ScaleJob.Step(budgetMs))
				return;

			m_Reader.Close();
			if (m_ScaleJob.HasFailed())
			{
				m_ScaleJob = null;
				FinishShot(false);
				return;
			}

			m_ScaledImage = m_ScaleJob.GetImage();
			m_ScaleJob = null;
			if (WP_Settings.Get().m_bFilmLook)
				m_FilmJob = new WP_FilmLookJob(m_ScaledImage);
			else
				StartWrite();

			return;
		}

		if (m_FilmJob)
		{
			if (!m_FilmJob.Step(budgetMs))
				return;

			m_FilmJob = null;
			StartWrite();
			return;
		}

		if (m_WriteJob && m_WriteJob.Step(budgetMs))
		{
			bool written = !m_WriteJob.HasFailed();
			m_WriteJob = null;
			FinishShot(written);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void StartWrite()
	{
		m_WriteJob = new WP_DdsWriteJob(m_ScaledImage, m_Processing.m_sImagePath, WP_EDdsFormat.BC1);
		m_ScaledImage = null;
	}

	//------------------------------------------------------------------------------------------------
	protected bool StartScale()
	{
		m_Reader = new WP_BmpReader();
		if (!m_Reader.Open(m_Processing.m_sRawPath))
			return false;

		// Crop exactly at the frame lines, sized from the BMP itself (in a window it isn't the monitor's size)
		int cropX;
		int cropY;
		int cropW;
		int cropH;
		WP_FilmFrame.GetRect(m_Processing.m_bPortrait, m_Reader.GetWidth(), m_Reader.GetHeight(), cropX, cropY, cropW, cropH);

		WP_Settings settings = WP_Settings.Get();
		int dstW = settings.m_iPhotoWidth;
		int dstH = settings.m_iPhotoHeight;
		if (m_Processing.m_bPortrait)
		{
			dstW = settings.m_iPhotoHeight;
			dstH = settings.m_iPhotoWidth;
		}

		m_ScaleJob = new WP_ImageScaleJob(m_Reader, cropX, cropY, cropW, cropH, dstW, dstH, settings.m_iCaptureSamples);
		return true;
	}

	//------------------------------------------------------------------------------------------------
	protected void FinishShot(bool ok)
	{
		if (m_Reader)
			m_Reader.Close();

		m_Reader = null;

		if (!WP_Settings.Get().m_bCaptureKeepRaw)
			FileIO.DeleteFile(m_Processing.m_sRawPath);

		int shotId = m_Processing.m_iShotId;
		string path = m_Processing.m_sImagePath;
		string donePath = m_Processing.m_sDonePath;
		int took = System.GetTickCount() - m_iProcessStarted;
		m_Processing = null;

		if (!ok)
		{
			WP_Log.Warning(string.Format("Capture: shot %1 could not be processed; it keeps the captioned frame", shotId));
			FileIO.DeleteFile(path);
			return;
		}

		// The marker goes last, so a half-written image is never taken for a finished one
		FileHandle done = FileIO.OpenFile(donePath, FileMode.WRITE);
		if (done)
		{
			done.WriteLine(path);
			done.Close();
		}

		if (m_sRefused.Contains(shotId))
		{
			FileIO.DeleteFile(path);
			FileIO.DeleteFile(donePath);
			return;
		}

		m_mReady.Set(shotId, path);
		WP_Log.Debug(string.Format("Capture: shot %1 ready in %2 ms: %3", shotId, took, path));
		m_OnShotReady.Invoke(shotId, path);

		int photoId;
		if (m_mPhotoOfShot.Find(shotId, photoId))
			RegisterImage(shotId, photoId, path);
	}

	//------------------------------------------------------------------------------------------------
	// Files
	//------------------------------------------------------------------------------------------------
	protected int FileSize(string path)
	{
		FileHandle file = FileIO.OpenFile(path, FileMode.READ);
		if (!file)
			return -1;

		int size = file.GetLength();
		file.Close();
		return size;
	}

	//------------------------------------------------------------------------------------------------
	//! Shot ids restart every session, so the last session's files go. (The gallery keeps its own copies once
	//! uploads exist, plan step 4.)
	protected void DeleteOldShots()
	{
		array<string> files = {};
		FileIO.FindFiles(files.Insert, m_sFolder, ".dds");
		FileIO.FindFiles(files.Insert, m_sFolder, ".bmp");
		FileIO.FindFiles(files.Insert, m_sFolder, ".done");
		foreach (string file : files)
		{
			FileIO.DeleteFile(file);
		}

		if (!files.IsEmpty())
			WP_Log.Debug(string.Format("Capture: removed %1 files from the last session", files.Count()));
	}
}
