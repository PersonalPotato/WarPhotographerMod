// War Photographer: the picture area of one photo on screen (contact sheet, front page).
// Owned by: UI. Client only.
//
// Real image capture is not built yet (research: /channel_private/photo-capture.md in the project notes), so every
// photo is drawn as a dark frame with its subject written in the middle. This class is the single seam for real
// pictures: once a capture module has a photo's image on this machine, it calls Register(photoId, path) and every
// screen that draws that photo through Create() shows the picture instead of the placeholder. Nothing else in the UI
// needs to change.
//
// Until then, the front page can show a live re-shoot of where the lead photo was taken instead (WP_PhotoReshoot).

void WP_PhotoRegistered(int photoId, string path);
typedef func WP_PhotoRegistered;

class WP_PhotoThumbnail
{
	protected static const int COLOR_PLACEHOLDER = 0xFF2A2A2A;
	protected static const int COLOR_PLACEHOLDER_TEXT = 0xFFD8D8D8;
	protected static const int COLOR_IMAGE_TINT = 0xFFFFFFFF;

	//! Photo id -> image path on this machine. Reset when the world changes (photo ids restart).
	protected static ref map<int, string> s_mImages;
	protected static BaseWorld s_World;
	protected static ref ScriptInvokerBase<WP_PhotoRegistered> s_OnRegistered;

	//------------------------------------------------------------------------------------------------
	protected static map<int, string> GetImages()
	{
		BaseWorld world = GetGame().GetWorld();
		if (!s_mImages || s_World != world)
		{
			s_mImages = new map<int, string>();
			s_World = world;
		}

		return s_mImages;
	}

	//------------------------------------------------------------------------------------------------
	//! For the capture module: the picture for photoId is now on this machine at path, a texture the engine can load
	//! (for example an uncompressed DDS written to $profile after the photo arrived from the server).
	static void Register(int photoId, string path)
	{
		if (path.IsEmpty())
			return;

		GetImages().Set(photoId, path);
		GetOnRegistered().Invoke(photoId, path);
	}

	//------------------------------------------------------------------------------------------------
	//! Invoked (photoId, path) when a picture arrives, so a screen already showing that photo can swap it in
	//! (the front page drops its re-shoot for the real image).
	static ScriptInvokerBase<WP_PhotoRegistered> GetOnRegistered()
	{
		if (!s_OnRegistered)
			s_OnRegistered = new ScriptInvokerBase<WP_PhotoRegistered>();

		return s_OnRegistered;
	}

	//------------------------------------------------------------------------------------------------
	static void Unregister(int photoId)
	{
		GetImages().Remove(photoId);
	}

	//------------------------------------------------------------------------------------------------
	static bool HasImage(int photoId)
	{
		return GetImages().Contains(photoId);
	}

	//------------------------------------------------------------------------------------------------
	//! Build the picture area for photoId inside parent (a frame) at x, y with size w x h, in reference units.
	//! Shows the registered image if there is one, otherwise a placeholder frame with placeholderText (usually the
	//! subject) in the middle. Returns the frame, so callers can lay labels over the picture.
	//! With no image and a reshoot given (WP_PhotoReshoot.FromEntry), the live re-shoot replaces the placeholder;
	//! the caller keeps the reshoot and stops it when the screen closes.
	//! allowImage false: show the placeholder (or re-shoot) even if the image is here, for a photographer this player
	//! may not see (WP_UgcFilter).
	static FrameWidget Create(notnull Widget parent, int photoId, string placeholderText, float x, float y, float w, float h, float textSize, WP_PhotoReshoot reshoot = null, bool allowImage = true)
	{
		FrameWidget photo = WP_UIHelper.CreateFrame(parent);
		if (!photo)
			return null;

		WP_UIHelper.Place(photo, x, y, w, h);

		string path;
		bool hasImage = allowImage && GetImages().Find(photoId, path);
		if (!hasImage && reshoot && reshoot.Start(photo))
			return photo;

		Widget fill = WP_UIHelper.CreateRect(photo, COLOR_PLACEHOLDER);
		WP_UIHelper.FillParent(fill);

		if (hasImage && TryShowImage(photo, path))
			return photo;

		string text = placeholderText;
		if (text.IsEmpty())
			text = "Untitled";

		float inset = Math.Max(w * 0.05, 4);
		TextWidget what = WP_UIHelper.CreateText(photo, text, WP_UIHelper.FONT_BODY, textSize, COLOR_PLACEHOLDER_TEXT, true);
		if (what)
		{
			WP_UIHelper.Place(what, inset, h * 0.36, w - 2 * inset, h * 0.36);
			what.SetFlags(WidgetFlags.CENTER);
		}

		return photo;
	}

	//------------------------------------------------------------------------------------------------
	protected static bool TryShowImage(notnull Widget photo, string path)
	{
		ImageWidget image = WP_UIHelper.CreateRect(photo, COLOR_IMAGE_TINT);
		if (!image)
			return false;

		// Captured photos are written to the profile folder, not packed in the addon.
		if (image.LoadImageTexture(0, path, false, true) && image.SetImage(0))
		{
			WP_UIHelper.FillParent(image);
			return true;
		}

		WP_Log.Warning("Photo image could not be loaded, showing the placeholder: " + path);
		image.RemoveFromHierarchy();
		return false;
	}
}
