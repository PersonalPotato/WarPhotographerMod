// War Photographer: small widget helpers shared by the UI module. All UI is built from script (no .layout files),
// so these keep the widget creation boilerplate in one place.
// Owned by: UI.

class WP_UIHelper
{
	static const ResourceName FONT_BODY = "{E2CBA6F76AAA42AF}UI/Fonts/Roboto/Roboto_Regular.fnt";
	static const ResourceName FONT_CONDENSED = "{3E7733BAC8C831F6}UI/Fonts/RobotoCondensed/RobotoCondensed_Regular.fnt";
	static const ResourceName FONT_HEADLINE = "{EABA4FE9D014CCEF}UI/Fonts/RobotoCondensed/RobotoCondensed_Bold.fnt";

	//------------------------------------------------------------------------------------------------
	//! Stretch a widget over its parent (frame or workspace slot).
	static void FillParent(notnull Widget w)
	{
		FrameSlot.SetAnchorMin(w, 0, 0);
		FrameSlot.SetAnchorMax(w, 1, 1);
		FrameSlot.SetOffsets(w, 0, 0, 0, 0);
	}

	//------------------------------------------------------------------------------------------------
	//! Place a widget inside a frame parent, in reference units from the parent's top-left corner.
	static void Place(notnull Widget w, float x, float y, float width, float height)
	{
		FrameSlot.SetAnchorMin(w, 0, 0);
		FrameSlot.SetAnchorMax(w, 0, 0);
		FrameSlot.SetAlignment(w, 0, 0);
		FrameSlot.SetPos(w, x, y);
		FrameSlot.SetSize(w, width, height);
	}

	//------------------------------------------------------------------------------------------------
	static FrameWidget CreateFrame(notnull Widget parent)
	{
		return FrameWidget.Cast(GetGame().GetWorkspace().CreateWidget(WidgetType.FrameWidgetTypeID, WidgetFlags.VISIBLE | WidgetFlags.IGNORE_CURSOR, Color.FromInt(Color.WHITE), 0, parent));
	}

	//------------------------------------------------------------------------------------------------
	//! Solid colour rectangle. color is ARGB.
	static ImageWidget CreateRect(notnull Widget parent, int color, int sort = 0)
	{
		return ImageWidget.Cast(GetGame().GetWorkspace().CreateWidget(WidgetType.ImageWidgetTypeID, WidgetFlags.VISIBLE | WidgetFlags.IGNORE_CURSOR | WidgetFlags.BLEND | WidgetFlags.STRETCH, Color.FromInt(color), sort, parent));
	}

	//------------------------------------------------------------------------------------------------
	static TextWidget CreateText(notnull Widget parent, string text, ResourceName font, float size, int color, bool wrap = false, int sort = 1)
	{
		WidgetFlags flags = WidgetFlags.VISIBLE | WidgetFlags.IGNORE_CURSOR | WidgetFlags.BLEND | WidgetFlags.NO_LOCALIZATION;
		if (wrap)
			flags = flags | WidgetFlags.WRAP_TEXT;

		TextWidget w = TextWidget.Cast(GetGame().GetWorkspace().CreateWidget(WidgetType.TextWidgetTypeID, flags, Color.FromInt(color), sort, parent));
		if (!w)
			return null;

		w.SetFont(font);
		int fontSize = Math.Round(size);
		w.SetExactFontSize(fontSize);
		w.SetTextWrapping(wrap);
		w.SetText(text);
		return w;
	}
}
