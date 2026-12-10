// War Photographer: dev tool. Registers new resource files and rebuilds already-registered ones from the command
// line, so FBX models, materials and prefabs can be imported without the Workbench UI.
// A brand-new FBX still pops one "as Model / as Animation" question; answer it once.
//
// Usage:
//   ArmaReforgerWorkbenchSteamDiag.exe -gproj <addon.gproj> -addonsDir <game addons> -wbModule=ResourceManager
//     -plugin=WP_RegisterResourcesPlugin -wpFiles="C:/abs/a.emat;C:/abs/b.fbx"
// Exits Workbench when done (exit code 0 = all registered, 1 = something failed).

[WorkbenchPluginAttribute("WP Register Resources", "Register and build resource files given on the command line", "", "", {"ResourceManager"})]
class WP_RegisterResourcesPlugin : WorkbenchPlugin
{
	//------------------------------------------------------------------------------------------------
	override void RunCommandline()
	{
		ResourceManager rm = Workbench.GetModule(ResourceManager);
		string fileList;
		if (!rm.GetCmdLine("-wpFiles", fileList))
		{
			Print("[WarPhotographer] -wpFiles missing", LogLevel.ERROR);
			Workbench.Exit(1);
			return;
		}

		array<string> files = {};
		fileList.Split(";", files, true);

		int failed;
		array<string> rebuild = {};
		foreach (string file : files)
		{
			MetaFile meta = rm.GetMetaFile(file);
			if (meta)
			{
				meta.Release();
				rebuild.Insert(file);
				continue;
			}

			bool ok = rm.RegisterResourceFile(file, true);
			if (ok)
			{
				Print("[WarPhotographer] Registered " + file, LogLevel.NORMAL);
			}
			else
			{
				Print("[WarPhotographer] Failed to register " + file, LogLevel.ERROR);
				failed++;
			}
		}

		if (!rebuild.IsEmpty())
		{
			rm.RebuildResourceFiles(rebuild, "PC");
			foreach (string rebuilt : rebuild)
			{
				Print("[WarPhotographer] Rebuilt " + rebuilt, LogLevel.NORMAL);
			}
		}

		if (failed > 0)
			Workbench.Exit(1);
		else
			Workbench.Exit(0);
	}
}
