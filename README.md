# Reflectron - A (Slightly Better) Race Menu

Reflectron replaces the character creation, barber and plastic surgery menus in Fallout: New Vegas with a full-screen editor based on Skyrim's race menu.

Your character stays in the game world while you edit. At Sergio's, you can swing the camera around the barber chair to check the back of your haircut.

Reflectron adds 41 sliders and shows the value of each slider as you adjust it. You'll find 22 new face shape sliders under Features and 19 more under Skin Tone, including eyebrow thickness, eyeshadow and beard shading.

## Requirements

- Fallout: New Vegas 1.4.0.525
- [xNVSE](https://github.com/xNVSE/NVSE/releases)
- [Shader Loader](https://www.nexusmods.com/newvegas/mods/87814)
- [Vanilla UI Plus](https://www.moddb.com/mods/vanilla-ui-plus/addons/vanilla-ui-plus-nv)

### Optional

To change settings in game, install both mods.

- [The Mod Configuration Menu (MCM)](https://www.nexusmods.com/newvegas/mods/42507)
- [MCM Extender](https://www.nexusmods.com/newvegas/mods/93642)

## Installation

Download `Reflectron-<version>.zip` from [Releases](https://github.com/Noklef/FNV-Reflectron-Race-Menu/releases) and install it with Mod Organizer 2. Move Reflectron **below Vanilla UI Plus** in the left pane, then launch the game through xNVSE.

To try it on an existing character, make a separate save first. Open the console and enter `ShowRaceMenu`, `ShowBarberMenu` or `ShowPlasticSurgeonMenu`.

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

Press C to hide the panel and enter camera mode. You can zoom out to see your whole character, left-drag to orbit and right-drag to pan. Press C again to return to your previous view.

On a controller, use the right stick to orbit, the left stick to pan and LT / RT to zoom in camera mode.

### Reset and undo

Press Z to undo the last change, even after switching tabs. You can undo up to 32 steps before you close the menu. Edits less than half a second apart count as one step.

Press R to reset the highlighted slider to the value it had when you opened the menu. Changing sex, race or preset sets a new starting point. For Age and Preset, use Undo.

On the Face tab, **Randomize** changes face shape and skin tone. **Reset all sliders** restores both, along with age and hair colour. Neither changes your hairstyle, facial hair or eyes.

## Settings

Open **Reflectron** in MCM to adjust the menu size or turn off character animation. You can also edit `Data\Config\Reflectron.ini` directly. If the file doesn't exist, create it with these defaults.

```ini
[General]
bAnimate=1
iGuiScale=80
```

Set `bAnimate` to `0` to keep your character still. The menu scale (`iGuiScale`) ranges from 60 to 100 percent. Lower it to fit more rows on screen. Changes take effect the next time you open the menu.

## Compatibility

I tested Reflectron at 2560×1440 (16:9) with Tale of Two Wastelands. My Begin Again - Plus profile also had Character Preset Menu, Real Time Menus and lStewieAl's Tweaks enabled.

I haven't tested other aspect ratios, standalone New Vegas or the controller bindings.

If the old menu appears or clicks land in the wrong place, check MO2's Conflicts tab. Reflectron should win conflicts for `Menus\Chargen\race_sex_menu.xml`, `Shaders\Loose\ISTV.pso` and its meshes in `Meshes\Terminals`.

The dark background at birth in Vault 101 is intentional. If it shows up elsewhere, look for rendering errors in `Data\NVSE\Plugins\Reflectron.log`. MO2 may put the log in Overwrite.

## Building

On Windows, install Node.js, Visual Studio Build Tools with x86 C++ support and a Windows SDK that includes `fxc.exe`.

Run `node build.js` from the repository root to build and test the plugin and package the mod as `dist\Reflectron.zip`.

Game addresses from [momusdigital/fnv_decomp](https://github.com/momusdigital/fnv_decomp).

## AI disclosure

Claude Code and Codex helped write and review Reflectron's code and documentation.
