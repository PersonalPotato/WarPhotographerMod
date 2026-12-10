// War Photographer: the server's side of the end-of-round front page (plan: "The front page").
// Owned by: GameMode (round-level server logic that sits above the other modules).
//
// At SCR_BaseGameMode.GetOnGameModeEnd the server composes the page from the photographers' selects, sends it to every
// connected player through their player controller (SCR_PlayerController.WP_SendFrontPage), and from then on collects
// one vote per player for a favourite photo. Vote counts are written onto the gallery records, so they end up in the
// gallery JSON.
//
// Single player and a listen host go through exactly the same path; the host's own page is shown without an RPC.
// UI still owns what the page looks like and how it is picked (WP_FrontPage, WP_FrontPageUI).

class WP_FrontPageDesk
{
	protected static const int MAX_HOOK_ATTEMPTS = 30;
	protected static const int VOTE_SAVE_DELAY_MS = 2000;

	protected static ref WP_FrontPageDesk s_Instance;

	protected BaseWorld m_World;
	protected SCR_BaseGameMode m_GameMode;
	protected int m_iHookAttempts;
	protected bool m_bRoundEnded;

	//! The page as sent to the players. Null until the round ends.
	protected ref WP_FrontPage m_Page;
	protected ref array<int> m_aPagePhotoIds = {};
	//! The page as sent (WP_FrontPage.ToWire), for players who connect while it is up.
	protected string m_sWire;
	//! Player id -> photo id. One vote per player; voting again moves the vote.
	protected ref map<int, int> m_mVotes = new map<int, int>();

