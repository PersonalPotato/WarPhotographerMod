// War Photographer: the picture desk, where photographers choose which of their filed photos go forward
// (plan: "Filing" and "The front page"). Owned by: Filing. Server-authoritative.
//
// After a filing, the filer gets their contact sheet (UI: WP_ContactSheetUI): every filed photo they shot or carried
// in this round. They pick up to WP_Settings.m_iMaxSelects photos as selects. Only selects can make the front page
// (WP_FrontPageDesk uses GetFrontPageCandidates). Picks can be changed at any press point until the round ends.
//
// Rules (all checked here, on the server; the client only asks):
//   - the photo must be filed and on the player's sheet (they shot it or carried it in)
//   - the player must stand near a press point (WP_Settings.m_fContactSheetRange)
//   - a photo has one owner of its select: if a teammate carried your roll in, whichever of you picks it first holds it
//   - repeat frames (the spare shots of a burst) can't be picked unless m_bAllowRepeatSelects is on
//   - no more than m_iMaxSelects selects per player
// The select is stored on the gallery record (WP_PhotoRecord.m_iSelectedById), so it is in the gallery JSON too.
//
// Captions: every photo gets an automatic caption at the shutter (Scoring's WP_CaptionWriter). On the contact sheet a
// player may write their own instead (same sheet and press point rules, m_bPlayerCaptions, at most
// m_iMaxCaptionLength characters). An empty caption goes back to the automatic one.

enum WP_ESelectResult
{
	OK,
	NOT_FOUND,			//!< no filed photo with that id
	NOT_YOURS,			//!< not on this player's sheet, or someone else's select they tried to drop
	NOT_AT_PRESS_POINT,
	LIMIT_REACHED,
	TAKEN,				//!< already picked by someone else
	REPEAT,				//!< a spare frame of a burst
	CAPTIONS_OFF		//!< this server doesn't take player captions
}

//! (record, playerId, selected) when a select is picked or dropped. Capture's image store asks for the image here.
void WP_SelectChangedMethod(WP_PhotoRecord record, int playerId, bool selected);
typedef func WP_SelectChangedMethod;
typedef ScriptInvokerBase<WP_SelectChangedMethod> WP_SelectChangedInvoker;

class WP_PictureDesk
{
	protected static const int SAVE_DELAY_MS = 2000;

	protected static ref WP_PictureDesk s_Instance;

	protected BaseWorld m_World;
	protected int m_iNextSheetId = 1;
	protected ref WP_SelectChangedInvoker m_OnSelectChanged = new WP_SelectChangedInvoker();

