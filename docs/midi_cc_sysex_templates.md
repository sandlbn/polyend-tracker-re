# MIDI CC / SysEx Templates (`feat/midi-cc-sysex-templates`)

All figures below were taken from the working tree on top of squashed branch commit `3a4df2d`, which sits on upstream `v2` `7b81c62`; the edits since that commit (the cold `-Os` split, protocol trims, Program Change and preset-slot rework) are uncommitted. Measurements: `tests/midi_cc_test` built and run on the host, and a clean `build/opentracker.elf` built with **Arm GNU 14.2.Rel1** (the toolchain CI uses, selected with `make CROSS=…`; the Makefile otherwise prefers a newer `/Applications/ArmGNUToolchain`) via `arm-none-eabi-size` / `nm` / `objdump -h` and `tools/telemetry_check.py size`. Sizes from GCC 16 are not comparable.

## 1. Overview & File Inventory

The branch lets a MIDI instrument (`mode == 3`, instruments 48..63 = MIDI channels 1..16) be driven by a **template** read from the SD card. A template (`.ccmap`) names up to 64 parameters ("slots"). Each slot transmits as a native CC or raw SysEx. The six CC A..F fields of the MIDI Instrument screen and the pattern CC FX then address template slots instead of raw CC numbers. **Presets** (`.ccpre`) store the slot values for one template. Program Change is a live per-channel counter stepped with `F5` / `F6` on Page 2 (bare 2-byte `0xCn pp`, §4.7); there are no Bank Select messages.

Unchanged: `MidiInstrument` stays **16 bytes** (`channel`, `velocity`, `cc[6]`, `extra[8]`, measured), sample instrument screens (`mode == 0..2`) and built-in synth screens are not touched. With no template (`Default`) the stock CC A..F behaviour is identical.

| File | Status | Responsibility |
|---|---|---|
| `src/core/app/midi_cc_template.h` | new | `CcSlot`, `CcTemplate`, `CcPreset`, enums (`CcSlotMode` cc/sysex, `CcChecksum` none/roland, `CcControlType`), caps, bounded string builder (`appendStr`, `appendUInt`), `emitCcSlot()`, `ccFieldSlot()`, `gCcTemplate` |
| `src/core/app/midi_cc_template.cpp` | new | INI parser (`parseCcTemplate`, `parseCcPreset`), `formatCcPreset`, `buildCcMessage`, `emitCcSlotPackets`, `resetCcTemplate`, `gCcTemplateStorage` in `OT_SDRAM_BSS`. Built `-Os` by the Makefile (`src/core/app/%`) |
| `src/core/app/app.h` | modified | Declarations of the template/preset API (`loadCcTemplateForInstrument`, `clearCcTemplate`, `syncCcTemplateForCurrentInstrument`, `sendCcSlot`, `stepProgram`, `saveCcPreset`, `ccPresetExists`, `loadCcPreset`, `startCcRecall`, `tickCcRecall`, `midiChProgram`) and state (`midiChTemplate_`, `midiChProgram_`, `loadedTemplateCh_`, `recall_`) |
| `src/core/app/midi_cc_app.cpp` | new | The cold, non-audio `App` side, split out of `app.cpp`: `loadTemplateFile`, `loadCcTemplateForInstrument`, `clearCcTemplate`, `syncCcTemplateForCurrentInstrument`, `sendCcSlot`, `stepProgram`, `saveCcPreset` (`.tmp` + rename), `ccPresetExists`, `loadCcPreset`, paced recall (`startCcRecall` / `tickCcRecall`). A separate file so it builds `-Os` with the rest of `src/core/app` (the Makefile lists `app.cpp` under `O2_KEEP`, i.e. `-O2`, so code left in `app.cpp` would have been `-O2`) |
| `src/core/app/app.cpp` | modified | Only the hooks: `#include "app/midi_cc_template.h"`, `resetCcTemplate(gCcTemplate)` + `loadedTemplateCh_ = 0xFF` in `App::init()`, `tickCcRecall()` once per `App::loop()` pass, `syncCcTemplateForCurrentInstrument()` at the end of `setCurrentInstrument()`; plus the file-wide `#pragma GCC optimize("Os")` (§4.8) |
| `src/core/sequencer/sequencer.cpp` | modified | `Sequencer::sendCcFx()` resolves CC A..F via `ccFieldSlot` and `emitCcSlot`; plus the file-wide `#pragma GCC optimize("Os")` (§4.8) |
| `src/core/ui/screens.h` / `screen_instrument.cpp` | modified | Page 1 template-aware CC columns; Page 2 (templates / 16 preset slots, group tiles, parameter list, F1..F8). No pragma: the Makefile already builds `src/core/ui` `-Os` |
| `sim/src/host_midi.cpp` | modified | `OT_SIM_MIDI_LOG` stderr trace of every MIDI send |
| `tests/midi_cc_test.cpp` | modified | 18 → 69 tests (see §4.5) |
| `Patches/MIDI/*.ccmap` (24 files) | new | Shipped templates (§2.4) |
| `docs/midi_cc_sysex_templates.md` | new | This document |

## 2. End-User Guide

### 2.1 SD card layout and limits

```
Patches/MIDI/<stem>.ccmap            template (read-only for the tracker)
Patches/MIDI/<stem>/preset_NN.ccpre  presets saved for that template (NN = 01..16)
```

