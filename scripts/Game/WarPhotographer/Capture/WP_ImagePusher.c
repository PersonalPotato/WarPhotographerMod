// War Photographer: sends the front page's photos to every player at round end.
// Owned by: Capture. Server only. Started by WP_FrontPageDesk.Publish (GameMode).
//
// The page text goes out first (WP_FrontPageDesk). Then images stream in page order: the lead to everyone, then each
// supporting photo, inside a server-wide budget (m_iImagePushBytesPerSec) and a per-player cap
// (m_iImagePushPlayerBytesPerSec). A 720x480 photo is about 170 KB, so a 5-photo page is about 850 KB a player.
//   - A photo's own photographer already has it (their machine took it), so they are skipped.
//   - A photo whose upload is still under way when the round ends goes out as soon as it lands (checked each tick).
//   - A player who connects while the page is up gets the page (WP_FrontPageDesk.SendPageTo) and then the images.
// Clients write each image and register it (WP_ImageReceiver), and the open page swaps in the picture.

class WP_PushTransfer
{
	int m_iPlayerId;
	int m_iPhotoId;
	int m_iPriority;		//!< place on the page, 0 = lead
	int m_iNextPart;
}

class WP_ImagePusher
{
	protected static const int TICK_MS = 100;

	protected static ref WP_ImagePusher s_Instance;
	protected static BaseWorld s_World;

	protected ref array<int> m_aPhotoIds = {};				//!< page order, lead first
	protected ref array<ref WP_PushTransfer> m_aTransfers = {};
	protected ref set<string> m_sQueued = new set<string>();	//!< "player:photo" already queued or sent
	protected ref set<int> m_sPlayersWithPage = new set<int>();
	protected ref map<int, int> m_mPlayerBytesThisTick = new map<int, int>();
	protected ref array<int> m_aPart = {};
	protected bool m_bActive;
	protected int m_iLastTick;
	protected float m_fAllowance;
	protected int m_iBytesSent;
	protected int m_iStarted;

