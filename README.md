# Reflectron - A (Slightly Better) Race Menu

Reflectron replaces the character creation, barber and plastic surgery menus in Fallout: New Vegas. It uses a full-screen layout based on Skyrim's character editor and shows your character in the game world.

Reflectron adds 41 sliders and shows numeric values. Features has 22 new face shape sliders. Skin Tone has 19 more, including controls for eyebrow thickness, eyeshadow and beard shading.

## Installation

Requires Fallout: New Vegas 1.4.0.525 on Windows, [xNVSE](https://github.com/xNVSE/NVSE/releases), [Vanilla UI Plus](https://www.moddb.com/mods/vanilla-ui-plus/addons/vanilla-ui-plus-nv) and [Shader Loader](https://www.nexusmods.com/newvegas/mods/87814). The layout supports 16:9 displays.

Under **Assets** on the [Releases page](https://github.com/Noklef/FNV-Reflectron-Race-Menu/releases), download `Reflectron-<version>.zip`. Install it with Mod Organizer 2, place Reflectron **below Vanilla UI Plus** in the left pane and launch the game with xNVSE.

To try the menu on an existing character, make a separate save first. Run `ShowRaceMenu`, `ShowBarberMenu` or `ShowPlasticSurgeonMenu` in the console.

## Controls

| Action                                   | Keyboard and mouse   | Controller               |
| ---------------------------------------- | -------------------- | ------------------------ |
| Switch tabs                              | Shift + Left / Right | LT / RT                  |
| Select                                   | Click or Enter       | A                        |
| Rotate                                   | Left-drag            | Right stick left / right |
| Zoom                                     | Mouse wheel          | Right stick up / down    |
| Reset the highlighted slider             | R                    | X                        |
| Undo                                     | Z                    | Back                     |
| Toggle camera mode                       | C                    | Start                    |
| Cycle the light (low, medium, high, off) | L                    | Y                        |

Camera mode hides the panel and allows a full-body view. Left-drag to orbit and right-drag to pan. On a controller, use the right stick to orbit, the left stick to pan and LT / RT to zoom. Leaving camera mode restores the previous view.

### Reset and undo

Reset returns a slider to its value when you opened the menu. Changing sex, race or preset sets a new starting point. For Age and Preset changes, use Undo.

On the Face tab, **Randomize** changes face shape and skin tone. **Reset all sliders** restores both, plus age and hair colour. Both options keep the current hairstyle, facial hair and eyes.

Undo keeps up to 32 steps until you close the menu. Edits within half a second of each other count as one step.

## Settings

Use [MCM](https://www.nexusmods.com/newvegas/mods/42507) with [MCM Extender](https://www.nexusmods.com/newvegas/mods/93642) or create `Data\Config\Reflectron.ini` with these defaults.

```ini
[General]
bAnimate=1
iGuiScale=80
```

Set `bAnimate` to `0` to disable animation. Set `iGuiScale` to a percentage from `60` to `100`. Changes apply the next time you open the menu.

## Compatibility

Tested with Tale of Two Wastelands on Begin Again - Plus at 2560×1440, with Character Preset Menu, Real Time Menus and lStewieAl's Tweaks. Standalone New Vegas and controller input are untested.

If the old menu appears or clicks miss their targets, check that Reflectron wins file conflicts for `Menus\Chargen\race_sex_menu.xml`, `Shaders\Loose\ISTV.pso` and the meshes in `Meshes\Terminals`.

The Vault 101 birth scene uses a dark studio. If the studio appears elsewhere, check `Data\NVSE\Plugins\Reflectron.log` for rendering errors. In MO2, check the Overwrite folder.

## Building

Install Node.js, Visual Studio Build Tools with x86 C++ support and a Windows SDK that includes `fxc.exe`. Run `node build.js` from the repository root to build and test the plugin and create `dist\Reflectron.zip`.

Game addresses from [momusdigital/fnv_decomp](https://github.com/momusdigital/fnv_decomp).

## AI disclosure

Claude Code and Codex helped write and review Reflectron's code and documentation.