`Patches`, `Patches/MIDI` and `Patches/MIDI/<stem>` are created on the first preset save.

| Item | Limit |
|---|---|
| Template stem | ≤ 17 characters (`kCcStemCap = 18` incl. NUL); longer files are skipped in the list and refused on load |
| Template file size | < 16384 bytes (`kCcFileMax`); a file that fills the buffer is rejected, never truncated |
| Slots | 64 (`kCcTemplateMaxSlots`), `[slot.0]`..`[slot.63]`; higher numbers are ignored |
| Groups | 15 (`kCcTemplateMaxGroups`); a 16th unique tag folds into the last tile |
| Group name | 7 visible characters (`kCcGroupNameCap = 8`), compared case-insensitively after truncation |
| Slot label | stored in `char label[12]` → 11 characters accepted; Page 1 lists show 7; shipped labels are ≤ 10 |
| Enum options | `options` string ≤ 1536 characters total across all slots in the shared `optionPool` (external SDRAM), `\|`-separated; up to 48 options per slot (`kCcSlotMaxOptions`). Use `options_more=` to append more labels on continuation lines. |
| Preset slots | 16 fixed names per template: `preset_01`..`preset_16`, zero-padded (`Patches/MIDI/<stem>/preset_NN.ccpre`), tracked by the 16-bit `presetMask_` (bit n = `preset_(n+1)` exists on the card). Files with other names are neither listed nor reachable from Page 2 |
| Column 0 list | Templates: `Default` + up to 15 `.ccmap` stems (names starting with `.`, macOS `._x`, are skipped). Presets: always the 16 slots, saved or not (14 rows are visible at once, the list scrolls) |
| One INI line | 127 characters (`kMaxLine = 128`); `;` starts a comment anywhere on a line |

### 2.2 Controls

Open a MIDI instrument (the **Instr** key picks it), then use the **I.Param** key (`btn::InstrParams`) to flip between Page 1 and Page 2. The Instr picker works on both pages.

**Page 1** (title `MIDI Instrument Parameters`; with a template loaded the sub-title of **both** pages is `N. ChX [name] P:n`, `P:--` when the channel's Program Change counter is Off, §4.7; without a template it is `N. MIDI Channel X`). Columns: `Velocity`, `Offset`, `CC A`..`CC F`.

| Control | Velocity / Offset (col 0, 1) | CC A..F (col 2..7), template loaded | CC A..F, no template |
|---|---|---|---|
| `F1`..`F8` | select column 0..7 | same | same |
| Left / Right | previous / next column | same | same |
| Up / Down | Velocity 0..127 / Offset 0..100, ±1 | step the field's slot back / forward through *labelled* slots (wraps) | step the stock CC list |
| Jog wheel | ±detents | steps the slot (wraps); does **not** change the value | CC number ±(max 10), 0..130 |
| Delete | Velocity → 127, Offset → 0 | live value → slot `default`, sent to the synth | field → stock CC number |
| Jog push | audition note (released = off) | same | same |
| Play / Shift+Play | transport | same | same |

Column text shows the addressed slot's label (`---` when the field resolves to no slot) and a bar of its live value (0..127). The list under each CC column shows a window of up to 12 labelled slots (`kRows = 12`, 7 chars each) around the addressed slot. Slot values are edited on Page 2. (Side path: with column 0/1 selected, a still-held `F3`..`F8` plus the jog sweeps that column's live slot value by ±10 and sends it.)

**Page 2** (title `MIDI: <template name>`, or `MIDI Template 2/2` with no template). Column 0 lists templates or presets; columns 1–3 form a 3 × 5 grid of group tiles (up to 15); columns 4–7 list the selected group's parameters (14 visible rows) with a vertical meter on the right edge for the highlighted row. Every row is a template slot (there are no Program / Bank rows).

| Control | Action |
|---|---|
| `F1` | Label `Presets` (when column 0 lists templates) or `Templates`; toggles the column 0 list between the template list and the 16 preset slots. Enabled with a template loaded |
| `F2` **Load** | Templates view: load the highlighted template (`Default` clears it); jumps into the group tiles. Presets view: recall the highlighted slot (paced slot values; no Program Change). In the presets view the key is dimmed and inert (as is the jog push) while the highlighted slot is empty (`presetMask_` bit clear); in the templates view it is always enabled. A preset whose `template=` stem differs from the active template is refused |
| `F3` **Save** | Writes the current slot values into the highlighted preset slot, empty or saved (no prompt), through the `.tmp` + `rename` flow (an existing file is replaced, §3.6), refreshes `presetMask_` and shows the presets view on that slot. In the templates view it writes the slot last highlighted in the presets view (`preset_01` at first; the highlight is kept across template and channel changes) and then switches to the presets view. Needs a template |
| `F4`, `F7` | Blank (no label), inert |
| `F5` **Prog -**, `F6` **Prog +** | Program −1 / +1, wraps 0..127 (from Off: `-` → 127, `+` → 0); sends the bare 2-byte Program Change `0xCn pp` at once (§4.7); the number is the per-channel counter shown in the sub-title. Needs a template owned by the active channel |
| `F8` **Back**, `Delete`, `I.Param` | Return to Page 1 |
| Up / Down | Column 0: move the list (templates wrap, presets clamp; **never** sends MIDI). Tiles: highlighted parameter row ±1 (clamped) |
| Right | From column 0 into the tiles (needs a template with groups). In the tiles: next tile (row-major, no wrap), parameter row reset to 0 |
| Left | Previous tile; from the first tile back to column 0 |
| Jog wheel | Column 0: move the list. Tiles: Range ±(max 10) per event, Enum ±1 option, Toggle → On (turn up) / Off (turn down). Each change is sent at once. |
| Jog push (`EncPush`) | Column 0: same as `F2`. Tiles: flip a Toggle (no effect on Range/Enum) |
| Play / Shift+Play | Pass through to the global transport: Play toggles play/stop, Shift+Play starts song mode from the playlist position (`App::togglePlay`) |

