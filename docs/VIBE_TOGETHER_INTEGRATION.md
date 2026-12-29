# VIbe-Roster × VIbe Together Event-Bus Integration

**VIbe-Roster** (`extra-characters.asi`) communicates with `vibe_together.luau` over the VISE ABI 1.3+ host event bus so custom characters created in VIbe Together populate **Slot 3** or **Slot 4** instead of overwriting the default story protagonists.

## Events

| Event Name | Direction | Payload (JSON) | Purpose |
| --- | --- | --- | --- |
| `xchar:ready` | Plugin -> Script | `{"version":"0.5.0","max_slots":2,"slot3_model":"a_m_x_dodos_rising_00","slot4_model":"a_f_x_dodos_rising_00"}` | Broadcast on plugin init, on `xchar:ping`, and every 4 seconds so late-loaded scripts discover the permanent stand-in models. |
| `xchar:ping` | Script -> Plugin | `{}` | Requests an immediate `xchar:ready` reply. |
| `xchar:set_slot` | Script -> Plugin | `{"slot":3,"name":"...","model":"...","model_hash":"0x...","sex":"male\|female","body":"..."}` | The slot's character: the preset's own model and everything chosen on it. Sent for every slot that has one, on each change and every 5 seconds. A slot in the world is made anew when its model changes. |
| `xchar:editing` | Script -> Plugin | `{"on":1 \| 0}` | The app is open or closed. Said again every 5 seconds while open; meanwhile no slot tiles are shown and no portrait is taken. |
| `xchar:switch` | Script -> Plugin | `{"slot":3 \| 4 \| 0}` | Switches active player to Slot 3, Slot 4, or back to Story (`0`). |
| `xchar:partner` | Script -> Plugin | `{"slot":3 \| 4}` | Summons or dismisses Slot 3 or Slot 4 as an active companion. |
| `xchar:open_presets` | Plugin -> Script | `{"slot":3 \| 4}` | **Load a preset** was picked for an empty slot. The app opens on that slot's Character tab; the plugin switches once the slot gets its first `xchar:set_slot`. |
| `xchar:open_creator` | Plugin -> Script | `{"slot":3 \| 4,"model":"..."}` | Emitted when the user picks **Model a New Character** on first-time slot setup. |
| `vibe_together:body` | Plugin -> Body Editor | `{"model":"0x...","body":"...","player":true\|false}` | Refreshes the 5-second appearance lease for active/partner stand-in slots. |

## Avoiding Story-Character Overwrites
Each slot keeps a character of its own (`oc_slots` in the script's storage). While Slot 3 or Slot 4 is edited, the script sends `vibe_together:story` with `{"on":false,"look":"","body":""}`, so the story character stays as they are. An empty slot gets nothing until something is chosen for it.

Body edits go to every person of the preset's model near the player while the slot's character is in the world (`vibe_together:body` works by model).