	//------------------------------------------------------------------------------------------------
	static WP_FrontPageDesk Get()
	{
		BaseWorld world = GetGame().GetWorld();
		// Statics outlive a Workbench play session, so start fresh when the world changes.
		if (!s_Instance || s_Instance.m_World != world)
		{
			if (s_Instance)
				s_Instance.Release();

			s_Instance = new WP_FrontPageDesk();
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
	//! Server: listen for the end of the round. Safe to call any number of times, and does nothing on clients.
	static void EnsureHooked()
	{
		if (!IsAuthority())
			return;

		WP_FrontPageDesk desk = Get();
		if (desk.m_GameMode)
			return;

		desk.m_GameMode = SCR_BaseGameMode.Cast(GetGame().GetGameMode());
		if (desk.m_GameMode)
		{
			desk.m_GameMode.GetOnGameModeEnd().Insert(desk.OnGameModeEnd);
			WP_Log.Debug("Front page desk hooked to game mode (page goes out at round end).");
			return;
		}

		// Items placed in the world can initialise before the game mode does; try again shortly.
		desk.m_iHookAttempts++;
		if (desk.m_iHookAttempts > MAX_HOOK_ATTEMPTS)
			return;

		ScriptCallQueue queue = GetGame().GetCallqueue();
		queue.Remove(EnsureHooked);
		queue.CallLater(EnsureHooked, 1000);
	}

	//------------------------------------------------------------------------------------------------
	protected void Release()
	{
		GetGame().GetCallqueue().Remove(StoreVotes);
		if (m_GameMode)
			m_GameMode.GetOnGameModeEnd().Remove(OnGameModeEnd);

		m_GameMode = null;
	}

	//------------------------------------------------------------------------------------------------
	protected void OnGameModeEnd(SCR_GameModeEndData endData)
	{
		if (m_bRoundEnded)
			return;

		m_bRoundEnded = true;
		Publish();
	}

	//------------------------------------------------------------------------------------------------
	//! Server: compose the page from the filed photos and send it to every connected player. Votes start again.
	//! Runs once at round end; also handy from the Workbench script console: WP_FrontPageDesk.Get().Publish();
	void Publish()
	{
		if (!IsAuthority())
			return;

		WP_Settings settings = WP_Settings.Get();

		// Only the photographers' selects run, unless nobody picked any (WP_PictureDesk)
		array<ref WP_PhotoRecord> filed = WP_PhotoStore.Get().GetFiled();
		array<ref WP_PhotoRecord> candidates = {};
		WP_PictureDesk.GetFrontPageCandidates(filed, candidates);

		m_Page = WP_FrontPage.Compose(candidates, settings.m_iFrontPageSupporting);
		if (filed)
			m_Page.m_iPhotosFiled = filed.Count();
		m_mVotes.Clear();
		m_aPagePhotoIds.Clear();

		array<WP_FrontPageEntry> entries = {};
		m_Page.GetEntries(entries);
		foreach (WP_FrontPageEntry entry : entries)
		{
			m_aPagePhotoIds.Insert(entry.m_iPhotoId);
		}

		WP_Log.Info(string.Format("Front page: %1 | %2 photos filed, %3 on the page", m_Page.GetHeadline(), m_Page.m_iPhotosFiled, entries.Count()));

		if (m_Page.IsEmpty() && !settings.m_bFrontPageShowEmpty)
			return;

		string wire = m_Page.ToWire();
		m_sWire = wire;
		PlayerManager playerManager = GetGame().GetPlayerManager();
		array<int> players = {};
		playerManager.GetPlayers(players);

		int sent;
		array<int> playersWithPage = {};
		foreach (int playerId : players)
		{
			SCR_PlayerController controller = SCR_PlayerController.Cast(playerManager.GetPlayerController(playerId));
			if (!controller)
				continue;

			controller.WP_SendFrontPage(wire);
			playersWithPage.Insert(playerId);
			sent++;
		}

		// Real photos follow the text: lead first, then the supporting photos (Capture). Also sends the page to
		// players who connect while it is up.
		WP_ImagePusher.Get().Start(m_aPagePhotoIds, playersWithPage);

		WP_Log.Debug(string.Format("Front page sent to %1 of %2 players.", sent, players.Count()));

		// A machine with a screen and no registered player (some Workbench play sessions) still gets to see it.
		if (sent == 0 && !System.IsConsoleApp())
			WP_FrontPageUI.ShowFromWire(wire);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: send the page that is up to one player (one who connected after it went out). Added for Capture's push.
	void SendPageTo(int playerId)
	{
		if (!IsAuthority() || m_sWire.IsEmpty())
			return;

		SCR_PlayerController controller = SCR_PlayerController.Cast(GetGame().GetPlayerManager().GetPlayerController(playerId));
		if (controller)
			controller.WP_SendFrontPage(m_sWire);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: a player picked a favourite. playerId comes from the RPC sender, never from the client's message.
	void HandleVote(int playerId, int photoId)
	{
		if (!IsAuthority())
			return;

		if (!m_Page || !m_aPagePhotoIds.Contains(photoId))
		{
			WP_Log.Debug(string.Format("Front page: vote from player %1 for photo #%2 ignored (not on the page).", playerId, photoId));
			return;
		}

		m_mVotes.Set(playerId, photoId);
		WP_Log.Info(string.Format("Front page: %1 voted for photo #%2 (%3 votes now, %4 players have voted)",
			GetGame().GetPlayerManager().GetPlayerName(playerId), photoId, GetVotes(photoId), m_mVotes.Count()));

		// Players can change their mind as often as they like; write the gallery once things settle.
		ScriptCallQueue queue = GetGame().GetCallqueue();
		queue.Remove(StoreVotes);
		queue.CallLater(StoreVotes, VOTE_SAVE_DELAY_MS);
	}

	//------------------------------------------------------------------------------------------------
	//! Votes a photo has right now.
	int GetVotes(int photoId)
	{
		int votes;
		foreach (int playerId, int votedPhotoId : m_mVotes)
		{
			if (votedPhotoId == photoId)
				votes++;
		}

		return votes;
	}

	//------------------------------------------------------------------------------------------------
	//! Photo with the most votes, or -1 if nobody voted. A tie goes to the photo higher up the page.
	int GetReadersPick()
	{
		int best = -1;
		int bestVotes;
		foreach (int photoId : m_aPagePhotoIds)
		{
			int votes = GetVotes(photoId);
			if (votes > bestVotes)
			{
				bestVotes = votes;
				best = photoId;
			}
		}

		return best;
	}

	//------------------------------------------------------------------------------------------------
	//! Copy the vote counts onto the gallery records and save the gallery.
	protected void StoreVotes()
	{
		array<ref WP_PhotoRecord> filed = WP_PhotoStore.Get().GetFiled();
		if (!filed)
			return;

		foreach (WP_PhotoRecord record : filed)
		{
			if (record)
				record.m_iFrontPageVotes = GetVotes(record.m_iPhotoId);
		}

		WP_GalleryManager.Get().Save();
		WP_Log.Info(string.Format("Front page: readers' pick so far is photo #%1 (%2 players have voted)", GetReadersPick(), m_mVotes.Count()));
	}
}