Both edges of `F1`..`F8` belong to Page 2. **Removed:** the `Init` key (reset all slots to `default` and recall), the separate `Overwrite` key, the "Save Preset" keyboard prompt (free naming), `App::nextPresetName()` (first unused `preset_NN`, 01..99) and the directory-scanned list of arbitrarily named `.ccpre` files. Presets are the 16 fixed slots; to save into one, press `F1` for the presets view, move to the slot and press `F3`. Delete on Page 1 still resets a field's live value to its slot `default`.

### 2.3 How CC A..F reach pattern FX

Each field stores a byte (`MidiInstrument::cc[]`, defaults `{1, 5, 7, 11, 64, 128}`). With a template owned by the step's channel, `ccFieldSlot(tmpl, stored, letter)` returns the slot as follows:

1. `stored` itself, if that slot index is labelled; else
2. the field's own slot (`letter` 0..5), if labelled; else
3. `-1`: fall back to the stock behaviour: `stored ≤ 127` raw CC, `0x80` Program Change, `0x81` Channel Pressure, `0x82` Poly Pressure (with a note).

Example from `cc_field_slot_sparse_template_with_stock_defaults` (slots 0, 1, 4, 7 labelled; 2, 3, 5, 6 not):

| Field | Stored | Result |
|---|---|---|
| A | 1 | slot 1 |
| B | 5 | hole → own slot 1 |
| C | 7 | slot 7 |
| D | 11 | `-1` → raw CC 11 |
| E | 64 | out of range → own slot 4 |
| F | 128 | `-1` → Program Change |

The page-1 column and the FX use the same function, so a column showing `---` is the case that falls back to a raw message. The slot selection (`cc[]`) is saved in the project; the template itself is not (§5).

### 2.4 Shipped templates

Counts verified by running each file through `parseCcTemplate`. "Slots" = defined slots; all use `channel_base=0` and `device_id=0`.

| File | `[synth] name` | Slots | Groups (slots) | Modes | Notes |
|---|---|---|---|---|---|
| `akai_s3200xl.ccmap` | `AkaiS3200XL` | 36 | 5: Perf 9, Pedals 6, Ctrl 6, Sound 10, FX 5 | cc 36 | Fixed CCs 1, 2, 4, 7, 64, 67; assign the rest in each program's APM modulation inputs and select External Ctrl in GLOBAL |
| `alpha_juno.ccmap` | `AlphaJuno` | 41 | 8: LFO 2, DCO1 5, DCO2 7, VCF 8, VCA 3, ENV 8, FX 2, Master 6 | sysex 36, cc 5 | Roland Alpha Juno-1 / JU-2 (MKS-50) IPR SysEx `F0 41 36 ch 23 20 01 xx vv F7`; **requires `EXCL = ON`** on the synth |
| `drumstat_808.ccmap` | `DrumStat808` | 56 | 15: BD 6, SD 6, LT 5, MT 5, HT 5, RS 2, HC 2, CB 3, CH 3, OH 3, CC 3, LC 3, MC 3, HiC 3, Misc 4 | cc 56 | Novation DrumStation TR808 kit |
| `drumstat_909.ccmap` | `DrumStat909` | 44 | 11: BD 6, SD 6, LT 5, MT 5, HT 5, RS 2, HC 2, CH 4, OH 3, CC 3, RC 3 | cc 44 | Novation DrumStation TR909 kit |
| `modal_argon8.ccmap` | `Argon8` | 64 | 12: Osc1 5, Osc2 5, Mix 4, Filter 4, FEG 6, AEG 6, MEG 6, LFO1 5, LFO2 5, FX 4, Voice 7, Play 7 | cc 64 | 1 slot `skip_recall=1` (PatchGain) |
| `modal_carbon8.ccmap` | `Carbon8` | 64 | 13: Osc1 5, Osc2 5, Mix 3, Filter 4, FEG 5, AEG 6, MEG 6, LFO1 5, LFO2 5, LFO3 4, FX 3, Voice 6, Play 7 | cc 64 | 1 slot `skip_recall=1` |
| `modal_cobalt8.ccmap` | `Cobalt8` | 64 | 13: Osc1 5, Osc2 5, Mix 2, Filter 4, FEG 6, AEG 6, MEG 6, LFO1 5, LFO2 5, LFO3 3, FX 3, Voice 6, Play 8 | cc 64 | 1 slot `skip_recall=1` |
| `mutable_ambika.ccmap` | `Ambika` | 61 | 7: MOD 17, VCA 2, VOICE 9, VCO 12, VCF 7, ENV 12, FX 2 | cc 61 | all native CC |
| `novation_nova.ccmap` | `Nova` | 64 | 12: Perf 6, Osc1 4, Osc2 4, Osc3 4, Mix 7, VCF 5, Env1 5, Env2 6, Env3 6, LFO1 3, LFO2 3, FX 11 | cc 64 | core synthesis and FX parameters |
| `roland_ju06.ccmap` | `RolandJU06` | 34 | 7: MOD 6, VOICE 3, FX 4, VCO 8, ENV 4, VCF 7, VCA 2 | cc 34 | Roland Boutique JU-06 |
| `roland_tr09.ccmap` | `RolandTR09` | 39 | 12: Global 2, BD 5, SD 5, LT/MT/HT/RS/HC/CH/OH/CC/RC 3 each | cc 39 | Roland Boutique TR-09 |
| `roland_tr8.ccmap` | `RolandTR8` | 50 | 15: Global 4, Delay 3, BD 5, SD 5, LT/MT/HT/RS/HC/CH 3 each, Scat 3, OH/CC/RC/Rev 3 each | cc 50 | AIRA TR-8 |
| `yamaha_dx7.ccmap` | `YamahaDX7` | 64 | 8: Voice 9, LFO 7, Op1..Op6 8 each | sysex 64 | Parameter Change `F0 43 10 .. vv F7`. Byte 2 is literal `10` = sub-status 1 + **MIDI channel 1**; for channel 2..16 edit it to `11`..`1F`. 3 slots `skip_recall=1` (PolyUnison, BendRange, PortaTime) |

