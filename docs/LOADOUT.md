# Loadout: press role, press vest, arsenal entries

Owned by the Loadout module (`scripts/Game/WarPhotographer/Loadout/`).

## What a press photographer gets

- The faction's rifleman uniform and helmet, with the vest swapped for the **press vest**.
- No weapons, grenades or magazines.
- One 35mm SLR camera and **3 fresh film rolls** (`WP_Settings.m_iPressStartRolls`). Exposed rolls stay in the
  inventory and drop on death (Filing). Fresh rolls are picked up from the arsenal or, later, the press point.

## Files

| File | What it is |
| --- | --- |
| `Prefabs/Characters/WarPhotographer/WP_PressVest.et` | Press vest. Placeholder: inherits the vanilla Lifchik chest rig until the real vest model exists |
| `Prefabs/Characters/WarPhotographer/WP_Character_Press_US.et` | US press photographer, inherits `Character_US_Rifleman` |
| `Prefabs/Characters/WarPhotographer/WP_Character_Press_USSR.et` | Soviet press photographer, inherits `Character_USSR_Rifleman` |
| `Configs/WarPhotographer/WP_PressItems.conf` | Arsenal catalog: press vest, camera, film roll |
| `WP_PressKit.c` | Prefab paths, the faction to press prefab map, and `Apply()`: strip weapons, add camera and rolls |
| `WP_PressKitComponent.c` | On the press character prefabs. Applies the kit on the server once, 0.5 s after spawn |
| `WP_PressPlayerLoadout.c` | The "Press Photographer" deploy menu entry and its slot limit |
| `WP_PressLoadoutManager.c` | `modded class SCR_LoadoutManager`: adds the press loadouts, enforces slots, shows press in every group |
| `WP_PressArsenalCatalog.c` | `modded class SCR_Faction`: adds the press items catalog to each listed faction's arsenal |

## How it hooks in

- **Deploy menu.** When any loadout manager is created (Conflict, Game Master, scenario worlds), a press loadout is
  appended for every faction that already has loadouts there and has a press prefab (US and USSR for now). Worlds
  don't need editing. If a world already lists a press character for a faction, nothing is added for that faction.
- **Group roles.** Factions with group roles configured only show the loadouts of the player's group role. The press
  loadout is added to every group's list, since the press role sits outside the squad structure.
- **Slots.** One press slot per faction for every 10 players on that faction (rounded up, at least 1, at most 3).
  Full slots grey the entry out on the client, and the server refuses the request.
- **Arsenals.** The vest, camera and film roll go into the merged ITEM catalog of each faction in
  `WP_Settings.m_aPressArsenalFactions` (US, USSR, FIA), so any arsenal of those factions offers them. No vanilla
  catalog file is overridden, so other gear mods still load.

## Settings (`WP_Settings`)

- `m_iPressStartRolls` (default 3)
- `m_iPlayersPerPressSlot` (default 10; 0 = no per-player limit)
- `m_iMaxPressSlotsPerFaction` (default 3; 0 = no cap)
- `m_aPressArsenalFactions` (default US, USSR, FIA)

## Adding a faction

Make a prefab that inherits that faction's rifleman like the US one, then add a `case` for its faction key in
`WP_PressKit.GetCharacterPrefab`. FIA has arsenal entries but no press character yet.

## Not done yet

- **Press vest look and name.** The vest is the Lifchik rig with its vanilla name. It needs its own model or a
  "PRESS" material, and its display name set on the vest's storage component in Workbench.
- Second lens and spare camera bodies (plan: "two lenses", "spare body from the press point").
- Picking up a weapon after spawning is not blocked yet.
- Independent wire photographer (neutral faction).
