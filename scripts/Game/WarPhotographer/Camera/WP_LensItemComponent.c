// War Photographer: a spare lens as an inventory item.
// Owned by: Camera.
//
// Lenses are items: the one on the camera sits in the camera's lens mount (an attachment slot, WP_AttachmentLensMount),
// spares are in the photographer's inventory. Changing lens (H) swaps the two items on the server
// (WP_CameraComponent.ServerSwapLens); WP_CameraComponent.m_eLens follows the item in the mount.

[ComponentEditorProps(category: "GameScripted/WarPhotographer", description: "Spare camera lens")]
class WP_LensItemComponentClass : ScriptComponentClass
{
}

class WP_LensItemComponent : ScriptComponent
{
	static const ResourceName PREFAB_28 = "{5B1E7A3C9D2F4E61}Prefabs/Items/WarPhotographer/WP_Lens_28.et";
	static const ResourceName PREFAB_50 = "{6C2F8B4DAE305F72}Prefabs/Items/WarPhotographer/WP_Lens_50.et";
	static const ResourceName PREFAB_200 = "{7D309C5EBF416083}Prefabs/Items/WarPhotographer/WP_Lens_200.et";

	[Attribute(defvalue: "1", uiwidget: UIWidgets.ComboBox, desc: "Which lens this is", enums: ParamEnumArray.FromEnum(WP_ELens), category: "WarPhotographer")]
	protected WP_ELens m_eLens;

	//------------------------------------------------------------------------------------------------
	WP_ELens GetLens()
	{
		return m_eLens;
	}

	//------------------------------------------------------------------------------------------------
	static WP_LensItemComponent FromEntity(IEntity entity)
	{
		if (!entity)
			return null;

		return WP_LensItemComponent.Cast(entity.FindComponent(WP_LensItemComponent));
	}

	//------------------------------------------------------------------------------------------------
	static ResourceName GetPrefab(WP_ELens lens)
	{
		switch (lens)
		{
			case WP_ELens.WIDE_28: return PREFAB_28;
			case WP_ELens.TELE_200: return PREFAB_200;
		}
		return PREFAB_50;
	}

	//------------------------------------------------------------------------------------------------
	//! Is this lens in a camera's lens mount?
	static bool IsOnCamera(IEntity lens)
	{
		IEntity parent = lens.GetParent();
		if (!parent)
			return false;

		return parent.FindComponent(WP_CameraComponent) != null;
	}

	//------------------------------------------------------------------------------------------------
	//! Spare lenses character carries (not the ones on a camera). Works on clients too.
	static void FindCarriedBy(IEntity character, notnull array<WP_LensItemComponent> outLenses)
	{
		if (!character)
			return;

		InventoryStorageManagerComponent inventory = InventoryStorageManagerComponent.Cast(character.FindComponent(InventoryStorageManagerComponent));
		if (!inventory)
			return;

		array<IEntity> items = {};
		inventory.GetItems(items);
		foreach (IEntity item : items)
		{
			WP_LensItemComponent lens = FromEntity(item);
			if (lens && !IsOnCamera(item))
				outLenses.Insert(lens);
		}
	}

	//------------------------------------------------------------------------------------------------
	//! A carried spare of this lens, or null.
	static WP_LensItemComponent FindCarried(IEntity character, WP_ELens lens)
	{
		array<WP_LensItemComponent> lenses = {};
		FindCarriedBy(character, lenses);
		foreach (WP_LensItemComponent item : lenses)
		{
			if (item.GetLens() == lens)
				return item;
		}

		return null;
	}
}
