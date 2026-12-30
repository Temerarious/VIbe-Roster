<p align="center">
  <img src="logo.png" alt="VIbe Roster logo" width="320">
</p>

# VIbe-Roster — Extra Character Slots Mod

Adds up to **two playable characters of your own** to a newer title's character selector, next to the story characters. Switch to them, or meet up with one as your partner. No base files are changed.

> **Experimental.** This is an early version. The slots work, but some parts have had little or no testing in the title, and things will change between versions. See [Known limits](#known-limits), and keep a copy of your saves.

You need your own copy of the base title. This repository contains none of its files.

## What it does

- **Two extra slots:** they appear as tiles at the bottom right when you open the character selector, and each one is picked on its own.
- **First-time setup:** an empty slot asks whether to **Load a preset** or **Model a new character**, in a small panel over the game.
- **Your own look per slot:** choose a preset, then change body, face, hair and clothing in the VIbe Together app. The parts it needs are included.
- **Portraits from the game:** once a slot's character stands still, its face becomes the picture on its tile. A changed look gets a new picture.
- **Meet up and split up:** a slot's character can come along as your partner and ride with you.
- **Buttons that match:** the hints show the controller or keyboard you used last.

**Status: v0.5.0, experimental**, for title build 1.0.2.1.

## Installation

You need Windows x64 and the VISE mod loader (1.2.1 or newer) already working.

1. Download this repository: **Code → Download ZIP** at the top of the page, then unpack it.
2. Close the title. Copy `plugins` and `scripts` from the `package` folder into the folder that has your loader's own `plugins` and `scripts`, so you have:

   ```text
   plugins/
     extra-characters.asi
     vibe-together.asi
     modmee.asi
     modmee_core/
     modmee_*.txt
   scripts/
     vibe_together.luau
     vibe_together/
   ```

3. In `vise.ini`, set `enable_overlay = true`, so the app can open beside the phone.
4. Start the title.

**Already using VIbe Together 1.5.0 or Modmee?** Let these files replace yours: 1.5.0 on its own does not know the slots. Your saved looks and `modmee.ini` are kept. Other multiplayer servers need the client from the full [VIbe Together](https://github.com/Temerarious/VIbe-Together) download, which is not included here.

## First character

1. Open the slot tiles, go to an empty slot and choose it.
2. Pick **Load a preset**. The VIbe Together app opens on that slot (`F8` opens it at any time).
3. Choose a preset under **Character**, then change it under **Body** and **Clothing**.

## Controls

| Action | Controller | Keyboard |
| --- | --- | --- |
| Open the slot tiles | `D-Pad Right` | Hold `Alt` |
| Switch to slot 3 / slot 4 | `RB` to the slot, then `A` | `3` / `4` |
| Back to a story character | `RB` to them, then `A` | `1` / `2` |
| Meet up | `D-Pad Right`, then `Y` | `Alt` + `Y` |
| Split up | `X` while the car is stopped | — |
| Speed up / slow down | `X` while your partner drives | — |
| Hold hands (partner near, on foot) | Hold `RT` | — |

## Settings

`extra-characters/extra_characters.ini` holds the name and model of each slot. The mod writes it itself; [an example](https://github.com/Temerarious/VIbe-Roster/blob/main/config/extra_characters.ini.example) is in `config`. To empty a slot, close the title and set `initialized=0` for it.

Characters saved with Modmee (`.mmchar` or `.txt`) can be put in `extra-characters/slots` as `slot3.mmchar` and `slot4.mmchar`.

## Known limits

- `RB` also moves the title's own selection between the story characters while the tiles are open.
- Passers-by who use the same preset as a slot wear that slot's body edits while its character is in the world.
- Jaw, chin, cheek, nose and lip changes may not show on every preset.
- Only title build 1.0.2.1 is supported.

## If something is wrong

- **No tiles:** check that the `.asi` is in the right folder and that your loader reports it as loaded. The tiles stay away while the phone is open.
- **Load a preset does nothing:** check that `vibe-together.asi` and `scripts/vibe_together.luau` are the ones from this download.
- **Changes do not show on the character:** check that `modmee.asi` and `modmee_core` are the ones from this download.
- `plugins/extra-characters/extra_characters.log` records what the mod did.

To uninstall, switch back to a story character and save, then delete `extra-characters.asi` and the `extra-characters` folder. If you do not use VIbe Together otherwise, also delete `vibe-together.asi`, everything named `modmee`, and `vibe_together` in `scripts`.

## Building from source

You need Visual Studio 2022 or newer with the C++ desktop workload, and CMake 3.20 or newer.

```powershell
cmake -S . -B build
cmake --build build --config Release
.\build\Release\extra_characters_test.exe
```

The plugin is written to `build\out\Release\extra-characters.asi`. How the bundled parts are built is in [vibe-together](https://github.com/Temerarious/VIbe-Roster/blob/main/vibe-together/README.md), and how the plugin talks to VIbe Together in [docs](https://github.com/Temerarious/VIbe-Roster/blob/main/docs/VIBE_TOGETHER_INTEGRATION.md).

## Credits

- **Body editor:** [Modmee Character Editor](https://github.com/Modmee/modmee-character-editor) (GPL-3.0-or-later), changed for the slots. It builds on work by KLVS and Z-ROX and others; their notices are in [licenses](https://github.com/Temerarious/VIbe-Roster/tree/main/package/licenses/body-editor).
- **App:** [VIbe Together](https://github.com/Temerarious/VIbe-Together) (GPL-3.0). Its own [notices](https://github.com/Temerarious/VIbe-Together/blob/v1.5.0/NOTICE.md) name the work it builds on, including ReVIvedMP (GPL-3.0-or-later) and the Rust libraries ab_glyph, sha2, serde and serde_json.
- **Inter font:** The Inter Project Authors, SIL Open Font License 1.1 ([license](https://github.com/Temerarious/VIbe-Roster/blob/main/package/licenses/Inter-OFL.txt)).
- **[MinHook](https://github.com/TsudaKageyu/minhook):** Tsuda Kageyu ([license](https://github.com/Temerarious/VIbe-Roster/blob/main/third_party/minhook/LICENSE.txt)).
- **VISE SDK headers:** letilav0, MIT ([license](https://github.com/Temerarious/VIbe-Roster/blob/main/third_party/vise/LICENSE)). Only the headers used here are included.

The mod's code is licensed under the [GNU General Public License v3.0](https://github.com/Temerarious/VIbe-Roster/blob/main/LICENSE). This is a fan project, not affiliated with or endorsed by the makers of the base title.
