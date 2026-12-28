# Race menu for FNV / TTW: plan

Status (2026-12-28): plan agreed, nothing built. The engine facts below come from reading code. They are not tested in game.

## Goal

Replace the Reflectron screen with a full-screen menu in the vanilla Skyrim layout, styled like the Fallout 3 / New Vegas UI.

## Decisions

| Topic | Decision |
|---|---|
| Layout | Vanilla Skyrim: category bar on top, options below, panel on the left, character on the right |
| Style | Fallout fonts and HUD colour |
| Background | Dark studio, one lighting preset |
| Camera | Moves to face or body per category, plus manual zoom and rotate |
| Clothing | Engine default (most worn items come off) |
| Sliders | The vanilla set, with numeric values |
| Extra controls | Reset slider, reset all, randomize |
| Presets | Character Preset Menu must keep working |
| Controller | Basic: every option reachable and usable |
| Setup | TTW + Vanilla UI Plus (VUI+). Personal use first, public release maybe later |
| Testing | The user tests in the MO2 profile "Debug Mode", then in "Begin Again - Plus" |

Not in v1: mirrors, hidden face sliders, body sliders, tattoos, makeup, sculpting, thumbnails.

## Entry points

All of them use `Data\Menus\CharGen\race_sex_menu.xml`, so all of them get the new layout.

| Context | Command | Used by |
|---|---|---|
| 0, 1 | `ShowRaceMenu` | Doc Mitchell (`VCG01`), leaving Goodsprings (`VCG04ActivatorScript`), Vault 101 birth (`CG00`), Vault 101 exit |
| 2 | `ShowBarberMenu` | Sergio, Snowflake, Butch, Auto-Docs |
| 3 | `ShowPlasticSurgeonMenu` | Pinkerton, Auto-Docs, and TTW's edit of `VCG01` |

Contexts 2 and 3 show fewer categories. The layout must handle that.

## Approach

Keep the engine's `RaceSexMenu` logic. Change only how it is drawn, laid out and navigated.

Reference: [momusdigital/fnv_decomp](https://github.com/momusdigital/fnv_decomp) (PC 1.4.0.525).

| Address | Function | Why it matters |
|---|---|---|
| `0x007ac730` | `RaceSexMenu::Create` | Opens the menu, removes worn items, creates the device |
| `0x007acb60` | `RaceSexMenu::_Create` | Builds the 20 option lists, sets device model and zoom positions per context |
| `0x007af180` | `SetActiveList` | Switches category |
| `0x007b1b60` | `ZoomPlayer` | Slides the character between two positions (menu `+0xA0`..`+0xB4`) |
| `0x007b1970` | `RotatePlayer` | Rotates the character |
| `0x007fd6c0` | Rendered menu `OnMenuOpen` | Moves the player model to its own scene with lights and camera |
| `0x007fc970` | Rendered menu `Initialize` | Loads the device model, needs a node named `Screen` |
| `0x007fe1f0` | Rendered menu `Draw` | Draws the character, then the menu. Background colour is fixed here |

Do not use `bUseRenderedTerminals=0` as a shortcut. It also skips the code that sets up the character scene, so the menu would probably crash.

## Phases

### 0. Full-screen test (decides the approach)

Replace `Terminals\NV_reflectron_UI.NIF` with a flat full-screen `Screen` quad, and use a minimal `race_sex_menu.xml`.

Done when, in game at 2560x1440:
- the menu fills the screen with no stretching
- text is sharp
- mouse clicks land on the right items
- the character is visible

If this fails, the plugin must draw the menu itself. Stop and re-plan before doing that.

### 1. Layout

- Final XML: category bar, option list, sliders with values, key hints. It uses VUI+ fonts and settings.
- xNVSE plugin: category bar input, shorter category sets for contexts 2 and 3.
- Same quad for `BarberInterface01.NIF` and `PlasticSurgeryInterface01.NIF`.

Done when a full character can be created, saved and reloaded.

### 2. Character view

- Framing per category, a wider zoom range, dark background, lighting.

Done when face and full body are both framed well for both sexes and for short and tall races.

### 3. Extra controls

- Reset slider, reset all, randomize. Check first whether the PC exe still has the engine's own randomize function.

### 4. Compatibility

- Every entry point above
- Character Preset Menu, Real Time Menus, New Vegas Reloaded, controller plugin
- Full "Begin Again - Plus" profile

## Risks

- The menu texture may be too small for sharp full-screen text (phase 0).
- The quad size depends on `fDefaultFOV` x `fRenderedTerminalFOV`. The test ships one build per FOV (75 and 95). The plugin should set the size at run time (phase 1).
- The game's `ISTV.pso` shader splits the screen at u = 0.56 and enlarges the right part. The mod replaces it, so it needs Shader Loader - NVSE. Only the race menu uses this shader.
- The mouse code repeats that split (`Pick`, 0x007FB790). `RaceMenu.dll` turns it off. If the code in memory is not as expected, it changes nothing and says so in `Data\NVSE\Plugins\RaceMenu.log`.
- The game places the character left of centre, for the old face window. Phase 2 must move it to the right of the panel.
- Character Preset Menu may place its buttons by the old layout or hook the same functions.
- VUI+ is a UI replacement, not a framework. An update can rename the values we use.

## Before a public release

- Support setups without VUI+ and without TTW.
- Read VUI+'s `License.txt` before reusing its XML. It is not in the installed mod folder.

## Later ideas

- About 40 hidden face sliders. They have no labels, so each one needs a test and a name.
- Usable mirrors. The three vanilla models are plain scenery. Changing race or sex mid-game needs research into quests and mods first.
