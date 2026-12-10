// War Photographer: a press point where film is filed (plan: WP_PressPointComponent).
// Owned by: Filing.
//
// Put this on any replicated entity (a tent, a radio table) together with an ActionsManagerComponent that has a
// WP_FileFilmAction. The action does the filing on the server through WP_PhotoStore; this component tells the
// player who filed how it went.
//
// Filing hands in every roll with photos and tops the player's spare rolls up to m_iPressPointFreshRolls, so the
// press point is also where photographers get film. Then the filer's contact sheet opens (WP_PictureDesk), where
// they pick their selects for the front page; WP_ReviewContactSheetAction reopens it later. Still to come: spare
// camera bodies, faction restrictions (game-mode layer).

[ComponentEditorProps(category: "GameScripted/WarPhotographer", description: "Press point: file film rolls here")]
class WP_PressPointComponentClass : ScriptComponentClass
{
}

class WP_PressPointComponent : ScriptComponent
{
	[Attribute(defvalue: "Press point", desc: "Name shown in logs and feedback", category: "WarPhotographer")]
	protected string m_sDisplayName;

	//! Every press point in the current world, for the picture desk's "near a press point" check.
	protected static ref array<WP_PressPointComponent> s_aAll = {};

	//------------------------------------------------------------------------------------------------
	override void OnPostInit(IEntity owner)
	{
		super.OnPostInit(owner);
		s_aAll.Insert(this);
	}

	//------------------------------------------------------------------------------------------------
	override void OnDelete(IEntity owner)
	{
		s_aAll.RemoveItem(this);
		super.OnDelete(owner);
	}

	//------------------------------------------------------------------------------------------------
	//! The nearest press point within range metres of position, or null. Works on clients too.
	static WP_PressPointComponent FindNear(vector position, float range)
	{
		WP_PressPointComponent nearest;
		float nearestSq = range * range;
		foreach (WP_PressPointComponent pressPoint : s_aAll)
		{
			if (!pressPoint || !pressPoint.GetOwner())
				continue;

			float distSq = vector.DistanceSq(position, pressPoint.GetOwner().GetOrigin());
			if (distSq <= nearestSq)
			{
				nearest = pressPoint;
				nearestSq = distSq;
			}
		}

		return nearest;
	}

	//------------------------------------------------------------------------------------------------
	//! How many fresh rolls the press point would give user right now. Works on clients too.
	static int CountRollsToGive(IEntity user)
	{
		return Math.Max(WP_Settings.Get().m_iPressPointFreshRolls - WP_FilmRollComponent.CountFreshRolls(user), 0);
	}

	//------------------------------------------------------------------------------------------------
	//! Server: file every roll with photos that user carries, then top up their fresh rolls. If their camera's
	//! roll was filed, a fresh one is loaded in its place.
	void FileFilm(IEntity user)
	{
		if (!WP_PhotoStore.IsAuthority() || !user)
			return;

		WP_PhotoStore store = WP_PhotoStore.Get();
		int filerId = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(user);
		array<ref WP_PhotoRecord> filed = store.FileRollsCarriedBy(user, filerId);

		array<WP_FilmRollComponent> given = {};
		store.GiveFreshRolls(user, CountRollsToGive(user), given);

		bool hadLoadedRoll = WP_FilmRollComponent.FindLoadedRoll(user) != null;
		if (!hadLoadedRoll && !store.LoadFreshRoll(user) && !given.IsEmpty() && given[0])
			given[0].SetLoaded(true);	// new rolls may not show in the inventory until the insert completes

		string text;
		if (!filed.IsEmpty())
			text = FormatResult(filed);
		else
			text = string.Format("Nothing to file at %1.", m_sDisplayName);

		if (!given.IsEmpty())
			text += string.Format("\nCollected %1 fresh rolls.", given.Count());

		if (!filed.IsEmpty() || !given.IsEmpty())
			SendResult(filerId, text);

		// Straight to the contact sheet, with this filing's frames marked new
		if (!filed.IsEmpty() && WP_Settings.Get().m_bOpenContactSheetOnFiling)
		{
			array<int> newIds = {};
			foreach (WP_PhotoRecord record : filed)
			{
				newIds.Insert(record.m_iPhotoId);
			}

			WP_PictureDesk.Get().SendSheet(filerId, newIds);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Short readout for the filer: count, best photo and its breakdown. The full gallery and front page are UI's.
	protected string FormatResult(notnull array<ref WP_PhotoRecord> filed)
	{
		WP_PhotoRecord best;
		float sum;
		foreach (WP_PhotoRecord record : filed)
		{
			sum += record.m_fTotal;
			if (!best || record.m_fTotal > best.m_fTotal)
				best = record;
		}

		string text = string.Format("Filed %1 photos at %2. Average %3.", filed.Count(), m_sDisplayName, Math.Round(sum / filed.Count()));
		if (best)
			text += string.Format("\nBest: #%1 by %2, %3\n%4", best.m_iPhotoId, best.m_sPhotographerName, best.m_sMainSubject, best.FormatBreakdown());

		return text;
	}

	//------------------------------------------------------------------------------------------------
	protected void SendResult(int playerId, string text)
	{
		// Listen host or single player: the filer may be on this machine.
		ShowResultIfLocal(playerId, text);

		if (Replication.IsRunning())
			Rpc(RpcDo_FilingResult, playerId, text);
	}

	//------------------------------------------------------------------------------------------------
	//! The press point belongs to the server, so an owner RPC can't reach the filer. Broadcast and let each client
	//! check whether it is the one who filed.
	[RplRpc(RplChannel.Reliable, RplRcver.Broadcast)]
	protected void RpcDo_FilingResult(int playerId, string text)
	{
		ShowResultIfLocal(playerId, text);
	}

	//------------------------------------------------------------------------------------------------
	protected void ShowResultIfLocal(int playerId, string text)
	{
		PlayerController local = GetGame().GetPlayerController();
		if (!local || local.GetPlayerId() != playerId)
			return;

		// Stock hint box until the UI module has a filing screen.
		SCR_HintManagerComponent.ShowCustomHint(text, "Filed", 8);
	}

	//------------------------------------------------------------------------------------------------
	string GetDisplayName()
	{
		return m_sDisplayName;
	}
}
