// War Photographer: RPC transport between a player's client and the server.
// Owned by: Network. The player controller is owned by its player, so client -> server RPCs work from here.
// Only thin transport lives in this modded class; logic stays in WP_PhotoService, WP_FrontPageDesk and the UI module.

modded class SCR_PlayerController
{
	//------------------------------------------------------------------------------------------------
	//! Client: send a shutter press to the server. Runs directly when this machine is the server (single player,
	//! listen server host).
	void WP_SendShutter(notnull WP_ShutterRequest request)
	{
		if (WP_IsAuthority())
		{
			WP_ImageStore.Get(); // starts listening for picks (Capture uploads)
			WP_PhotoService.Get().HandleShutter(GetPlayerId(), request);
			return;
		}

		// Packed into vectors to keep the RPC signature short
		vector fovAspectLens = Vector(request.m_fVerticalFov, request.m_fAspect, request.m_eLens);
		vector exposure = Vector(request.m_fFocusDistance, request.m_fAperture, request.m_fShutterSpeed);
		vector modeIso = Vector(request.m_eExposureMode, request.m_iIso, request.m_fCameraShake);
		Rpc(RpcAsk_WP_Shutter, request.m_CameraId, request.m_vPosition, request.m_vAngles, fovAspectLens, exposure, modeIso, request.m_iClientShotId);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_WP_Shutter(RplId cameraId, vector position, vector angles, vector fovAspectLens, vector exposure, vector modeIso, int clientShotId)
	{
		WP_ShutterRequest request = new WP_ShutterRequest();
		request.m_iClientShotId = clientShotId;
		request.m_CameraId = cameraId;
		request.m_vPosition = position;
		request.m_vAngles = angles;
		request.m_fVerticalFov = fovAspectLens[0];
		request.m_fAspect = fovAspectLens[1];
		// Orientation rides on the aspect (3:2 level, 2:3 portrait); the server sets the aspect again from it.
		request.m_bPortrait = fovAspectLens[1] < 1;
		int lens = Math.Round(fovAspectLens[2]);
		request.m_eLens = lens;
		request.m_fFocusDistance = exposure[0];
		request.m_fAperture = exposure[1];
		request.m_fShutterSpeed = exposure[2];
		int mode = Math.Round(modeIso[0]);
		request.m_eExposureMode = mode;
		request.m_iIso = Math.Round(modeIso[1]);
		request.m_fCameraShake = Math.Max(modeIso[2], 0);

		WP_ImageStore.Get(); // starts listening for picks (Capture uploads)
		WP_PhotoService.Get().HandleShutter(GetPlayerId(), request);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: ask the server to put a fresh roll from the inventory into this camera (after the reload delay).
	void WP_SendLoadRoll(RplId cameraId)
	{
		if (WP_IsAuthority())
		{
			WP_CameraComponent.ServerHandleLoadRoll(GetPlayerId(), cameraId);
			return;
		}

		Rpc(RpcAsk_WP_LoadRoll, cameraId);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_WP_LoadRoll(RplId cameraId)
	{
		WP_CameraComponent.ServerHandleLoadRoll(GetPlayerId(), cameraId);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: tell the owning client how the shot went. photoId / clientShotId match the client's own image to the
	//! photo (Capture); 0 means no photo was made or no image was taken.
	void WP_SendShutterResult(WP_EShutterResult result, int framesLeft, string breakdown, int photoId = 0, int clientShotId = 0)
	{
		if (this == GetGame().GetPlayerController())
		{
			WP_PhotoFeedback.ShowShutterResult(result, framesLeft, breakdown);
			WP_CaptureService.Get().LinkShot(clientShotId, photoId);
			return;
		}

		Rpc(RpcDo_WP_ShutterResult, result, framesLeft, breakdown, photoId, clientShotId);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_WP_ShutterResult(int result, int framesLeft, string breakdown, int photoId, int clientShotId)
	{
		WP_PhotoFeedback.ShowShutterResult(result, framesLeft, breakdown);
		WP_CaptureService.Get().LinkShot(clientShotId, photoId);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: show the round's front page on this player's screen. wire is WP_FrontPage.ToWire().
	void WP_SendFrontPage(string wire)
	{
		if (this == GetGame().GetPlayerController())
		{
			WP_FrontPageUI.ShowFromWire(wire);
			return;
		}

		Rpc(RpcDo_WP_FrontPage, wire);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_WP_FrontPage(string wire)
	{
		WP_FrontPageUI.ShowFromWire(wire);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: tell the server which front page photo this player picked as their favourite.
	void WP_SendFrontPageVote(int photoId)
	{
		if (WP_IsAuthority())
		{
			WP_FrontPageDesk.Get().HandleVote(GetPlayerId(), photoId);
			return;
		}

		Rpc(RpcAsk_WP_FrontPageVote, photoId);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_WP_FrontPageVote(int photoId)
	{
		WP_FrontPageDesk.Get().HandleVote(GetPlayerId(), photoId);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: one part of this player's contact sheet (WP_PictureDesk.SendSheet). The client opens the sheet once
	//! every part of sheetId is in.
	void WP_SendContactSheetPart(int sheetId, int part, int partCount, string data)
	{
		if (this == GetGame().GetPlayerController())
		{
			WP_ContactSheetUI.ReceivePart(sheetId, part, partCount, data);
			return;
		}

		Rpc(RpcDo_WP_ContactSheetPart, sheetId, part, partCount, data);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_WP_ContactSheetPart(int sheetId, int part, int partCount, string data)
	{
		WP_ContactSheetUI.ReceivePart(sheetId, part, partCount, data);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: a short message from the picture desk instead of a sheet (e.g. nothing filed yet).
	void WP_SendContactSheetNotice(string text)
	{
		if (this == GetGame().GetPlayerController())
		{
			WP_ContactSheetUI.ShowNotice(text);
			return;
		}

		Rpc(RpcDo_WP_ContactSheetNotice, text);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_WP_ContactSheetNotice(string text)
	{
		WP_ContactSheetUI.ShowNotice(text);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: pick photoId as a select (pick true) or drop it. The server decides (WP_PictureDesk.HandleSelect).
	void WP_SendSelect(int photoId, bool pick)
	{
		if (WP_IsAuthority())
		{
			WP_PictureDesk.Get().HandleSelect(GetPlayerId(), photoId, pick);
			return;
		}

		Rpc(RpcAsk_WP_Select, photoId, pick);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_WP_Select(int photoId, bool pick)
	{
		WP_PictureDesk.Get().HandleSelect(GetPlayerId(), photoId, pick);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: the outcome of a pick or drop. result is a WP_ESelectResult.
	void WP_SendSelectResult(int photoId, int selectedById, int result, int selectsUsed)
	{
		if (this == GetGame().GetPlayerController())
		{
			WP_ContactSheetUI.OnSelectResult(photoId, selectedById, result, selectsUsed);
			return;
		}

		Rpc(RpcDo_WP_SelectResult, photoId, selectedById, result, selectsUsed);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_WP_SelectResult(int photoId, int selectedById, int result, int selectsUsed)
	{
		WP_ContactSheetUI.OnSelectResult(photoId, selectedById, result, selectsUsed);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: write a caption for photoId (empty goes back to the automatic one). The server decides
	//! (WP_PictureDesk.HandleCaption).
	void WP_SendCaption(int photoId, string text)
	{
		if (WP_IsAuthority())
		{
			WP_PictureDesk.Get().HandleCaption(GetPlayerId(), photoId, text);
			return;
		}

		Rpc(RpcAsk_WP_Caption, photoId, text);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_WP_Caption(int photoId, string text)
	{
		WP_PictureDesk.Get().HandleCaption(GetPlayerId(), photoId, text);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: the outcome of a caption. caption is the player's caption now stored (empty = automatic).
	void WP_SendCaptionResult(int photoId, string caption, int result)
	{
		if (this == GetGame().GetPlayerController())
		{
			WP_ContactSheetUI.OnCaptionResult(photoId, caption, result);
			return;
		}

		Rpc(RpcDo_WP_CaptionResult, photoId, caption, result);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_WP_CaptionResult(int photoId, string caption, int result)
	{
		WP_ContactSheetUI.OnCaptionResult(photoId, caption, result);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: ask this player's machine for photoId's image at longSide pixels. -longSide cancels that request, 0
	//! cancels every request for the photo. Capture.
	void WP_RequestImage(int photoId, int longSide)
	{
		if (this == GetGame().GetPlayerController())
		{
			WP_ImageUploader.Get().HandleRequest(photoId, longSide);
			return;
		}

		Rpc(RpcDo_WP_RequestImage, photoId, longSide);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_WP_RequestImage(int photoId, int longSide)
	{
		WP_ImageUploader.Get().HandleRequest(photoId, longSide);
	}

	//------------------------------------------------------------------------------------------------
	//! Client: one part of an image the server asked for (WP_ImageUploader), up to m_iImagePartInts ints (8 KB).
	//! partCount 0 = no image here. The server checks everything (WP_ImageStore.HandleImagePart).
	void WP_SendImagePart(int photoId, int longSide, int part, int partCount, int totalInts, int checksum, notnull array<int> data)
	{
		if (WP_IsAuthority())
		{
			WP_ImageStore.Get().HandleImagePart(GetPlayerId(), photoId, longSide, part, partCount, totalInts, checksum, data);
			return;
		}

		Rpc(RpcAsk_WP_ImagePart, photoId, longSide, part, partCount, totalInts, checksum, data);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Server)]
	protected void RpcAsk_WP_ImagePart(int photoId, int longSide, int part, int partCount, int totalInts, int checksum, array<int> data)
	{
		if (!data)
			return;

		WP_ImageStore.Get().HandleImagePart(GetPlayerId(), photoId, longSide, part, partCount, totalInts, checksum, data);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: one part of a front page photo for this player (WP_ImagePusher -> WP_ImageReceiver). Capture.
	//! longSide: the size the image was asked at (front page copy, or a contact thumbnail for a carried roll).
	void WP_SendPushedImagePart(int photoId, int longSide, int part, int partCount, int totalInts, int checksum, notnull array<int> data)
	{
		if (this == GetGame().GetPlayerController())
		{
			WP_ImageReceiver.Get().HandlePart(photoId, longSide, part, partCount, totalInts, checksum, data);
			return;
		}

		Rpc(RpcDo_WP_PushedImagePart, photoId, longSide, part, partCount, totalInts, checksum, data);
	}

	//------------------------------------------------------------------------------------------------
	[RplRpc(RplChannel.Reliable, RplRcver.Owner)]
	protected void RpcDo_WP_PushedImagePart(int photoId, int longSide, int part, int partCount, int totalInts, int checksum, array<int> data)
	{
		if (!data)
			return;

		WP_ImageReceiver.Get().HandlePart(photoId, longSide, part, partCount, totalInts, checksum, data);
	}

	//------------------------------------------------------------------------------------------------
	protected bool WP_IsAuthority()
	{
		return !Replication.IsRunning() || Replication.IsServer();
	}
}
