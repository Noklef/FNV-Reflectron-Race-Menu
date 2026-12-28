# Race menu for FNV / TTW: plan

Status (2026-12-28): phases 0 to 3 are done, tested in game at 2560x1440 (Begin Again - Plus). Phase 4 is done. Phases 5 and 6 are built, not tested in game. Next: phase 7, body and race.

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
| lStewieAl's Tweaks | Works with it, does not need it. Its settings file stays as the modlist sets it. Our plugin decides if the character moves, not its `bNoAnims` |
| Testing | The user tests in the MO2 profile "Debug Mode", then in "Begin Again - Plus" |

Not planned: mirrors, tattoos, sculpting, thumbnails, search in lists, redo, before / after view.

## Compared with the Skyrim race menu

The later phases close the gaps with the vanilla Skyrim menu.

| Skyrim has | We have | Gap |
|---|---|---|
| Category bar, face and body camera, zoom, rotate | Yes | None |
| Presets, hair, facial hair, eyes, skin tone | Yes | None |
| Sliders for nose, jaw, cheeks, mouth, brow, eyes | 53 of 56 shape sliders | None. The other 3 nearly repeat one we have |
| Brow type, eye liner and shadow, lip colour | 31 of 33 skin sliders | None. The other 2 (eye colour) have no visible effect |
| A character that moves | On Sex and Race | None |
| Weight slider | No | Phase 7 |
| Race description | No | Phase 7 |
| Scars, dirt, complexion, war paint | No | Not planned. No game support found, needs new textures |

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

### 0. Full-screen test (done)

Replace `Terminals\NV_reflectron_UI.NIF` with a flat full-screen `Screen` quad, and use a minimal `race_sex_menu.xml`.

Done when, in game at 2560x1440:
- the menu fills the screen with no stretching
- text is sharp
- mouse clicks land on the right items
- the character is visible

If this fails, the plugin must draw the menu itself. Stop and re-plan before doing that.

### 1. Layout (done)

- Final XML: category bar, option list, sliders with values, key hints. It uses VUI+ fonts and settings.
- xNVSE plugin: category bar input, shorter category sets for contexts 2 and 3.
- Same quad for `BarberInterface01.NIF` and `PlasticSurgeryInterface01.NIF`.

How it works:
- Tabs and their option lists: Sex 0, Race 1, Face 2, Features 9 (sub-lists 10-18), Skin tone 19, Eyes 8, Hair 5, Hair color 6, Facial hair 7. The XML decides which tabs are visible. The plugin gives it the context (`user7`) and the sex (`user8`).
- The engine lists 3 (Hair) and 4 (Customize) only link to other lists. The plugin opens Hair style and Features in their place.
- The plugin keeps menu `+0x120` (the "last list") equal to the open list, so DONE is available everywhere.
- Before the menu opens, the plugin sets `fRaceSexMenuScale` from the FOV, and the same distance and offsets for all contexts. One zip fits all FOVs.
- Style: font 3, flat dark panels, thin lines and fades from the shared interface atlas. The game cannot scale text from XML, only the font can change. The text baseline is 16 units below the `y` of a text tile.
- Limits: tab names are English only. 16:9 screens only.

Done when a full character can be created, saved and reloaded.

### 2. Character view (done)

- Framing per category, a wider zoom range, dark background, lighting.

How it works:
- Sex and Race show the full body, all other lists show head and shoulders. The zoom range goes from the face only to the full body. The distances follow the height of the character.
- The game's camera view is square, but its picture is 4:3, so the character looked 1.33 times too wide. The plugin sets a 4:3 view. It also shifts the view, so the character stands right of the panel and is still seen from the front.
- `PlayerFaceLights01.NIF` holds three lights. The plugin keeps them fixed to the camera while the character turns.
- lStewieAl's Tweaks (`bImprovedRaceMenu`) raises the zoom limit from 1 to 6. The plugin sets it back to 1, which is the full body. Its panning with the right mouse button keeps working. Its `bNoAnims = 1` freezes the character, and Begin Again uses that setting. See phase 5.
- The background colour is in the code of `Draw` (0x007FE1F0). If the plugin does not find it there, the colour stays as it was, and `RaceMenu.log` says so.

Done when face and full body are both framed well for both sexes and for short and tall races.

### 3. Extra controls (done)

- Reset slider, reset all, randomize.