No shipped template uses `checksum=roland`, the `id` token or a non-zero `device_id`/`channel_base` (all 13 set `channel_base=0`, `device_id=0`; the checksum and `id` paths are covered by tests). The shipped files still contain lines for removed options, which are now ignored like any unknown key (§3.7): `encoding=7bit` in all 13, `program_base=` in 12 (`0` in nine, `1` in three) and `bank_msb=0` in `modal_carbon8`; `checksum=none` is still valid. No shipped file has `program=` or `bank_lsb=`. The files were deliberately not rewritten.

## 3. Template (`.ccmap`) and Preset (`.ccpre`) Format Reference

INI: `key=value`, `[section]`, `;` comments, keys case-sensitive, values for `mode`/`checksum` case-sensitive (`type` is case-insensitive). **Kept:** modes `cc` and `sysex`; the single 7-bit value byte `vv`; the `roland` checksum with the `cs` token; the `ch`, `id` and literal-hex (`F0`, `F7`, `nn`) tokens. **Unknown keys, sections and values are ignored or degrade** (unknown key → ignored; unknown `mode` → `cc`; unknown `checksum` → `none`; unknown `msg` token → dropped), which is how the legacy lines in older and shipped files are tolerated; §3.7 lists what was removed. Keys of an unusable `[slot.x]` header do not leak into the previous slot; a file with no usable `[slot.N]` is rejected.

### 3.1 `[synth]`

| Key | Values | Default | Meaning |
|---|---|---|---|
| `name` | text ≤ 31 chars | empty | Shown in the Page 2 title / Page 1 sub-title |
| `channel_base` | `0` / `1` (odd values → 1) | 0 | `ch` token byte = `(channel + base) & 0x7F` |
| `device_id` | `-1`..`127` | -1 (absent) | Byte for the `id` token (0 when -1) |

### 3.2 `[slot.N]` (N = 0..191)

| Key | Values | Default | Meaning |
|---|---|---|---|
| `label` | text | empty | A slot without a label is skipped by Page 1 and `ccFieldSlot`; Page 2 still lists it as `?` |
| `group` | text | `CC` (mode cc) / `Voice` (other modes) | Tile name, interned in **file order** (not slot order) |
| `type` | `range`, `toggle`, `enum` | inferred | Inference: `options` present → enum; `min==0 && max==1` → toggle; else range |
| `options` | `A\|B\|C` | none | Enum labels; enum index ↔ value uses rounded 0..127 mapping. Toggle shows `On` when value ≥ 64 |
| `mode` | `cc`, `sysex` | `cc` (unknown text, including the removed `nrpn` / `rpn`, → cc) | Transmit form |
| `cc` | `0`..`127` | 0 | CC number (`cc` mode) |
| `min`, `max` | `0`..`255` (`uint8_t`, unsigned) | 0 / 127 | Wire range the 0..127 UI value is scaled onto: `min + (v·(max−min) ± 63) / 127`. When `0 < max − min < 127`, the jog wheel steps 1:1 in displayed integer units (one click = one `min..max` step) via `stepCcRange()`; `span == 127` (`min=0, max=127`) keeps ±1 per click across 0..127. |
| `default` | `0`..`127` | 0 | **UI value** loaded on template load (not a `min..max` value) |
| `skip_recall` | `0` / `1` | 0 | Excluded from paced preset recall |
| `msg` | token list, ≤ 32 bytes | none | SysEx frame (`sysex` mode) |
| `checksum` | `none`, `roland` | `none` (unknown text → none) | Checksum byte written at `cs` |
| `cs_start`, `cs_end` | int8 | 1, -1 | Checksum range (byte indices). `cs_start ≤ 0` and `cs_end < 0` select the defaults: first byte after `F0` .. last byte before `F7` |


### 3.3 `msg` tokens

Every token is exactly one transmitted byte, so recorded positions equal wire positions.

