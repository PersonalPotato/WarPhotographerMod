// War Photographer: dev tool. Registers new resource files and rebuilds already-registered ones from the command
// line, so FBX models, textures, materials and prefabs can be imported without the Workbench UI.
// tools/ingest.ps1 drives it; see docs/ASSET_PIPELINE.md.
// A brand-new FBX still pops one "as Model / as Animation" question; answer it once.
//
// Usage:
//   ArmaReforgerWorkbenchSteamDiag.exe -gproj <addon.gproj> -addonsDir <game addons> -wbModule=ResourceManager
//     -plugin=WP_RegisterResourcesPlugin -wpFiles="C:/abs/a.emat;C:/abs/b.fbx" [-wpStay=1]
// Without -wpStay it exits Workbench when done (exit code 0 = all registered, 1 = something failed).
//
// Every new file is registered first without building, then all of them are queued for building in one pass, the way
// Bohemia's own RegisterResource handler does it (WorkbenchGameCommon/ResourceInfo.c). Workbench writes the built
// files on its main loop, after this returns: a plugin that exits straight away leaves only the first one written
// (seen on the PC, 10 Dec). With -wpStay the plugin returns without exiting, and tools/ingest.ps1 waits until every
// output exists, then closes Workbench. Each line it prints starts with "[WarPhotographer] WPREG".

[WorkbenchPluginAttribute("WP Register Resources", "Register and build resource files given on the command line", "", "", {"ResourceManager"})]
class WP_RegisterResourcesPlugin : WorkbenchPlugin
{
	protected static const int WAIT_MS = 30000;

	//------------------------------------------------------------------------------------------------
	override void RunCommandline()
	{
		ResourceManager rm = Workbench.GetModule(ResourceManager);
		string fileList;
		if (!rm.GetCmdLine("-wpFiles", fileList))
		{
			Print("[WarPhotographer] WPREG FAIL -wpFiles missing", LogLevel.ERROR);
			Workbench.Exit(1);
			return;
		}

		array<string> files = {};
		fileList.Split(";", files, true);

		// 1. Register the new files, without building yet.
		int failed;
		array<string> build = {};
		foreach (string file : files)
		{
			MetaFile meta = rm.GetMetaFile(file);
			if (!meta)
			{
				if (!rm.RegisterResourceFile(file, false))
				{
					Print("[WarPhotographer] WPREG FAIL register " + file, LogLevel.ERROR);
					failed++;
					continue;
				}

				rm.WaitForFile(file, WAIT_MS);
				meta = rm.GetMetaFile(file);
				if (!meta)
				{
					Print("[WarPhotographer] WPREG FAIL no meta after register " + file, LogLevel.ERROR);
					failed++;
					continue;
				}

				Print("[WarPhotographer] WPREG NEW " + meta.GetResourceID() + " " + file, LogLevel.NORMAL);
			}
			else
			{
				Print("[WarPhotographer] WPREG KNOWN " + meta.GetResourceID() + " " + file, LogLevel.NORMAL);
			}

			meta.Release();
			build.Insert(file);
		}

		// 2. Queue them all for building in one pass. The built files appear later; ingest.ps1 checks for them.
		if (!build.IsEmpty())
		{
			rm.RebuildResourceFiles(build, "PC");
			foreach (string queued : build)
			{
				Print("[WarPhotographer] WPREG QUEUED " + queued, LogLevel.NORMAL);
			}
		}

		Print(string.Format("[WarPhotographer] WPREG DONE %1 files, %2 failed", files.Count(), failed), LogLevel.NORMAL);
		string stay;
		if (rm.GetCmdLine("-wpStay", stay))
			return;

		if (failed > 0)
			Workbench.Exit(1);
		else
			Workbench.Exit(0);
	}
}