	//------------------------------------------------------------------------------------------------
	static WP_PictureDesk Get()
	{
		BaseWorld world = GetGame().GetWorld();
		// Statics outlive a Workbench play session, so start fresh when the world changes.
		if (!s_Instance || s_Instance.m_World != world)
		{
			if (s_Instance)
				GetGame().GetCallqueue().Remove(s_Instance.SaveGallery);

			s_Instance = new WP_PictureDesk();
			s_Instance.m_World = world;
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	static bool IsAuthority()
	{
		return !Replication.IsRunning() || Replication.IsServer();
	}

	//------------------------------------------------------------------------------------------------
	//! A photo is on playerId's sheet if they shot it or carried it in.
	static bool IsOnSheet(WP_PhotoRecord record, int playerId)
	{
		return record && playerId != 0 && (record.m_iPhotographerId == playerId || record.m_iFiledById == playerId);
	}

	//------------------------------------------------------------------------------------------------
	//! Every filed photo on playerId's sheet, in shot order.
	void GetSheetRecords(int playerId, notnull array<WP_PhotoRecord> outRecords)
	{
		outRecords.Clear();
		array<ref WP_PhotoRecord> filed = WP_PhotoStore.Get().GetFiled();
		if (!filed)
			return;

		foreach (WP_PhotoRecord record : filed)
		{
			if (!IsOnSheet(record, playerId))
				continue;

			int index = outRecords.Count();
			while (index > 0 && outRecords[index - 1].m_iPhotoId > record.m_iPhotoId)
			{
				index--;
			}

			outRecords.InsertAt(record, index);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Selects playerId holds right now.
	int CountSelects(int playerId)
	{
		if (playerId == 0)
			return 0;

		int count;
		array<ref WP_PhotoRecord> filed = WP_PhotoStore.Get().GetFiled();
		foreach (WP_PhotoRecord record : filed)
		{
			if (record && record.m_iSelectedById == playerId)
				count++;
		}

		return count;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: invoked after a select is picked or dropped (added for Capture's uploads).
	WP_SelectChangedInvoker GetOnSelectChanged()
	{
		return m_OnSelectChanged;
	}

	//------------------------------------------------------------------------------------------------
	WP_PhotoRecord FindFiled(int photoId)
	{
		array<ref WP_PhotoRecord> filed = WP_PhotoStore.Get().GetFiled();
		foreach (WP_PhotoRecord record : filed)
		{
			if (record && record.m_iPhotoId == photoId)
				return record;
		}

		return null;
	}

	//------------------------------------------------------------------------------------------------
	//! Build playerId's contact sheet. newPhotoIds, if given, marks the frames from the filing that just happened.
	WP_ContactSheet BuildSheet(int playerId, array<int> newPhotoIds = null)
	{
		WP_Settings settings = WP_Settings.Get();

		WP_ContactSheet sheet = new WP_ContactSheet();
		sheet.m_sOwnerName = GetGame().GetPlayerManager().GetPlayerName(playerId);
		sheet.m_iMaxSelects = settings.m_iMaxSelects;
		sheet.m_iSelectsUsed = CountSelects(playerId);
		sheet.m_bShowScores = settings.m_bContactSheetShowScores;
		sheet.m_bPlayerCaptions = settings.m_bPlayerCaptions;
		sheet.m_iMaxCaptionLength = settings.m_iMaxCaptionLength;

		array<WP_PhotoRecord> records = {};
		GetSheetRecords(playerId, records);
		foreach (WP_PhotoRecord record : records)
		{
			bool isNew = newPhotoIds && newPhotoIds.Contains(record.m_iPhotoId);
			sheet.m_aFrames.Insert(WP_ContactFrame.FromRecord(record, isNew, sheet.m_bShowScores));
		}

		return sheet;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: send playerId their contact sheet. With nothing filed they get a short notice instead.
	//! Returns true if a sheet was sent.
	bool SendSheet(int playerId, array<int> newPhotoIds = null)
	{
		if (!IsAuthority())
			return false;

		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(playerId));
		if (!controller)
			return false;

		WP_ContactSheet sheet = BuildSheet(playerId, newPhotoIds);
		if (sheet.m_aFrames.IsEmpty())
		{
			controller.WP_SendContactSheetNotice("Nothing filed yet. Bring exposed film to a press point and file it first.");
			return false;
		}

		array<string> parts = {};
		sheet.ToWireParts(WP_Settings.Get().m_iContactSheetFramesPerPart, parts);

		int sheetId = m_iNextSheetId++;
		int partCount = parts.Count();
		foreach (int i, string part : parts)
		{
			controller.WP_SendContactSheetPart(sheetId, i, partCount, part);
		}

		WP_Log.Debug(string.Format("Contact sheet %1 sent to %2: %3 frames in %4 parts, %5 selects", sheetId, sheet.m_sOwnerName, sheet.m_aFrames.Count(), partCount, sheet.m_iSelectsUsed));
		return true;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: playerId asks to pick photoId as a select (pick true) or drop it. playerId comes from the RPC
	//! sender, never from the client's message. Answers the player with the outcome.
	void HandleSelect(int playerId, int photoId, bool pick)
	{
		if (!IsAuthority())
			return;

		IEntity character = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		WP_ESelectResult result = ApplySelect(playerId, photoId, pick, character);

		int selectedById;
		WP_PhotoRecord record = FindFiled(photoId);
		if (record)
			selectedById = record.m_iSelectedById;

		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(playerId));
		if (controller)
			controller.WP_SendSelectResult(photoId, selectedById, result, CountSelects(playerId));
	}

	//------------------------------------------------------------------------------------------------
	//! The rules, without any messaging. character is the player's body, for the press point check.
	WP_ESelectResult ApplySelect(int playerId, int photoId, bool pick, IEntity character)
	{
		WP_Settings settings = WP_Settings.Get();

		WP_PhotoRecord record = FindFiled(photoId);
		if (!record)
			return WP_ESelectResult.NOT_FOUND;

		if (!IsOnSheet(record, playerId))
			return WP_ESelectResult.NOT_YOURS;

		if (settings.m_fContactSheetRange > 0)
		{
			if (!character || !WP_PressPointComponent.FindNear(character.GetOrigin(), settings.m_fContactSheetRange))
				return WP_ESelectResult.NOT_AT_PRESS_POINT;
		}

		if (!pick)
		{
			if (record.m_iSelectedById == 0)
				return WP_ESelectResult.OK;

			if (record.m_iSelectedById != playerId)
				return WP_ESelectResult.NOT_YOURS;

			record.m_iSelectedById = 0;
			Changed(record, playerId, false);
			return WP_ESelectResult.OK;
		}

		if (record.m_iSelectedById == playerId)
			return WP_ESelectResult.OK;

		if (record.m_iSelectedById != 0)
			return WP_ESelectResult.TAKEN;

		if (record.m_bRepeat && !settings.m_bAllowRepeatSelects)
			return WP_ESelectResult.REPEAT;

		if (CountSelects(playerId) >= settings.m_iMaxSelects)
			return WP_ESelectResult.LIMIT_REACHED;

		record.m_iSelectedById = playerId;
		Changed(record, playerId, true);
		return WP_ESelectResult.OK;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: playerId writes a caption for photoId (empty text goes back to the automatic caption). playerId comes
	//! from the RPC sender. Answers the player with the caption the photo now prints.
	void HandleCaption(int playerId, int photoId, string text)
	{
		if (!IsAuthority())
			return;

		IEntity character = GetGame().GetPlayerManager().GetPlayerControlledEntity(playerId);
		WP_ESelectResult result = ApplyCaption(playerId, photoId, text, character);

		string caption;
		WP_PhotoRecord record = FindFiled(photoId);
		if (record)
			caption = record.m_sCaption;

		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(playerId));
		if (controller)
			controller.WP_SendCaptionResult(photoId, caption, result);
	}

	//------------------------------------------------------------------------------------------------
	//! The caption rules, without any messaging.
	WP_ESelectResult ApplyCaption(int playerId, int photoId, string text, IEntity character)
	{
		WP_Settings settings = WP_Settings.Get();
		if (!settings.m_bPlayerCaptions)
			return WP_ESelectResult.CAPTIONS_OFF;

		WP_PhotoRecord record = FindFiled(photoId);
		if (!record)
			return WP_ESelectResult.NOT_FOUND;

		if (!IsOnSheet(record, playerId))
			return WP_ESelectResult.NOT_YOURS;

		if (settings.m_fContactSheetRange > 0)
		{
			if (!character || !WP_PressPointComponent.FindNear(character.GetOrigin(), settings.m_fContactSheetRange))
				return WP_ESelectResult.NOT_AT_PRESS_POINT;
		}

		string caption = CleanCaption(text, settings.m_iMaxCaptionLength);
		if (caption == record.m_sCaption)
			return WP_ESelectResult.OK;

		record.m_sCaption = caption;
		// Who wrote it, so players who blocked them see the automatic caption instead (UI's WP_UgcFilter)
		record.m_iCaptionById = 0;
		if (!caption.IsEmpty())
			record.m_iCaptionById = playerId;

		WP_Log.Info(string.Format("Picture desk: %1 captioned photo #%2: \"%3\"", GetGame().GetPlayerManager().GetPlayerName(playerId), photoId, record.GetCaptionText()));
		QueueSave();
		return WP_ESelectResult.OK;
	}

	//------------------------------------------------------------------------------------------------
	//! One line of plain text: no line breaks or wire separators, no trailing full stop (the caption line adds
	//! its own), at most maxLength characters.
	static string CleanCaption(string text, int maxLength)
	{
		string cleaned = text;
		cleaned.Replace("\r", " ");
		cleaned.Replace("\n", " ");
		cleaned.Replace("\t", " ");
		cleaned.Replace("|", "/");
		cleaned = cleaned.Trim();

		while (cleaned.EndsWith("."))
		{
			cleaned = cleaned.Substring(0, cleaned.Length() - 1);
			cleaned = cleaned.Trim();
		}

		if (maxLength > 0 && cleaned.Length() > maxLength)
		{
			cleaned = cleaned.Substring(0, maxLength);
			cleaned = cleaned.Trim();
		}

		return cleaned;
	}

	//------------------------------------------------------------------------------------------------
	protected void Changed(WP_PhotoRecord record, int playerId, bool selected)
	{
		string verb = "dropped";
		if (selected)
			verb = "picked";

		WP_Log.Info(string.Format("Picture desk: %1 %2 photo #%3 (%4 selects now)", GetGame().GetPlayerManager().GetPlayerName(playerId), verb, record.m_iPhotoId, CountSelects(playerId)));

		QueueSave();
		m_OnSelectChanged.Invoke(record, playerId, selected);
	}

	//------------------------------------------------------------------------------------------------
	//! Players flick through picks; write the gallery once things settle.
	protected void QueueSave()
	{
		ScriptCallQueue queue = GetGame().GetCallqueue();
		queue.Remove(SaveGallery);
		queue.CallLater(SaveGallery, SAVE_DELAY_MS);
	}

	//------------------------------------------------------------------------------------------------
	protected void SaveGallery()
	{
		WP_GalleryManager.Get().Save();
	}

	//------------------------------------------------------------------------------------------------
	//! Photos the front page may use: the selects. If m_bFrontPageSelectsOnly is off, or nobody picked anything
	//! all round, every filed photo.
	static void GetFrontPageCandidates(array<ref WP_PhotoRecord> filed, notnull array<ref WP_PhotoRecord> outCandidates)
	{
		outCandidates.Clear();
		if (!filed)
			return;

		bool selectsOnly = WP_Settings.Get().m_bFrontPageSelectsOnly;
		foreach (WP_PhotoRecord record : filed)
		{
			if (record && (!selectsOnly || record.m_iSelectedById != 0))
				outCandidates.Insert(record);
		}

		if (!outCandidates.IsEmpty() || !selectsOnly)
			return;

		foreach (WP_PhotoRecord anyRecord : filed)
		{
			if (anyRecord)
				outCandidates.Insert(anyRecord);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! What to tell the player when a pick or drop was refused.
	static string DescribeResult(int result, int maxSelects)
	{
		switch (result)
		{
			case WP_ESelectResult.OK: return "Done.";
			case WP_ESelectResult.NOT_FOUND: return "The desk can't find that frame.";
			case WP_ESelectResult.NOT_YOURS: return "That frame isn't yours to pick.";
			case WP_ESelectResult.NOT_AT_PRESS_POINT: return "Picks only go through at a press point.";
			case WP_ESelectResult.LIMIT_REACHED: return string.Format("The desk takes %1 selects. Drop one first.", maxSelects);
			case WP_ESelectResult.TAKEN: return "Someone else already picked that frame.";
			case WP_ESelectResult.REPEAT: return "That's a repeat frame of a burst. Pick the best frame of it instead.";
			case WP_ESelectResult.CAPTIONS_OFF: return "This server uses the automatic captions only.";
		}

		return "The desk refused that.";
	}
}
