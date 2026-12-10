// War Photographer: format test for real photo capture. Diag builds only, and only with the -wpCaptureSpike flag.
// Owned by: Capture.
//
// Answers the one question the capture plan hangs on: can the game show a BC1 (DXT1) DDS written to $profile at
// runtime? It runs the whole pipeline once and logs how long each step took:
//   1. System.MakeScreenshot to a BMP, then wait for the file to finish
//   2. read the BMP, crop the centre 3:2 at full height, shrink to m_iPhotoWidth x m_iPhotoHeight
//   3. write spike_bc1.dds, spike_rgba.dds (uncompressed, the known-good fallback) and spike_bc1_512.dds (square,
//      power of two, in case the loader wants that)
//   4. load each one into an ImageWidget with LoadImageTexture(fromLocalStorage = true) and show them on screen
//   5. screenshot the screen to spike_shown.bmp so a person can check the pictures (right colours, not upside down)
//   6. take a landscape and a portrait shot through WP_CaptureService, the way the shutter does, and show both
//      (spike_service.bmp)
// Every check prints "[WarPhotographer] CAPTURESPIKE PASS/FAIL ...", and the last line "CAPTURESPIKE DONE ...".
// Files go to $profile:WarPhotographer/capture/spike/.
//
// Start: tools/run_playtest.ps1 -CaptureSpike (or launch with -wpCaptureSpike). Add -wpSelfTestStay to keep the game
// open afterwards.

#ifdef ENABLE_DIAG
class WP_CaptureSpike
{
	protected static const string RAW_NAME = "raw";
	protected static const string RAW = "raw.bmp";
	protected static const string BC1 = "spike_bc1.dds";
	protected static const string RGBA = "spike_rgba.dds";
	protected static const string BC1_SQUARE = "spike_bc1_512.dds";
	protected static const string SHOWN_NAME = "spike_shown";
	protected static const string SHOWN = "spike_shown.bmp";
	protected static const int FILE_WAIT_MS = 10000;
	protected static const int SERVICE_WAIT_MS = 30000;
	protected static const string SERVICE_SHOWN_NAME = "spike_service";

	protected static ref WP_CaptureSpike s_Spike;

	protected string m_sFolder;
	protected int m_iFailures;
	protected int m_iStageStart;
	protected int m_iWaitStart;
	protected int m_iLastSize = -1;
	protected int m_iStage;
	protected int m_iStageFrames;

	protected ref WP_BmpReader m_Reader;
	protected ref WP_ImageScaleJob m_ScaleJob;
	protected ref WP_Image m_Square;
	protected ref WP_DdsWriteJob m_WriteJob;
	protected ref array<string> m_aTimings = {};
	protected Widget m_wRoot;
	protected ref array<int> m_aServiceShots = {};
	protected ref array<string> m_aServicePaths = {};
	protected int m_iServiceStart;

	//------------------------------------------------------------------------------------------------
	static void Start()
	{
		s_Spike = new WP_CaptureSpike();
		s_Spike.Begin();
	}

	//------------------------------------------------------------------------------------------------
	protected string PathOf(string file)
	{
		return m_sFolder + "/" + file;
	}

