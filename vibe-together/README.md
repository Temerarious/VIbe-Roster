# The VIbe Together parts

The slots get their presets, bodies, faces and clothes from [VIbe Together](https://github.com/Temerarious/VIbe-Together)
(GPL-3.0). `package` holds the parts of it that are needed, so nothing else has to be downloaded.

| In `package` | What it is | Source |
| --- | --- | --- |
| `plugins/vibe-together.asi` | The app's plugin, version 1.5.0, unchanged | The [`v1.5.0`](https://github.com/Temerarious/VIbe-Together/tree/v1.5.0) tag |
| `scripts/vibe_together.luau` | The app, changed for the slots after 1.5.0 | The file itself |
| `plugins/modmee.asi`, `plugins/modmee_core` | The body editor, changed for the slots | Below |

## The body editor

It is the [Modmee Character Editor](https://github.com/Modmee/modmee-character-editor) (GPL-3.0-or-later) at commit
`adf2ce2b02f45a3603e844e7bc25e98005114464`, changed on 13 and 29 December 2026 by the files in `body`. To build it:

1. Get a copy of VIbe Together's `v1.5.0` tag and replace its `body/modmee.patch` and `body/vibe_ext.inc` with the ones here.
2. Run `tools/build-parts.ps1` in a folder without spaces in its path. It needs git, Node, CMake and Visual Studio 2022
   or newer, and fetches the editor's source and the SDK it is built on.
3. The editor is then in `work/out/editor`.

`tests` holds the script's offline tests for the slots; they belong in VIbe Together's own `tests` folder.
