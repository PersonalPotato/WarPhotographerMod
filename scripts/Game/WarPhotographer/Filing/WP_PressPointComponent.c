// War Photographer: a press point where film is filed (plan: WP_PressPointComponent).
// Owned by: Filing.
//
// Put this on any replicated entity (a tent, a radio table) together with an ActionsManagerComponent that has a
// WP_FileFilmAction. The action does the filing on the server through WP_PhotoStore; this component tells the
// player who filed how it went.
//
// Still to come: spare camera bodies and fresh rolls from the press point, faction restrictions (game-mode layer).

[ComponentEditorProps(category: "GameScripted/WarPhotographer", description: "Press point: file film rolls here")]
class WP_PressPointComponentClass : ScriptComponentClass
{
}

class WP_PressPointComponent : ScriptComponent
{
	[Attribute(defvalue: "Press point", desc: "Name shown in logs and feedback", category: "WarPhotographer")]
	protected string m_sDisplayName;

	//------------------------------------------------------------------------------------------------
	//! Server: file every roll with photos that user carries.
	void FileFilm(IEntity user)
	{
		if (!WP_PhotoStore.IsAuthority() || !user)
			return;

		int filerId = GetGame().GetPlayerManager().GetPlayerIdFromControlledEntity(user);
		array<ref WP_PhotoRecord> filed = WP_PhotoStore.Get().FileRollsCarriedBy(user, filerId);
		if (filed.IsEmpty())
			return;

		SendResult(filerId, FormatResult(filed));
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
