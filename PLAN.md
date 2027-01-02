# Reflectron v1.0

Character creation, haircuts and plastic surgery share the game's `RaceSexMenu`. The [xNVSE plugin](plugin/racemenu.cpp) handles input, character edits and the camera. The [menu XML](src/Menus/Chargen/race_sex_menu.xml) controls the layout and which tabs appear.

## Menu layout

The plugin passes three values to the root menu tile.

| XML trait | Value |
| --- | --- |
| `user7` | Menu type. 0 and 1 open the full editor, 2 opens the barber menu and 3 opens the surgeon menu. |
| `user8` | Character sex. 0 for male, 1 for female. |
| `user9` | Interface scale. 0.2 to 1.0, with a default of 0.8. |

The [build script](build.js) generates a full-screen mesh for each terminal model. The replacement [shader](shaders/ISTV.hlsl) and the mouse coordinates in `FORenderedMenu::Pick` must use the same screen area or clicks will miss their targets.

## Character preview

Barbers and surgeons leave the character standing where the menu opened. During Doc Mitchell's intro, the plugin recognises the starting position beside the bed and seats the character on the mattress.

At Vault 101, Reflectron checks the stage of the `CG00` quest to identify the birth scene. Stages 42–61 use the dark studio. When the character leaves Vault 101, the preview shows them in the vault.

The plugin renders the world from a second camera. Sex and Race use a wider view. The other tabs zoom in on the face. Camera mode hides the panel and allows full-body zoom, rotation and panning. If the world render fails, the menu falls back to the studio.

## Sliders and undo

Reflectron adds 22 face shape sliders under Features and 19 under Skin Tone. The game treats lists 10–18 as face shape controls, so skin tone sliders belong in list 19.

Reset uses the values from when the menu opened. Changing sex, race or preset sets a new starting point. Undo keeps up to 32 steps per session and groups changes made up to half a second apart.

## Technical limits

- The plugin uses addresses for FalloutNV.exe 1.4.0.525.
- The layout uses Vanilla UI Plus fonts and settings. The new tab and slider labels are in English.
- The free camera can pass through walls, characters and terrain.