| Token | Byte |
|---|---|
| `F0`, `F7`, `nn` | literal hex byte (exactly two hex digits; case-insensitive) |
| `ch` | `(channel + channel_base) & 0x7F` — whole byte (no nibble packing) |
| `id` | `device_id & 0x7F` (0 if absent) |
| `vv` | the value byte, `scaled & 0x7F` (7-bit); a second `vv` is dropped |
| `cs` | checksum placeholder (computed, zero while summing) |

Unknown tokens are dropped (which shifts later positions). A message longer than 32 bytes is dropped entirely (`msgLen = 0`) so no frame loses its `F7`. Tokens ≥ 8 characters are cut to 7.

### 3.4 Value byte and checksum

The value is always one 7-bit byte: `v & 0x7F`, with `v` the UI value scaled onto `min..max`. There is no `encoding` key any more (a leftover `encoding=` line in an older or shipped file is ignored, as is any unknown key), and the `vh` / `vl` tokens are dropped like any unknown token. Wire bytes are unchanged for every template that used `encoding=7bit` (the only value the shipped files use).

| `checksum` | Algorithm over the range, `cs` byte excluded |
|---|---|
| `roland` | `(128 − (sum & 0x7F)) & 0x7F` |

### 3.5 Examples

(The shipped files still carry an `encoding=7bit` line, shown in the examples below as it appears in the files; it is ignored.)

From `Patches/MIDI/alpha_juno.ccmap` (SysEx + enum; `ch` is the whole channel byte):

```ini
[synth]
name=AlphaJuno
channel_base=0
device_id=0

[slot.11]
label=DCORange
mode=sysex
msg=F0 41 36 ch 23 20 01 06 vv F7
min=0
max=3
encoding=7bit
checksum=none
group=DCO1
type=enum
options=4|8|16|32
```

From `Patches/MIDI/akai_s3200xl.ccmap` (native CC):

```ini
[slot.0]
group=Perf
label=ModWheel
type=range
mode=cc
cc=1
min=0
max=127
default=0
encoding=7bit
checksum=none
```

From `Patches/MIDI/yamaha_dx7.ccmap` (toggle, `skip_recall`):

```ini
[slot.2]
group=Voice
label=OscSync
type=toggle
options=Off|On
mode=sysex
msg=F0 43 10 01 08 vv F7
min=0
max=1
default=127
encoding=7bit
checksum=none

[slot.6]
group=Voice
label=PolyUnison
type=range
mode=sysex
msg=F0 43 10 18 0F vv F7
min=0
max=3
default=0
skip_recall=1
encoding=7bit
checksum=none
```

Checksum frame (from `cc_template_parse_roland_checksum`; no shipped file uses a checksum):

```ini
[slot.0]
label=Param1
mode=sysex
msg=F0 42 36 ch vv cs F7
checksum=roland
cs_start=1
cs_end=-1
```

### 3.6 `.ccpre`

```
[preset]
template=<stem>      ; must equal the active template's stem (case-insensitive) or the load fails
vN=<0..127>          ; one per defined slot N (N < 64)
```

Real output of `formatCcPreset` for `yamaha_dx7` (`v0` = 64; 458 bytes in total):

```ini
[preset]
template=yamaha_dx7
v0=64
v1=0
v2=127
```

Loading (`App::loadCcPreset`) requires the file to hold a `[preset]` section whose `template=` equals the active channel's stem, then applies `vN` only for slots present in the file *and* valid in the template, marks the project dirty and starts the paced recall (§4.3). `program` / `bank_msb` / `bank_lsb` lines of older presets and any other foreign key are ignored; a recall sends **no** Program Change. Page 2 uses the 16 names `preset_01`..`preset_16`; `formatCcPreset` writes `[preset]`, `template=` and one `vN=` line per defined slot (no program, no bank).

**Save flow** (`App::saveCcPreset`): format into `mem_.scratch` → `mkdir` `Patches`, `Patches/MIDI`, `Patches/MIDI/<stem>` (single-level `mkdir`) → write `<name>.ccpre.tmp` → `rename` onto `<name>.ccpre`. FatFs `f_rename()` refuses an existing target, so on failure the code removes the old file (only if it exists) and renames again; any failure removes the `.tmp`. An overwrite therefore never leaves a `.tmp` behind (`cc_preset_overwrite_survives_strict_rename_and_leaves_no_tmp`).

### 3.7 Removed options

Removed to recover flash (the CI size check was failing); none was used by a shipped template except the legacy lines named in §2.4. Each is now ignored or degrades as shown:

| Removed | Now |
|---|---|
| `mode=nrpn`, `mode=rpn`, and the keys `nrpn`, `nrpn_msb`, `nrpn_lsb`, `nrpn_14bit`, `nrpn_null` (and `buildNrpnMessages`, `CcSlotMode::Nrpn`/`Rpn`) | `mode` falls back to `cc`; the `nrpn*` keys are ignored |
| `encoding` key and its values `7bit`, `nibble_hi_lo`, `nibble_lo_hi`, `split7_msb_lsb`, `split7_lsb_msb`, `twos_comp` (and `CcEncoding`, `CcSlot::encoding`) | key ignored; the value is always `v & 0x7F` |
| Tokens `vh` and `vl` (two-byte value field; `CcSlot::vvCount`) | dropped as unknown tokens; a second `vv` is dropped too |
| Checksums `twos_comp_7`, `xor_7`, `sum_7` | `checksum` falls back to `none` |
| `[synth]` keys `program`, `program_base`, `bank_msb`, `bank_lsb`; the same keys in `.ccpre`; `CcTemplate`/`CcPreset` program and bank fields | ignored (§4.7) |
| Page 2 rows `Program: n`, `Bank MSB: n`, `Bank LSB: n` | gone |
| Page 2 `Init`, `Overwrite`, keyboard-named Save, `App::initCcTemplatePreset()`, `App::nextPresetName()`, arbitrary-name preset list | replaced by the 16 fixed slots (§2.2) |