	//------------------------------------------------------------------------------------------------
	static WP_ImagePusher Get()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_Instance || s_World != world)
		{
			if (s_Instance)
				s_Instance.Stop();

			s_World = world;
			s_Instance = new WP_ImagePusher();
		}

		return s_Instance;
	}

	//------------------------------------------------------------------------------------------------
	//! Server: the page went out to playersWithPage; push photoIds (page order, lead first) to everyone.
	void Start(notnull array<int> photoIds, notnull array<int> playersWithPage)
	{
		if (!IsAuthority())
			return;

		Stop();
		if (!WP_Settings.Get().m_bPhotoImages || photoIds.IsEmpty())
			return;

		m_aPhotoIds.Copy(photoIds);
		foreach (int playerId : playersWithPage)
		{
			m_sPlayersWithPage.Insert(playerId);
		}

		m_bActive = true;
		m_iStarted = System.GetTickCount();
		m_iLastTick = m_iStarted;
		m_fAllowance = 0;
		m_iBytesSent = 0;
		GetGame().GetCallqueue().CallLater(Tick, TICK_MS, true);
		WP_Log.Debug(string.Format("Image push: started for %1 photos", photoIds.Count()));
	}

	//------------------------------------------------------------------------------------------------
	void Stop()
	{
		if (m_bActive)
			GetGame().GetCallqueue().Remove(Tick);

		m_bActive = false;
		m_aPhotoIds.Clear();
		m_aTransfers.Clear();
		m_sQueued.Clear();
		m_sPlayersWithPage.Clear();
	}

	//------------------------------------------------------------------------------------------------
	protected void Tick()
	{
		WP_Settings settings = WP_Settings.Get();
		int now = System.GetTickCount();
		int elapsed = now - m_iLastTick;
		m_iLastTick = now;

		QueueNewWork();

		// Budget carries over a little, so a slow frame doesn't lose bandwidth, but never piles up past a second's worth
		m_fAllowance += settings.m_iImagePushBytesPerSec * elapsed / 1000.0;
		if (m_fAllowance > settings.m_iImagePushBytesPerSec)
			m_fAllowance = settings.m_iImagePushBytesPerSec;

		int playerCap = settings.m_iImagePushPlayerBytesPerSec * TICK_MS / 1000;
		if (playerCap < settings.m_iImagePartInts * 4)
			playerCap = settings.m_iImagePartInts * 4;

		m_mPlayerBytesThisTick.Clear();
		SendParts(playerCap);
	}

	//------------------------------------------------------------------------------------------------
	//! Find players who joined after the page went out, and (player, photo) pairs that can go now.
	protected void QueueNewWork()
	{
		PlayerManager playerManager = GetGame().GetPlayerManager();
		array<int> players = {};
		playerManager.GetPlayers(players);
		WP_ImageStore store = WP_ImageStore.Get();

		foreach (int playerId : players)
		{
			SCR_PlayerController controller = SCR_PlayerController.Cast(playerManager.GetPlayerController(playerId));
			if (!controller)
				continue;

			if (!m_sPlayersWithPage.Contains(playerId))
			{
				WP_FrontPageDesk.Get().SendPageTo(playerId);
				m_sPlayersWithPage.Insert(playerId);
			}

			for (int priority = 0; priority < m_aPhotoIds.Count(); priority++)
			{
				int photoId = m_aPhotoIds[priority];
				string key = string.Format("%1:%2", playerId, photoId);
				if (m_sQueued.Contains(key) || !store.HasImage(photoId))
					continue;

				m_sQueued.Insert(key);

				// The photographer's own machine has it already (unless testing the push on one machine)
				if (store.GetUploaderId(photoId) == playerId && !PushToSelf())
					continue;

				WP_PushTransfer transfer = new WP_PushTransfer();
				transfer.m_iPlayerId = playerId;
				transfer.m_iPhotoId = photoId;
				transfer.m_iPriority = priority;
				InsertByPriority(transfer);
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	protected void InsertByPriority(WP_PushTransfer transfer)
	{
		for (int i = 0; i < m_aTransfers.Count(); i++)
		{
			if (m_aTransfers[i].m_iPriority > transfer.m_iPriority)
			{
				m_aTransfers.InsertAt(transfer, i);
				return;
			}
		}

		m_aTransfers.Insert(transfer);
	}

	//------------------------------------------------------------------------------------------------
	//! Round-robin over the transfers of the most urgent photo still going, one part each per round, until the
	//! budget runs out. Then the next photo. Players at their cap wait for the next tick.
	protected void SendParts(int playerCap)
	{
		WP_Settings settings = WP_Settings.Get();
		WP_ImageStore store = WP_ImageStore.Get();
		PlayerManager playerManager = GetGame().GetPlayerManager();
		int partInts = settings.m_iImagePartInts;

		bool sentAny = true;
		while (sentAny && m_fAllowance >= partInts * 4 && !m_aTransfers.IsEmpty())
		{
			sentAny = false;
			int priority = m_aTransfers[0].m_iPriority;
			for (int i = 0; i < m_aTransfers.Count(); i++)
			{
				WP_PushTransfer transfer = m_aTransfers[i];
				if (transfer.m_iPriority != priority)
					break;

				if (m_fAllowance < partInts * 4)
					break;

				if (m_mPlayerBytesThisTick.Get(transfer.m_iPlayerId) >= playerCap)
					continue;

				array<int> ints = store.GetImage(transfer.m_iPhotoId);
				SCR_PlayerController controller = SCR_PlayerController.Cast(playerManager.GetPlayerController(transfer.m_iPlayerId));
				if (!ints || !controller)
				{
					// Evicted from the cache, or the player left
					m_aTransfers.RemoveOrdered(i);
					i--;
					continue;
				}

				int partCount = (ints.Count() + partInts - 1) / partInts;
				int first = transfer.m_iNextPart * partInts;
				int count = ints.Count() - first;
				if (count > partInts)
					count = partInts;

				m_aPart.Resize(count);
				for (int k = 0; k < count; k++)
				{
					m_aPart[k] = ints[first + k];
				}

				controller.WP_SendPushedImagePart(transfer.m_iPhotoId, store.GetLongSide(transfer.m_iPhotoId), transfer.m_iNextPart, partCount, ints.Count(), store.GetChecksum(transfer.m_iPhotoId), m_aPart);

				int bytes = count * 4;
				m_fAllowance -= bytes;
				m_iBytesSent += bytes;
				m_mPlayerBytesThisTick.Set(transfer.m_iPlayerId, m_mPlayerBytesThisTick.Get(transfer.m_iPlayerId) + bytes);
				sentAny = true;

				transfer.m_iNextPart++;
				if (transfer.m_iNextPart >= partCount)
				{
					WP_Log.Debug(string.Format("Image push: photo #%1 to player %2 done (%3 KB pushed so far, %4 ms)",
						transfer.m_iPhotoId, transfer.m_iPlayerId, m_iBytesSent / 1024, System.GetTickCount() - m_iStarted));
					m_aTransfers.RemoveOrdered(i);
					i--;
				}
			}
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Send a small image to one player in one go (contact thumbnails, about 19 KB: 3 parts). Callers keep the rate
	//! down: thumbnails arrive no faster than the photographer's upload limit.
	static void SendWhole(notnull SCR_PlayerController controller, int photoId, int longSide, notnull array<int> ints, int checksum)
	{
		int partInts = WP_Settings.Get().m_iImagePartInts;
		int partCount = (ints.Count() + partInts - 1) / partInts;
		array<int> part = {};
		for (int index = 0; index < partCount; index++)
		{
			int first = index * partInts;
			int count = ints.Count() - first;
			if (count > partInts)
				count = partInts;

			part.Resize(count);
			for (int k = 0; k < count; k++)
			{
				part[k] = ints[first + k];
			}

			controller.WP_SendPushedImagePart(photoId, longSide, index, partCount, ints.Count(), checksum, part);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Diag builds, -wpPushToSelf: push every photo to its own photographer too, and have the receiver replace the
	//! local image with the pushed copy, so the push and receive path can be tested on a single machine.
	static bool PushToSelf()
	{
	#ifdef ENABLE_DIAG
		return System.IsCLIParam("wpPushToSelf");
	#else
		return false;
	#endif
	}

	//------------------------------------------------------------------------------------------------
	//! Transfers still going (self-test, debugging).
	int GetPendingCount()
	{
		return m_aTransfers.Count();
	}

	//------------------------------------------------------------------------------------------------
	protected bool IsAuthority()
	{
		return !Replication.IsRunning() || Replication.IsServer();
	}
}
