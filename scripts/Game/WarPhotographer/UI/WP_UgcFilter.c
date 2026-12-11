// War Photographer: hides other players' photos and typed captions from a player who blocked them or whose account
// isn't allowed user-generated content (platform privacy settings, child accounts, Xbox and PSN rules).
// Owned by: UI. Client only.
//
// The same rule vanilla uses for map markers (SCR_MapMarkerManagerComponent.CheckMarkersUserRestrictions): content made
// by another player is hidden when the local player lacks the UGC privilege
// (SocialComponent.IsPrivilegedTo(EUserInteraction.UserGeneratedContent)) or the interaction with its author is
// restricted, for example because one of them blocked the other (SocialComponent.IsRestricted(authorId, ...)).
// Block lists work across platforms, so this runs on PC too. Your own content always shows.
//
// What is user-generated here: the real image of a photo (author: the photographer) and a caption a player typed
// (author: whoever typed it). Automatic captions, scores, subjects and player names are the game's own and stay.
// A hidden image shows the captioned frame; a hidden caption prints the automatic one.
// Applied once to each page and contact sheet as it arrives (WP_FrontPageUI.Show, WP_ContactSheetUI.Show).

class WP_UgcFilter
{
	//------------------------------------------------------------------------------------------------
	//! The rule on its own, for the self-test. authorId 0 = unknown author (older data): shown when the local player
	//! is allowed UGC at all, since there is no one to check a block against.
	static bool Decide(int authorId, int localPlayerId, bool privileged, bool restricted)
	{
		if (authorId > 0 && authorId == localPlayerId)
			return true;

		if (!privileged)
			return false;

		if (authorId <= 0)
			return true;

		return !restricted;
	}

	//------------------------------------------------------------------------------------------------
	//! May this machine show content made by authorId?
	static bool CanShow(int authorId)
	{
		if (!WP_Settings.Get().m_bHideBlockedUgc || System.IsConsoleApp())
			return true;

#ifdef ENABLE_DIAG
		// One-machine check of how hidden content looks: treat every author, yourself included, as blocked
		if (System.IsCLIParam("wpUgcHideAll"))
			return false;
#endif

		int localPlayerId = SCR_PlayerController.GetLocalPlayerId();
		if (authorId > 0 && authorId == localPlayerId)
			return true;

		// Like vanilla: no social component (Workbench, a world without one) means no restrictions to apply
		SocialComponent social = GetSocialComponent();
		if (!social)
			return true;

		bool privileged = SocialComponent.IsPrivilegedTo(EUserInteraction.UserGeneratedContent);
		bool restricted;
		if (authorId > 0)
			restricted = social.IsRestricted(authorId, EUserInteraction.UserGeneratedContent);

		return Decide(authorId, localPlayerId, privileged, restricted);
	}

	//------------------------------------------------------------------------------------------------
	//! Front page entry: drop the image and the typed caption this player may not see.
	static void ApplyToEntry(notnull WP_FrontPageEntry entry)
	{
		if (!CanShow(entry.m_iPhotographerId))
			entry.m_bHideImage = true;

		if (entry.m_iCaptionById > 0 && !CanShow(entry.m_iCaptionById))
		{
			entry.m_sCaption = entry.m_sAutoCaption;
			entry.m_iCaptionById = 0;
		}
	}

	//------------------------------------------------------------------------------------------------
	static void ApplyToPage(notnull WP_FrontPage page)
	{
		array<WP_FrontPageEntry> entries = {};
		page.GetEntries(entries);
		foreach (WP_FrontPageEntry entry : entries)
		{
			ApplyToEntry(entry);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! Contact sheet frame: a carried roll's image, or a caption typed by someone else.
	static void ApplyToFrame(notnull WP_ContactFrame frame)
	{
		if (!CanShow(frame.m_iPhotographerId))
			frame.m_bHideImage = true;

		if (!frame.m_sCaption.IsEmpty() && frame.m_iCaptionById > 0 && !CanShow(frame.m_iCaptionById))
		{
			frame.m_sCaption = string.Empty;
			frame.m_iCaptionById = 0;
		}
	}

	//------------------------------------------------------------------------------------------------
	static void ApplyToSheet(notnull WP_ContactSheet sheet)
	{
		foreach (WP_ContactFrame frame : sheet.m_aFrames)
		{
			if (frame)
				ApplyToFrame(frame);
		}
	}

	//------------------------------------------------------------------------------------------------
	protected static SocialComponent GetSocialComponent()
	{
		PlayerController controller = GetGame().GetPlayerController();
		if (!controller)
			return null;

		return SocialComponent.Cast(controller.FindComponent(SocialComponent));
	}
}