## 4. Architecture & Implementation Details

### 4.1 Memory

| Object | Size / placement |
|---|---|
| `CcSlot` | 93 bytes |
| `CcTemplate` | **6174 bytes** (`64 × CcSlot` + `values[64]` + `groupNames[15][8]` + header fields) |
| `gCcTemplate` | `gCcTemplateStorage[sizeof(CcTemplate)]` tagged `OT_SDRAM_BSS` (zero-initialised POD, `.sdram_bss` on the device); `CcTemplate& gCcTemplate` references it. `nm` shows `gCcTemplateStorage` = `0x181e` bytes |
| `CcPreset` | 104 bytes, lives on the stack (`loadCcPreset`); the slot table stays in the template |
| App state | `midiChTemplate_[16][18]` (288 B), `midiChProgram_[16]` (per-channel Program Change counter, `0xFF` = Off), `loadedTemplateCh_`, `CcRecallState recall_` (no `sentProgram` any more) |
| UI state | `templateNames_[16][18]` (the old `presetNames_[16][24]` list is gone), `presetMask_` (`uint16_t`, bits 0..15, bit n = `preset_(n+1)` exists), `presetSel_` |
| File reads | `mem_.scratch`: `kCcFileMax = 16384` bytes is the read window; load/save require `scratchBytes > 16384`. Device `kScratch = 0x10000` (65536 B, `src/app_main.cpp`); sim and test harness also give 64 KiB |
| Allocation | none: parser works on the caller's buffer, no `sscanf`, no `new`/`malloc` |

Linker figures (Arm GNU 14.2.Rel1, the CI toolchain, clean build, latest verified run): `.sdram_bss` 142,896 B in total; `_estack − _ebss` = **94,176 B (92.0 KiB)** against the 75 KiB (76,800 B) floor enforced by `telemetry_check.py size`; `.text + .data` unpadded (real image end, `LOADADDR(.data) + SIZEOF(.data)`) **712,468 B**, **716,800 B** with `.flashpad` (status `WARN`, > 600,000 B; fail > 720,000 B); `telemetry_check.py size` exits 0. The flash check is quantised: `.flashpad` rounds the image up to a 4 KiB boundary plus one sector, so it passes only while the unpadded end is ≤ 712,703 B (**235 B of margin** now). `check_ctors.py` and `check_image.py` pass.

### 4.2 Audio-thread / main-loop coordination

`Sequencer::sendCcFx()` runs in the audio context and reads `gCcTemplate` directly, so the main loop must never expose a half-written template:

- `resetCcTemplate()` first sets `ownerChannel = 0xFF` and `valid = false`, then `fence()` (`std::atomic_signal_fence`), then clears fields, then fences again.
- `std::atomic_signal_fence` prevents compiler reordering only; that suffices because the audio interrupt preempts the main loop on a single core (the MK66FX1M0 Cortex-M4) rather than running in parallel with it.
- `parseCcTemplate()` calls `resetCcTemplate()` first, so a template being re-parsed is hidden for the whole parse; it sets `valid = true` only after a fence at the end and leaves `ownerChannel` unassigned.
- `App` assigns `gCcTemplate.ownerChannel = ch` **last** (after the parse) in `loadCcTemplateForInstrument()` and `syncCcTemplateForCurrentInstrument()` (both in `midi_cc_app.cpp`).
- `sendCcFx()` uses the template only when `valid && ownerChannel == ch`; otherwise it sends the stock raw CC / PC / pressure. Offline render (`rendering_`) and a missing sink / `midiOut & 3 == 0` produce no template output.
- Transmission is shared: `emitCcSlot(t, slot, ch, value, send)` handles CC (`0xB0|ch`) and SysEx (`buildCcMessage`, ≤ 32 bytes). `emitCcSlot` is a thin template over the out-of-line `emitCcSlotPackets` (one copy of the logic for App and Sequencer). `App::sendCcSlot()` routes it through `routeMidi()` (mask `cfg.midiOut & 3`) and requires `ownerChannel == active channel`; the sequencer passes it to `sink_->midiSend(mask, …)`. `scaleCcSlotValue()` is used by the wire builders and by the Page 2 readout, so display and wire cannot diverge.
- `setCurrentInstrument()` ends with `syncCcTemplateForCurrentInstrument()`; if the new channel differs from `loadedTemplateCh_` the stem is reloaded from SD (synchronous, ≤ 16 KiB read) and live values reset to `default`.
- Design note: `src/core/sdram_bss.h` says tagged objects are "main-loop data only, never the audio block"; `gCcTemplate` is an intentional exception, read one slot per CC FX (comment above `gCcTemplateStorage`).

### 4.3 Paced recall

`loadCcPreset()` updates `gCcTemplate.values`, then calls `startCcRecall(ch)`; `App::loop()` (in `app.cpp`) calls `tickCcRecall()` once per pass (no work when idle). There is no Program Change step and no settle delay: a recall sends slot values only.