	//------------------------------------------------------------------------------------------------
	protected void Check(bool ok, string what)
	{
		if (ok)
		{
			Print("[WarPhotographer] CAPTURESPIKE PASS " + what, LogLevel.NORMAL);
		}
		else
		{
			Print("[WarPhotographer] CAPTURESPIKE FAIL " + what, LogLevel.ERROR);
			m_iFailures++;
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void Timing(string what)
	{
		string line = string.Format("%1: %2 ms over %3 frames", what, System.GetTickCount() - m_iStageStart, m_iStageFrames);
		m_aTimings.Insert(line);
		Print("[WarPhotographer] CAPTURESPIKE TIME " + line, LogLevel.NORMAL);
		m_iStageStart = System.GetTickCount();
		m_iStageFrames = 0;
	}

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
	protected void Begin()
	{
		m_sFolder = WP_Settings.Get().m_sCaptureFolder + "/spike";
		FileIO.MakeDirectory("$profile:WarPhotographer");
		FileIO.MakeDirectory(WP_Settings.Get().m_sCaptureFolder);
		FileIO.MakeDirectory(m_sFolder);
		FileIO.DeleteFile(PathOf(RAW));
		FileIO.DeleteFile(PathOf(SHOWN));

		// The BMP header is the truth for the size: windowed, GetNativeResolution reports the monitor, not the window
		int width;
		int height;
		System.GetNativeResolution(width, height);
		Print(string.Format("[WarPhotographer] CAPTURESPIKE native resolution %1x%2, folder %3", width, height, m_sFolder), LogLevel.NORMAL);

		m_iStageStart = System.GetTickCount();
		// MakeScreenshot always appends ".bmp", so pass the name without it
		Check(System.MakeScreenshot(PathOf(RAW_NAME)), "MakeScreenshot accepted the path");
		m_iWaitStart = System.GetTickCount();
		m_iStage = 1;
		GetGame().GetCallqueue().CallLater(Tick, 0, true);
	}

	//------------------------------------------------------------------------------------------------
	protected void Tick()
	{
		m_iStageFrames++;
		int slice = WP_Settings.Get().m_iCaptureSliceMs;

		switch (m_iStage)
		{
			case 1:
				WaitForRaw();
				break;

			case 2:
				if (m_ScaleJob.Step(slice))
					AfterScale();
				break;

			case 3:
				if (m_WriteJob.Step(slice))
					AfterWrite(BC1, "BC1 960x640", WP_EDdsFormat.RGBA, RGBA, m_ScaleJob.GetImage());
				break;

			case 4:
				if (m_WriteJob.Step(slice))
					AfterWrite(RGBA, "RGBA 960x640", WP_EDdsFormat.BC1, BC1_SQUARE, m_Square);
				break;

			case 5:
				if (m_WriteJob.Step(slice))
				{
					AfterWrite(BC1_SQUARE, "BC1 512x512", WP_EDdsFormat.BC1, string.Empty, null);
					Show();
				}
				break;
		}
	}

	//------------------------------------------------------------------------------------------------
	//! The screenshot is written a few frames after the call. Wait until the file exists and its size stops changing.
	protected void WaitForRaw()
	{
		int size = FileSize(PathOf(RAW));
		if (size > 0 && size == m_iLastSize)
		{
			Check(true, string.Format("screenshot file written, %1 bytes", size));
			Timing("screenshot to file");
			StartScale();
			return;
		}

		m_iLastSize = size;
		if (System.GetTickCount() - m_iWaitStart > FILE_WAIT_MS)
		{
			Check(false, "screenshot file appeared within 10 s");
			Finish();
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void StartScale()
	{
		m_Reader = new WP_BmpReader();
		bool opened = m_Reader.Open(PathOf(RAW));
		Check(opened, "BMP header read");
		if (!opened)
		{
			Finish();
			return;
		}

		Print("[WarPhotographer] CAPTURESPIKE BMP " + m_Reader.Describe(), LogLevel.NORMAL);

		// Centre 3:2 at full height (or full width on a screen narrower than 3:2)
		int srcW = m_Reader.GetWidth();
		int srcH = m_Reader.GetHeight();
		int cropH = srcH;
		int cropW = srcH * 3 / 2;
		if (cropW > srcW)
		{
			cropW = srcW;
			cropH = srcW * 2 / 3;
		}

		int cropX = (srcW - cropW) / 2;
		int cropY = (srcH - cropH) / 2;
		Print(string.Format("[WarPhotographer] CAPTURESPIKE crop %1x%2 at %3,%4", cropW, cropH, cropX, cropY), LogLevel.NORMAL);

		WP_Settings settings = WP_Settings.Get();
		m_ScaleJob = new WP_ImageScaleJob(m_Reader, cropX, cropY, cropW, cropH, settings.m_iPhotoWidth, settings.m_iPhotoHeight, settings.m_iCaptureSamples);
		m_iStage = 2;
	}

	//------------------------------------------------------------------------------------------------
	protected void AfterScale()
	{
		m_Reader.Close();
		Check(!m_ScaleJob.HasFailed(), "BMP read, cropped and shrunk");
		Timing("read, crop and shrink");
		if (m_ScaleJob.HasFailed())
		{
			Finish();
			return;
		}

		// A 512x512 square from the middle of the photo, for the power-of-two check
		WP_Image photo = m_ScaleJob.GetImage();
		m_Square = new WP_Image(512, 512);
		int offsetX = (photo.m_iWidth - 512) / 2;
		int offsetY = (photo.m_iHeight - 512) / 2;
		for (int y = 0; y < 512; y++)
		{
			int srcRow = Math.ClampInt(offsetY + y, 0, photo.m_iHeight - 1) * photo.m_iWidth;
			for (int x = 0; x < 512; x++)
			{
				m_Square.m_aPixels[y * 512 + x] = photo.m_aPixels[srcRow + Math.ClampInt(offsetX + x, 0, photo.m_iWidth - 1)];
			}
		}

		m_WriteJob = new WP_DdsWriteJob(photo, PathOf(BC1), WP_EDdsFormat.BC1);
		m_iStage = 3;
	}

	//------------------------------------------------------------------------------------------------
	//! Log the file just written, then start the next one (nextFile empty: none).
	protected void AfterWrite(string file, string what, WP_EDdsFormat nextFormat, string nextFile, WP_Image nextImage)
	{
		Check(!m_WriteJob.HasFailed(), string.Format("wrote %1 DDS, %2 bytes", what, FileSize(PathOf(file))));
		Timing("encode and write " + what);

		if (nextFile.IsEmpty() || !nextImage)
			return;

		m_WriteJob = new WP_DdsWriteJob(nextImage, PathOf(nextFile), nextFormat);
		m_iStage++;
	}

	//------------------------------------------------------------------------------------------------
	protected void Show()
	{
		GetGame().GetCallqueue().Remove(Tick);

		WorkspaceWidget workspace = GetGame().GetWorkspace();
		m_wRoot = WP_UIHelper.CreateFrame(workspace);
		WP_UIHelper.FillParent(m_wRoot);
		Widget back = WP_UIHelper.CreateRect(m_wRoot, 0xFF101010);
		WP_UIHelper.FillParent(back);

		ShowOne(BC1, "BC1 960x640", 40, 60, 720, 480);
		ShowOne(RGBA, "RGBA 960x640 (fallback)", 800, 60, 720, 480);
		ShowOne(BC1_SQUARE, "BC1 512x512", 1560, 60, 320, 320);

		GetGame().GetCallqueue().CallLater(ScreenshotShown, 1500);
	}

	//------------------------------------------------------------------------------------------------
	protected void ShowOne(string file, string label, float x, float y, float w, float h)
	{
		ShowPath(PathOf(file), label, x, y, w, h);
	}

	//------------------------------------------------------------------------------------------------
	protected void ShowPath(string path, string label, float x, float y, float w, float h)
	{
		ImageWidget image = WP_UIHelper.CreateRect(m_wRoot, 0xFFFFFFFF, 1);
		WP_UIHelper.Place(image, x, y, w, h);
		bool loaded = image.LoadImageTexture(0, path, true, true);
		bool shown = loaded && image.SetImage(0);
		Check(loaded, "LoadImageTexture loaded " + label);
		Check(shown, "SetImage showed " + label);

		string result = "FAILED";
		if (shown)
			result = "loaded";

		TextWidget text = WP_UIHelper.CreateText(m_wRoot, label + ": " + result, WP_UIHelper.FONT_BODY, 22, 0xFFFFFFFF);
		WP_UIHelper.Place(text, x, y - 34, w, 30);
	}

	//------------------------------------------------------------------------------------------------
	protected void ScreenshotShown()
	{
		Check(System.MakeScreenshot(PathOf(SHOWN_NAME)), "screenshot of the loaded images requested (" + SHOWN + ", check the colours by eye)");
		GetGame().GetCallqueue().CallLater(StartServiceTest, 2000);
	}

	//------------------------------------------------------------------------------------------------
	//! The real capture path (WP_CaptureService, as the shutter uses it): one landscape and one portrait shot of the
	//! world, each cropped with WP_FilmFrame and written as BC1, then shown side by side.
	protected void StartServiceTest()
	{
		if (m_wRoot)
			m_wRoot.SetVisible(false);

		m_aServiceShots.Clear();
		m_aServicePaths.Clear();
		WP_CaptureService.Get().GetOnShotReady().Insert(OnServiceShotReady);
		m_iServiceStart = System.GetTickCount();
		GetGame().GetCallqueue().CallLater(ServiceCaptureLandscape, 500);
	}

	//------------------------------------------------------------------------------------------------
	protected void ServiceCaptureLandscape()
	{
		int shotId = WP_CaptureService.Get().Capture(false);
		Check(shotId > 0, "capture service took a landscape shot");
		m_aServiceShots.Insert(shotId);
		GetGame().GetCallqueue().CallLater(ServiceCapturePortrait, 1000);
	}

	//------------------------------------------------------------------------------------------------
	protected void ServiceCapturePortrait()
	{
		int shotId = WP_CaptureService.Get().Capture(true);
		Check(shotId > 0, "capture service took a portrait shot");
		m_aServiceShots.Insert(shotId);
		GetGame().GetCallqueue().CallLater(ServiceTimeout, SERVICE_WAIT_MS);
	}

	//------------------------------------------------------------------------------------------------
	protected void OnServiceShotReady(int shotId, string path)
	{
		Print(string.Format("[WarPhotographer] CAPTURESPIKE TIME shot %1 ready %2 ms after the test started: %3", shotId, System.GetTickCount() - m_iServiceStart, path), LogLevel.NORMAL);
		m_aServicePaths.Insert(path);
		if (m_aServicePaths.Count() < 2)
			return;

		GetGame().GetCallqueue().Remove(ServiceTimeout);
		WP_CaptureService.Get().GetOnShotReady().Remove(OnServiceShotReady);
		Check(true, "capture service finished both shots");

		if (m_wRoot)
		{
			m_wRoot.SetVisible(true);
			ShowPath(m_aServicePaths[0], "Shutter capture, landscape", 40, 600, 540, 360);
			ShowPath(m_aServicePaths[1], "Shutter capture, portrait", 620, 600, 240, 360);
		}

		GetGame().GetCallqueue().CallLater(ScreenshotService, 1500);
	}

	//------------------------------------------------------------------------------------------------
	protected void ServiceTimeout()
	{
		WP_CaptureService.Get().GetOnShotReady().Remove(OnServiceShotReady);
		Check(false, string.Format("capture service finished both shots within %1 s (%2 done)", SERVICE_WAIT_MS / 1000, m_aServicePaths.Count()));
		Finish();
	}

	//------------------------------------------------------------------------------------------------
	protected void ScreenshotService()
	{
		Check(System.MakeScreenshot(PathOf(SERVICE_SHOWN_NAME)), "screenshot of the shutter captures requested (" + SERVICE_SHOWN_NAME + ".bmp, the portrait one should be upright and 2:3)");
		GetGame().GetCallqueue().CallLater(Finish, 3000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Finish()
	{
		GetGame().GetCallqueue().Remove(Tick);
		foreach (string line : m_aTimings)
		{
			Print("[WarPhotographer] CAPTURESPIKE SUMMARY " + line, LogLevel.NORMAL);
		}

		if (m_iFailures == 0)
			Print("[WarPhotographer] CAPTURESPIKE DONE: all checks passed", LogLevel.NORMAL);
		else
			Print(string.Format("[WarPhotographer] CAPTURESPIKE DONE: %1 failures", m_iFailures), LogLevel.ERROR);

		if (!System.IsCLIParam("wpSelfTestStay"))
			GetGame().GetCallqueue().CallLater(Close, 2000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Close()
	{
		if (m_wRoot)
			m_wRoot.RemoveFromHierarchy();

		GetGame().RequestClose();
	}
}
#endif
