# OpenTracker

OpenTracker is an open-source, clean-room firmware for the **original Polyend Tracker**,
written from behavioural specifications. It contains no Polyend code, fonts, icons or
graphics, and is not affiliated with or endorsed by Polyend.

## Screenshots (2.2.1, on an original Tracker)

| Pattern (synth drums, FX) | 8-track view (Pattern + Note) |
|---|---|
| ![Pattern](screenshots/2.2.1/pattern.png) | ![8-track view](screenshots/2.2.1/pattern-8-tracks.png) |
| **Synth Parameters (ACD)** | **Edit Patch (PERC kit)** |
| ![Synth Parameters](screenshots/2.2.1/synth-parameters.png) | ![Edit Patch](screenshots/2.2.1/edit-patch-perc.png) |
| **Sample Editor, stereo sample** | **Live resampling** |
| ![Sample Editor](screenshots/2.2.1/sample-editor-stereo.png) | ![Live resampling](screenshots/2.2.1/live-resampling.png) |
| **Performance FX** | **Config: USB Storage** |
| ![Performance](screenshots/2.2.1/performance.png) | ![Config, USB Storage](screenshots/2.0.1/config-usb-storage.png) |

2.x brings the newer Tracker Mini features to the original hardware: 16 tracks, synth
engines, stereo samples, Mini-compatible project files and USB Storage mode. These notes cover
the whole 2.x line (2.0 to 2.2.3); the full list is in the release notes of the
[2.2.3 download](https://github.com/sandlbn/polyend-tracker-re/releases).

## New in 2.2.2 to 2.2.3

- **Stream long samples from the card** (optional, Off by default): Config > General >
  Stream from card. Long samples load only their start into memory and play the rest from
  the SD card, so projects with long stems fit. The Sample Loader marks files that will
  stream with `~`.
- **Your own colour themes:** theme files in `/Themes` on the card, plus Export theme. Twelve
  example themes come as a separate download, among them Halloween (contributed by
  AnthonyBerg1983).
- **Steady MIDI clock on the DIN jack** while you change screens, and **pitch bend** from a
  MIDI keyboard on live notes.
- **Synth stereo Width**, and a hand-turned Synth Macro now takes over from a pattern FX CC.
- **Stack overflow protection** (contributed by syamajala) and many fixes from user and
  beta reports, among them the Sample Editor, synth notes in the pattern editor and
  starting without an SD card.

## New in 2.1 to 2.2.1

- **All five Mini synth models play:** FAT (2.1) and WTFM (2.2) joined ACD, VAP and PERC, with
  74 presets of our own in the preset pack (`OpenTracker-Presets-1.2`).
- **Live resampling** (2.1.2, contributed by syamajala): record the mix, one track or Line In
  into a new instrument while the pattern keeps playing.
- **Waveforms like the Tracker+ / Mini:** sample envelopes, stereo samples as two lanes, and a
  preview playhead on the Sample Recorder and Sample Editor.
- **Closer to the stock manual:** about 30 details fixed after a check against the stock 1.9.2
  manual (live-record velocity, Slice-mode pads, Performance labels, MIDI CC lists and more).
- **User-report fixes:** live recording (first note with Pre-roll, OFF steps, red cursor), MIDI
  channels on the pads, a crack in the headphones at power-on, headphone level +1 dB.
- **More free memory:** Games is no longer built into the image (on 2.x `make OT_GAMES=1` brings it
  back), and the file browsers share one buffer (PR #28, syamajala).

## New in 2.0

### Tracker Mini project compatibility
- Projects are saved in the **Tracker Mini 2.2.1 format**: 16-track patterns, the three
  synth slots, track names and mutes for tracks 13–16.
- **Synth patches** use the Mini's `.patch` files. They are stored with the project and in a
  library at `Patches/<ENGINE>/`. All 299 Mini factory patches load and save back unchanged.
- Older original-Tracker projects open as they are, with tracks 13–16 empty.

### 16 tracks
- Tracks 13–16 work like MIDI tracks 9–12: notes, MIDI channels, CC A–F, pitch bend,
  velocity, mute and solo. Performance Play mode, Pattern length and Step repeater act on them
  too (no voice FX, levels or per-track patterns, as on the Mini).
- Pattern pages through all 16 tracks. Song shows a scrolling 12-track window.
- Fill, copy and paste work across all 16 tracks.

### Synth engines (instruments S1–S3)
- **Three synth slots**, played from any track as instruments S1–S3.
- Five engines, our own sound design following the Mini's parameter sets:
  - **ACD**: acid bass and lead, with a 24 dB and a ladder-style filter, and glide;
  - **VAP**: virtual-analog poly, with morphing oscillators, hard sync, 15 filter types and a
    6-slot modulation matrix;
  - **PERC**: drum kit with kick, snare, hats, cymbal, perc and tom;
  - **FAT** (2.1): a stack of detuned saws for supersaw pads, leads and basses;
  - **WTFM** (2.2): two-operator wavetable FM, from electric pianos to bells.
- **Macros:** FX columns A–F drive macros 1–6, and Volume drives macro 7.
- **Voices:** a shared pool of 4 voices by default, adjustable in Config > General > Synth
  voices (1–8).
- **Screens, after the Mini's layout:**
  - Synth Parameters: model, polyphony, gain, pan, sends.
  - Synth Macros.
  - Edit Patch: sections on the pads; Save, Save As, Init.
  - Load Patch popup with Preview.
  - Synth 1–3 level columns with meters on Global Mixer page 3.
- Exports include separate stems `synth_1..3.wav`.

### Stereo samples
- Stereo WAVs keep both channels on import.
- They play in stereo in one-shot, loop, slice and beat-slice modes. Pan works as balance.

### Performance and monitoring
- **CPU meter** in the title bar (Config > General > CPU meter: Auto, Always or Off).
- **Voice limiter:** if the audio gets close to its limit, only synth voices are cut; sample
  tracks never are.
- **Faster loading:** project loading does about half the work in our host model (not yet
  timed on the device).
- **Smoother display:** frames go to the screen over DMA without waiting.
- **More code in fast internal RAM:** the hottest audio and synth code runs from it.
- **USB serial diagnostics:** CPU, peak breakdown, display, SD and radio/recorder lines.

### USB Storage mode (2.0.1)
- **Config > USB > USB Storage: On** shows the SD card on a connected computer as a USB drive,
  as on the Tracker Mini. Copy projects, samples and patches without taking the card out.
- Playback stops and the project is saved first. Keep the power and the USB cable connected
  while files are transferred.
- To finish: eject the drive on the computer, then press **Exit** (or set the row back to
  **Off**). The project reloads from the card. If the computer still uses the drive, Exit
  first reminds you to eject it.
- The setting is always **Off** after power-on.
- About 1 MB/s (full-speed USB; measured 1,033 KB/s on a real Tracker). Tested with Linux
  and macOS; Linux can take a few seconds longer to notice the drive. USB MIDI and the
  serial log keep working.
- If the cable is pulled during a transfer, the Tracker recovers within half a second.
- The drive has a stable serial number, so a computer keeps recognising the same Tracker.
  On Windows, the Tracker may appear once as a new device (new COM/MIDI port).

## Install

1. Copy `PolyendTrackerOTv223.ptf` to `/Firmware` on the SD card. Keep the name; the
   bootloader only accepts 24-character names.
2. Go to **Config > Firmware update**, select it and confirm. If the screen stays dark
   after the update, press the power button once.

**Going back:** keep the stock `PolyendTracker_1.9.2.ptf` in `/Firmware`. Install it the
same way, or put its file name into `/Firmware/ot_restore.txt` and power-cycle. Keep only the
image you want, plus stock, in `/Firmware`: the rear reset button installs a random `.ptf`
from that folder.

**Stack guard:** 2.x stops a stack overflow with a reset and says "Restarted after a crash
(stack overflow)" on the next boot. To run without the guard, put an empty
`/Firmware/ot_noguard.txt` on the card.

**Note:** projects saved by 2.x use the Mini's 16-track patterns. Stock firmware for the
original Tracker reads only tracks 1–8 of those patterns (expected from the stock loader's
rules; not yet confirmed on a stock unit).

### Modules from the card

A synth or effect module can also be loaded from the SD card instead of being compiled in.
`make otm OTM_MODULE=<path>` (the path as in a profile, relative to `MODULES_DIR`) builds
it into `build/<profile>/otm/<name>.otm` with the firmware's flags; it needs Python's
[pyelftools](https://pypi.org/project/pyelftools/). Copy the file into `Modules/` on the
card. At boot the firmware loads every `Modules/*.otm` after the compiled-in modules:

```
make otm OTM_MODULE=../opentracker-fx/modules/tape
make otm OTM_MODULE=modules/fm4
```

The modules run from a pool at the bottom of the stack (all the room the 25 KB stack floor
leaves, about 54 KB), and the stack guard moves above it. A module is refused when it doesn't fit, when its id is already loaded
(compiled in or an earlier file), or when it was built for another firmware or needs a
symbol the firmware doesn't export (`src/core/modules/module_exports.txt`): "needs
updating". The screen names the first refused module on boot. Files load in name order, up
to the profile's card modules rounded up to the next multiple of 8, and at least 16
(`full` and a profile with none: 16); the rest are skipped. A module from the card gets no SDRAM (the profile's module SDRAM
is sized for the compiled-in modules), so one that needs it has to be compiled in.
`profiles/sdtest.toml` is the `full` profile without ACD and Tape, for trying the loader
with those two (and FM4S) from the card. `make otm-test` checks the tool's images against
the linker's.

**Card synths** load when the project uses them. At boot a synth module is only listed, so its engines show in the Model list. Open loads the
card synths the project's slots use, before the slots' patches, and a Model change loads
the new one once the choice has rested for 1/4 s, while stopped (while playing, the slot
says "Loads at Stop"). Every load stops the synth voices. A synth that doesn't fit the
pool stays unloaded, with "Card memory full" on its slot; the first slot gets the room
first, and two slots on one engine load it once. A profile entry with `card = true`
stays out of the image, and `make card` builds it into `build/<profile>/otm/`; the host
builds (tests, simulator, tools) compile it in. `full` lists the thirteen synths it doesn't
build in (FM4S, JU6S, D-Type, CS-Type, A-Type, T-Type, 8-Type, Hand, B-Type, ARC, 1-Type, V-Type, 6-Type) as
card modules, so its image stays the same and any of them can come from the card. 1-Type's
.sy1 patches convert on a computer with `tools/sy1_to_patch` (Patches/1TYPE/).
Leaving USB Storage mode lists `Modules/` again, so a synth module added, replaced or
removed from a computer takes effect without a restart. A module loaded for good at boot (no synth engines, or an effect that is also
a slot insert) stays as the boot loaded it and still needs one.

**Patch files of another format.** A synth module's descriptor may name a file type of its
own (`PatchImport` in `src/core/modules/synth_descriptor.h`, for example a 6-Type `.syx`
bank), and Load Patch then lists those files in `Patches/<engine>/` beside the `.patch`
files. A file of at least the module's bank size comes first and opens like a folder (F8
or Right; Left goes back): its patches preview, play on the pads and load like `.patch`
files. A smaller file sits with the patches and loads at once. A loaded patch is the
engine's Init patch plus what the module reads from the file, named after it, and Save
writes it as a normal `.patch`. The descriptor's `initPatch` adds the engine's own data to
its Init patch; modules keep such data in patch fields of their own
(`patchOpaqueBytes` / `patchSetOpaqueBytes`, exported to card modules).

**Card effects** load while they are on. `full` builds Dirt, BBD and Tape in, as `classic`
does (Dirt and BBD are also synth slot inserts, and a project must play them without the
card); LoFi, Chorus and Echo are card modules (`make card`). A card module whose effect is
also a slot insert (a `dirt.otm` on `retro`) is not loaded on demand: it loads at boot for
good, as other modules do. **Shift + Master** opens the FX bank,
every master effect in the order the mix runs through them (Dirt, LoFi, Chorus, BBD, Echo,
Tape, fixed: `ModuleHost::chainOrder`, built in or from the card alike). Each row says On,
Off or Card (not loaded); the right panel shows where the effect lives, its memory and its
place in the chain. Up/Down or the encoder picks, F1 turns it on or off, F2 opens its own
settings page, and Shift + Master goes back (settings page to bank, bank to Master).
Turn on loads it at once while stopped, or at the next Stop while playing ("At Stop");
Turn off silences it at once and it leaves memory at the next Stop. Open loads the effects
the project has data for that are on; the data of an effect that isn't loaded is kept in
the project as it was. A module that needs SDRAM (Echo's 48 KB line) gets it from the top
of the sample memory while it is loaded (`SampleBank::setModuleHold`, `ModuleHost::
setCardSdram`; the `.otm` header carries the size): samples come first, and the bank says
"Not enough sample memory" when they don't leave room. Card effects and card synths share
the pool; when it is full the bank says "Card memory full" (the three take about 14 KB of
the ~54 KB, so a few card synths fit beside them).
Without `Modules/` there are only the built-in master effects; projects still open and play.

**Module effects in the Sample Editor.** On images with synth slot inserts the Sample
Editor's effect list goes on after the 17 stock effects with the slot-insert effects the
image has, built in or loaded from the card (up to 16), marked with a `*` (`*Drive`,
`*Chorus`, `*Phaser`, `*Tremolo`, `*Bitcrush`, `*Overdrv`, `*Distort`, `*Filter`,
`*Compress`, `*RingMod`, `*Wavefold` on `full` and `classic`). They work like the stock
effects with parameters: Select opens their settings, Preview plays the processed
selection, and Apply writes it into the selection (one undo). The editor runs its own fresh
instance of the effect (`src/core/app/sample_fx_mod.cpp`), already fully on at the first
frame; the selection keeps its length (no tail). A mono sample gets the mean of the
effect's two sides, so stereo motion (Tremolo's Pan, Ring Mod's Spread) is reduced on it.
The master-only effects (Tape, LoFi, Chorus, Echo) are not listed.

A synth's `.otm` carries its **hot row**: the functions that do most of its work, hottest
first, from `tools/hot_rows/<module>.hot`. When the image has a fast block in SRAM_L, the
loaded synths take turns in it and as much of each row as fits runs from there; the rest
runs from the pool. Without it a card synth costs about a quarter more CPU per voice than
built in. The rows come from every mode of every synth under the QEMU bench
(`profiles/allsynths.toml`): run `make hot-rows` after changing a synth's DSP code and
commit the new rows. `make OT_POOL_TEST=1 PROFILE=pooltest` builds a measurement image
with a 12 KB fast block, for test songs 23-30 ("OT Pool N").

**Shared fast pool** (on by default when the profile compiles in a synth with a hot row;
`make OT_HOT_POOL=0` builds the old layout into `build/<profile>/nopool` as a fallback
image): the built-in synths join in. Each built-in
synth with a hot row keeps one section per function (`OT_FASTRUN_ROW=1`), and its row runs
from flash, laid out back to back (`tools/hot_pool.py layout`). The SRAM_L room that the
synths' `.fastrun` code took (13,696 B) becomes the fast block, and all the project's
synths take turns in it, built in or from the card, in slot order. A built-in row moves
into its share when the slots change (Open, or a Model change while stopped); its calls
back into flash go through stubs, and its tables and vtable pointer follow it
(`src/core/modules/hot_rows.h`). A row with no room keeps running from flash: slower,
never wrong. The image links twice with `--emit-relocs`: `tools/hot_pool.py table` writes
the move tables from the first link, and the second link must give the same ones. The
table step lists what still reaches a row from flash only; that code runs the flash copy
(for example PERC's snare path). Changing a synth while stopped re-shares the block,
which cuts synth notes still ringing.

## Clean room

OpenTracker stays clean-room. Polyend has published its own firmware as
[Tracker CE](https://github.com/polyend/tracker-ce) under a noncommercial licence. Please
don't read or copy CE source code, headers or binaries when working on OpenTracker, and
treat developer docs that describe its internals as source too. CE's user docs, changelog
and on-device behaviour are fine to use as a reference, in your own words.

The one exception is CE's sample editor SDK (`.ptfx` plugins), which is MIT licensed: it
and its docs may be used, with its licence kept in `third_party/`. Nothing else from CE.
See `AGENTS.md` for the full rules.


## Known limitations

- The synth sound is own design: settings match the Mini, the sound is close but not
  identical.
- The synth voice pool defaults to 4 because of the processor's speed.
- USB Storage mode: back up the card before first use; Linux systems without a desktop may need
  `partprobe` or a re-plug to see the card.
- The USB ID is the pid.codes test ID 1209:0001.
- Live resampling from Line In starts 10–14 ms late (the round trip through external gear);
  compensation is planned.
- Games (the NES player) is not in the image since 2.2.1; on 3.x nothing reaches the Games screen.
- Stream from card is new and Off by default; please report anything odd when you turn it on.
- A couple of Performance screen issues are still open (among them the global Pattern length
  in Song mode); fixes are planned for the next version.

## Test songs

The package's `Projects/` folder holds eleven OT Test songs (among them one per synth engine
and an IDM track using three engines at once) and seven BLAST GRID synth remixes
(Title, World 1, World 4, Battle, Battle FM, Boss, Final Boss). Copy them to `/Projects` on
the card.

Downloads: https://github.com/sandlbn/polyend-tracker-re/releases