| Step | Behaviour |
|---|---|
| Start | `recall_` reset; `nextSlot = 0`; a restart cancels the previous recall. `initialDelay` (debounce) exists but no caller passes it (default 0) |
| Sweep | Slot order 0..191; skip invalid slots and `skip_recall` slots. A budget of 2 per tick: native CC costs 1, SysEx costs 2 — so two CCs per tick, or one non-CC slot (a non-CC slot may follow one CC). `waitTicks = 1` between bursts |
| Abort | Active MIDI channel changed or no template → recall stops |

`Init` no longer exists, so a recall always comes from `loadCcPreset()`.

### 4.4 FT81x display-list budget

`Ft81xDisplay` has 2048 DL words, 36 taken by the driver (`kDriverDlWords`), so a frame has 2012 (`kDlFrameWords`); the global design target is 1900 (`kDlTargetWords`). `cc_template_pages_fit_the_display_list` loads a worst-case template (15 groups, 64 labelled slots with 10-char labels) and asserts `< 1999` words on Page 1 and, with the cursor in the group tiles, on Page 2.

- **Page 1**: CC columns draw a window of at most **12 rows × 7-character** cells (`kRows = 12`, 7 visible chars) centred on the addressed slot instead of the full list.
- **Page 2**: rows are compact `Label: value` text lines in one `ListView`; unselected tiles are plain centred text (one text command each) and only the selected tile gets a focus frame.

| Screen (worst-case template) | ROM fonts | Custom fonts |
|---|---|---|
| Stock MIDI instrument page (reference) | 1919 | 1616 |
| Template Page 1 | 1944 | 1659 |
| Template Page 2 (templates list, cursor in the tiles) | 1017 | 831 |

Latest `midi_cc_test` run. Page 1 and the stock page are under the 1999 test bound and the 2012 frame limit but above the 1900 design target with ROM fonts. The Page 2 figure does not include the presets view (16 rows in column 0, 14 visible); its text is the same kind of list as the templates view.

### 4.5 Tests (`tests/midi_cc_test.cpp`)

Run result: `69 tests, 12214 checks, 0 failures` (ASan/UBSan, `-Werror`; the full `make host-test` has one failure, `testsongs_render_hash_matches_golden`, which also fails on untouched upstream `v2` on the development machine). The file had 18 tests before the branch; 51 were added. Build/run: `make -C tests` (all host tests); this was run as `make -C tests OUT=/tmp/ot-host-tests /tmp/ot-host-tests/midi_cc_test`, executed from `tests/`.

| Area | Tests (examples) |
|---|---|
| Parser / checksum | `cc_template_parse_*`, `cc_template_removed_protocol_options_degrade` (`mode=nrpn`/`rpn` → `cc`, `encoding`/`vh`/`vl`/`sum_7`, `program`/`bank_*` ignored), `cc_template_build_sysex_*`, `cc_template_scaling_signed_math`, `cc_template_msg_tokens_stay_byte_aligned`, `cc_template_parse_unusable_sections_do_not_leak`, `cc_template_values_are_clamped_not_wrapped` |
| Groups / types | `cc_template_group_*` (parsing, dedup, truncation, overflow, fallback), `cc_template_control_type_*`, `cc_slot_option_label_no_pipe_tail` |
| Presets | `cc_preset_*`, `cc_program_change_is_two_bytes` (2-byte frame, wrap, owner check, `P:n` in the sub-title on both pages), `cc_preset_overwrite_survives_strict_rename_and_leaves_no_tmp`, `cc_page2_soft_keys_and_sixteen_fixed_preset_slots` (F1..F8 labels and bindings, F4/F7 inert, F5/F6 Program Change, the 16 slots incl. the top one (bit 15), F3 into an empty slot and overwrites under strict rename, F2 ignoring empty slots) |
| Per-channel / owner | `cc_template_per_channel_assignment`, `cc_template_16_channel_sync`, `cc_template_owner_channel_isolation`, `cc_template_send_needs_the_owning_channel`, `cc_template_hidden_while_replaced` |
| FX routing | `cc_field_slot_*`, `cc_emit_slot_packets_and_mask`, `cc_sequencer_fx_follows_template_and_isolates_channels` |
| Limits / safety | `cc_template_app_file_limits`, `cc_template_truncated_and_garbage_input_is_safe` |
| UI | `cc_template_pages_fit_the_display_list`, `cc_template_page2_keys_and_play` (Play reaches the transport; `F8`/`Delete`/`I.Param` leave or toggle Page 2; scrolling column 0 sends nothing) |
| Shipped files | `cc_shipped_templates_parse_and_stay_on_the_wire_format` (24 files: parse, < 16384 B, stem fits, SysEx frames `F0 … F7` with data bytes < 0x80 for values 0/1/64/127 on channels 0/15) |

### 4.6 Simulator MIDI log

`sim/src/host_midi.cpp`: when the environment variable `OT_SIM_MIDI_LOG` is set (any value), every `HostMidi::send()` prints to stderr `[MIDI TX <USB|DIN> <len>B] XX XX …` (uppercase hex). A packet routed to both ports appears twice, once per port.

### 4.7 Program Change

