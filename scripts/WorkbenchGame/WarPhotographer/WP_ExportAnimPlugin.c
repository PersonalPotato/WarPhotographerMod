// War Photographer: dev tool. Writes a .txa animation from channel data made by tools/anim/make_face_pose.py, using the
// same TxaExporter the Enfusion Blender Tools use, so animations can be built without Blender or the Workbench UI.
//
// Usage:
//   ArmaReforgerWorkbenchSteamDiag.exe -gproj <addon.gproj> -addonsDir <game addons> -wbModule=ResourceManager
//     -plugin=WP_ExportAnimPlugin -wpAnimData="C:/abs/channels.txt" -wpAnimOut="C:/abs/anim.txa"
//     -wpAnimProfiles="C:/abs/export_profiles"
// Channel file: "profile <name>", "channels <n>", "keyframes <k>", "fps <f>", then per channel "channel <bone>",
// k lines of 16 floats (model-space matrix per keyframe) and one line of 16 floats (the diff pose).
// Exits Workbench when done (exit code 0 = written).

[WorkbenchPluginAttribute("WP Export Animation", "Write a .txa from channel data given on the command line", "", "", {"ResourceManager"})]
class WP_ExportAnimPlugin : WorkbenchPlugin
{
	//------------------------------------------------------------------------------------------------
	override void RunCommandline()
	{
		ResourceManager rm = Workbench.GetModule(ResourceManager);
		string dataPath, outPath, profilesPath;
		if (!rm.GetCmdLine("-wpAnimData", dataPath) || !rm.GetCmdLine("-wpAnimOut", outPath) || !rm.GetCmdLine("-wpAnimProfiles", profilesPath))
		{
			Fail("-wpAnimData, -wpAnimOut and -wpAnimProfiles are needed");
			return;
		}

		FileHandle file = FileIO.OpenFile(dataPath, FileMode.READ);
		if (!file)
		{
			Fail("cannot open " + dataPath);
			return;
		}

		string profile;
		int channels, keyframes, fps;
		array<string> names = {};
		array<float> keyData = {};
		array<float> diffData = {};
		array<string> parts = {};
		string line;
		int lineInChannel = -1;
		while (!file.IsEOF())
		{
			file.ReadLine(line);
			line = line.Trim();
			if (line.IsEmpty())
				continue;

			parts.Clear();
			line.Split(" ", parts, true);
			if (parts[0] == "profile")
			{
				profile = parts[1];
			}
			else if (parts[0] == "channels")
			{
				channels = parts[1].ToInt();
			}
			else if (parts[0] == "keyframes")
			{
				keyframes = parts[1].ToInt();
			}
			else if (parts[0] == "fps")
			{
				fps = parts[1].ToInt();
			}
			else if (parts[0] == "channel")
			{
				names.Insert(parts[1]);
				lineInChannel = 0;
			}
			else
			{
				array<float> target = keyData;
				if (lineInChannel >= keyframes)
					target = diffData;

				foreach (string value : parts)
				{
					target.Insert(value.ToFloat());
				}

				lineInChannel++;
			}
		}

		file.Close();

		TxaExporter exporter = new TxaExporter();
		exporter.LoadProfiles(profilesPath);
		int profileIdx = exporter.GetProfileIndex(profile);
		if (profileIdx < 0)
		{
			Fail("no export profile " + profile + " (" + exporter.GetNumProfiles() + " loaded)");
			return;
		}

		int profileChannels = exporter.GetProfileChannelCount(profileIdx);
		if (profileChannels != channels || names.Count() != channels)
		{
			Fail(string.Format("channel count: profile %1, file %2, read %3", profileChannels, channels, names.Count()));
			return;
		}

		for (int i = 0; i < channels; i++)
		{
			if (exporter.GetProfileChannelName(profileIdx, i) != names[i])
			{
				Fail(string.Format("channel %1 is %2 in the profile but %3 in the file", i, exporter.GetProfileChannelName(profileIdx, i), names[i]));
				return;
			}
		}

		if (keyData.Count() != channels * keyframes * 16 || diffData.Count() != channels * 16)
		{
			Fail(string.Format("data size: key %1, diff %2", keyData.Count(), diffData.Count()));
			return;
		}

		if (exporter.TrackReset(profileIdx, keyframes, fps, dataPath, outPath) == TxaErrCode.TXAERR_ERROR)
		{
			Fail("TrackReset: " + exporter.ErrMsg());
			return;
		}

		if (exporter.TrackSetChannels(channels, keyframes, keyData, diffData) == TxaErrCode.TXAERR_ERROR)
		{
			Fail("TrackSetChannels: " + exporter.ErrMsg());
			return;
		}

		if (exporter.TrackExport() == TxaErrCode.TXAERR_ERROR)
		{
			Fail("TrackExport: " + exporter.ErrMsg());
			return;
		}

		Print("[WarPhotographer] Wrote " + outPath, LogLevel.NORMAL);
		Workbench.Exit(0);
	}

	//------------------------------------------------------------------------------------------------
	protected void Fail(string message)
	{
		Print("[WarPhotographer] Export animation failed: " + message, LogLevel.ERROR);
		Workbench.Exit(1);
	}
}