How it works:
- Randomize is the game's own item in the Face list (`RandomizeCallback`, 0x007B51F0). It changes the face shape and skin tone, and keeps the hair and eyes. The mod adds nothing to it.
- R, or X on a controller, resets the highlighted slider. `_PCButton_R` in the XML makes the game click a tile when R is pressed.
- "Reset all sliders" in the Face list asks first. It resets the features, skin tone, age and hair colour, not the hair style, eyes or facial hair.
- The start point is the character when the menu opened, or after the last new sex, race or preset. So a reset can undo Randomize.
- Limits: R does nothing on the Preset and Age sliders of the Face list, because the game does not know their value when the menu opens. The new texts are English only.

Done when both resets and Randomize work in game, also after a new race and after a loaded preset.

### 4. One mod (done)

- FOV: done in phase 1. The plugin reads the FOV each time the menu opens. The two test mods (FOV75, FOV95) are identical.
- One mod, `Race Menu`, replaces them.
- Screen shape: stays 16:9 only for now.

### 5. Movement and undo (built)

- The character moves on Sex and Race, and stands still for the face. This must work with every `bNoAnims` value of lStewieAl's Tweaks, without a change to its file.
- Undo with a key and a controller button, for every change. No redo.

How it works:
- The game animates the character with a call at 0x007FE545. lStewieAl's Tweaks puts its own call there. The plugin puts its call there each time the menu opens, so it has the last word.
- Z, or Back on a controller. Y is not free: lStewieAl's Tweaks uses it to pan.
- The plugin compares the character with the last frame. So one place finds every change, also from Character Preset Menu. It keeps 32 steps.
- Changes less than half a second apart are one step. So a held key is one step, and so are two very fast clicks.
- To undo a new sex or race, the plugin clicks the old one. The game then also restores the body and the race effects. The menu stays on that list.

Done when each kind of change can be undone in game, and the character moves only in the body view.

### 6. All face sliders (built)

- Add the sliders that the game hides. The names are in the game's own file, `facegen\si.ctl`.

How it works:
- 22 shape sliders in Features and 19 skin sliders in Skin tone, after the game's own. Each one was drawn on the game's male head at both ends of its range.
- Left out: shape 10 (the same as the jaw slider), 34 (lip size in reverse), 51 (a second "sellion depth"), tone 20 and 21 (eye colour, no visible effect).
- The skin sliders must stay in list 19. The game reads every slider in lists 10-18 as a shape slider.
- The 26 controls for asymmetry are not used: the game's slider code only handles the symmetric ones.
- `[E]` in front of a name marks the experimental sliders. Remove it when they are accepted.
- Limits: the new names are English only.

Done when the new sliders work in game for both sexes, also with reset and undo.

### 7. Body and race

- Weight and height sliders. The race menu already scales the character with both values. Check first if the game keeps them for the player after a save, and what height does to gameplay.
- Race description, from the race itself. Check first if the races have a useful text.

### 8. Final checks

- Every entry point above
- Framing of short and tall races, and of the barber and surgeon screens (no result from phase 2)
- Character Preset Menu, Real Time Menus, New Vegas Reloaded, controller plugin
- Full "Begin Again - Plus" profile

## Risks

- The menu texture may be too small for sharp full-screen text (phase 0).
- The quad size depends on `fDefaultFOV` x `fRenderedTerminalFOV`. The plugin sets the size each time the menu opens.
- The game's `ISTV.pso` shader splits the screen at u = 0.56 and enlarges the right part. The mod replaces it, so it needs Shader Loader - NVSE. Only the race menu uses this shader.
- The mouse code repeats that split (`Pick`, 0x007FB790). `RaceMenu.dll` turns it off. If the code in memory is not as expected, the plugin changes nothing and says so in `Data\NVSE\Plugins\RaceMenu.log`.
- Character Preset Menu may place its buttons by the old layout or hook the same functions.
- VUI+ is a UI replacement, not a framework. An update can rename the values we use.

## Before a public release

- Support setups without VUI+ and without TTW.
- Read VUI+'s `License.txt` before reusing its XML. It is not in the installed mod folder.

## Later ideas

- Other screen shapes: 16:10, 4:3, 21:9 and 32:9.
- Show or hide the clothing, and a choice of lighting. Skyrim has neither.
- Usable mirrors. The three vanilla models are plain scenery. Changing race or sex mid-game needs research into quests and mods first.