- `App::stepProgram(int dir)` (`midi_cc_app.cpp`), bound to `F5` (`dir < 0`) and `F6` (`dir > 0`) on Page 2. It refuses (returns false, sends nothing) unless the active channel is a MIDI channel and `gCcTemplate` is valid and owned by it.
- The state is `midiChProgram_[ch]`: `0xFF` = Off, else `0..127`. A step wraps within `0..127`; from Off, `-` gives 127 and `+` gives 0.
- It sends exactly two bytes, `0xC0 | ch` then the program, through `routeMidi()` with mask `cfg.midiOut & 3`. There is no Bank Select (CC 0 / CC 32) and no template-defined program.
- The counter is reset to Off whenever a template is loaded (`loadCcTemplateForInstrument`) or cleared (`clearCcTemplate`). Switching to another channel and back (`syncCcTemplateForCurrentInstrument`) keeps it. It is not stored in a template, a preset or `project.mt`, and a preset recall never sends it.
- The number is shown raw (no `program_base` offset) as `P:n`, or `P:--` when Off, in the sub-title of Page 1 and Page 2 whenever a template is loaded.
- Unrelated to the stock pattern-FX Program Change (a CC A..F field whose stored value is `0x80`, §2.3).

### 4.8 Flash budget and `-Os` scope

- CI builds with Arm GNU 14.2.Rel1 and fails the flash check above 720,000 B of padded `.text + .data` (§4.1). Upstream `v2` plus this feature did not fit: the PR merge measured 720,896 B padded (714,900 B unpadded) before the trims in §3.7 and §2.2.
- `#pragma GCC optimize("Os")` is applied to the whole of `src/core/app/app.cpp` and `src/core/sequencer/sequencer.cpp` (the two files, not `screen_instrument.cpp`, `midi_cc_template.cpp` or `midi_cc_app.cpp`, which the Makefile already builds `-Os`). Measured on GCC 14.2 at the 714,124 B state (after the file split, before the protocol/Program Change trims): without both pragmas the unpadded end was 721,076 B (+6.9 KB); with only the sequencer pragma 716,964 B; with only the `app.cpp` pragma 718,220 B. Both are therefore needed for the budget.
- Side effect: `App` code that the Makefile deliberately keeps `-O2` (`App::preBlock` and the `ISequencerHost` callbacks in `app.cpp`) and the whole sequencer engine are compiled `-Os`. `make perf-gate` (required by `AGENTS.md` for audio-path changes) has **not** been run for this; run it before opening the PR.
- Splitting the cold template/preset `App` code into `midi_cc_app.cpp` saved no bytes by itself (it is `-Os` either way); it keeps that code out of the `-O2`-listed file should the pragma be dropped later.

## 5. Capabilities & Current Limitations

| Supported today | Intentionally not done |
|---|---|
| External MIDI (`mode == 3`) CC and SysEx slots, 192 slots / 15 groups per template | **One template in RAM**: `gCcTemplate` holds only the selected channel's template. Other channels keep raw CCs during multi-channel pattern playback until that channel is selected (`ownerChannel` mismatch → fallback) |
| 16 per-channel template stems and Program Change counters while the app runs; switching instrument reloads the stem | **No persistence in `project.mt`** for per-channel stems and Program counters (`midiChTemplate_`, `midiChProgram_` are App members only); live slot values are not saved either, only via `.ccpre`. Only the CC A..F slot selection (`MidiInstrument::cc[]`) persists |
| Pattern CC FX A..F mapped to slots (same resolver as the UI), raw CC/PC/pressure fallback | Hard caps: 192 slots, 15 groups, 16 entries in the template list (15 templates + `Default`), 16 preset slots per template, 32-byte expanded SysEx frame, 16384-byte file |
| Paced preset recall (16 fixed preset slots per template), `skip_recall` | `min`/`max` are unsigned `uint8_t` (0..255): no negative bounds |
| Atomic preset save, overwrite-safe on FatFs | `ch` is a whole byte: nibble-packed headers (Yamaha `0x10 \| ch`) need a literal byte, so `yamaha_dx7.ccmap` is fixed to channel 1 |
| Host MIDI trace (`OT_SIM_MIDI_LOG`) | No CC → SysEx conversion on incoming MIDI; templates are used only from the Instrument screen, preset recall and the sequencer FX |

The protocol surface is deliberately small (§3.7): no NRPN/RPN, no 14-bit or nibble encodings, one value byte per SysEx, one checksum, no Bank Select. Other observations from the code: the Program Change number is not stored in templates or presets (live per-channel counter only, §4.7); a slot without a `label` is invisible to Page 1 and to `ccFieldSlot` but appears as `?` on Page 2.

## 6. Roadmap & Possible Follow-Up Extensions

1. **Multi-slot relative macros**: bipolar offsets around saved slot values, paced through `tickCcRecall` (for example 6-operator FM like the DX7).
2. **Project-level persistence** of per-channel template stems and program numbers in `project.mt`.
3. **Multi-channel resident slot cache** so SysEx output works on several pattern tracks at once.
4. **Nibble-packed status/channel tokens** (e.g. `10+ch` for Yamaha `0x1n`) and signed `int16_t` parameter bounds.
5. **Restoring removed protocol options** (§3.7: NRPN/RPN, two-byte encodings, more checksums, Bank Select) if flash budget allows; each would need its tests back.
6. **Hardware controller banking**: map a fixed 16-CC encoder bank onto the active Page 2 group rows.
