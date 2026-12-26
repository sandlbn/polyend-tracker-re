// Pattern editor (spec 06 §1): FX value display (03 §3.6), live-record
// transport (06 §1.4/§1.8), arrangement arrows (06 §1.5), column-view mask
// (06 §1.9), PERF marker, hold popups, Fill and focus rules.
#include <cstring>
#include <string>
#include <vector>

#include "test.h"
#include "ui_fakes.h"

#include "app/project_fields.h"
#include "formats/wav.h"
#include "sequencer/seq_tables.h"
#include "ui/fx_text.h"
#include "ui/screens.h"

using namespace ot;

static PatternScreen& pe(Harness& h) { return *static_cast<PatternScreen*>(h.app->ui.screen(kModPattern)); }

static std::string val(FxId t, uint8_t v) {
    char b[5];
    fxValueText(uint8_t(t), v, b);
    return b;
}
static std::string cell(FxId t, uint8_t v) {
    char b[8];
    fxCellText(uint8_t(t), v, b);
    return b;
}

TEST(fx_value_text_transforms) {
    CHECK(val(FxId::Tempo, 60) == "120");
    CHECK(val(FxId::Tempo, 200) == "400");
    CHECK(val(FxId::Tempo, 4) == "STP");
    CHECK(val(FxId::Roll, 1) == "  1");
    CHECK(val(FxId::Roll, 9 * 2 + 3) == "V 3");
    CHECK(val(FxId::Roll, 53) == "R16");
    CHECK(val(FxId::Roll, 0) == " --");
    CHECK(val(FxId::MidiChord, 0) == "-");
    CHECK(val(FxId::MidiChord, 5) == "47");
    CHECK(val(FxId::MidiChord, 12) == "7E");
    CHECK(val(FxId::MidiChord, 29) == "57B");
    CHECK(val(FxId::Arp, 1) == "/ 8");
    CHECK(val(FxId::Arp, 12) == "\\ 8");
    CHECK(val(FxId::Arp, 33) == "R.8");
    CHECK(val(FxId::Panning, 0) == "-50");
    CHECK(val(FxId::Panning, 100) == "50");
    CHECK(val(FxId::MicroTune, 0) == "-99");
    CHECK(val(FxId::MicroTune, 198) == "99");
    CHECK(val(FxId::Tune, 0) == "-24");
    CHECK(val(FxId::Tune, 48) == "24");
    CHECK(val(FxId::Slice, 0) == "1");
    CHECK(val(FxId::Slice, 47) == "48");
    CHECK(val(FxId::VolumeLfo, 0) == "24");
    CHECK(val(FxId::VolumeLfo, 23) == "/64");
    CHECK(val(FxId::PanningLfo, 0) == "128");
    CHECK(val(FxId::FilterLfo, 28) == "/64");
    CHECK(val(FxId::FinetuneLfo, 20) == ".19");
    CHECK(val(FxId::BreakPattern, 1) == "BRK");
    CHECK(val(FxId::Off, 0) == "OFF");
    CHECK(val(FxId::ReversePlayback, 0) == ">>>");
    CHECK(val(FxId::ReversePlayback, 1) == "<<<");
    CHECK(val(FxId::Swing, 50) == "50");
    CHECK(val(FxId::Volume, 7) == "7");
    CHECK(val(FxId::BreakPattern, 0) == "---");
    // Cell text (spec 16 §A.8): symbol + right-aligned 3-char value.
    CHECK(cell(FxId::Volume, 50) == "V 50");
    CHECK(cell(FxId::Volume, 100) == "V100");
    CHECK(cell(FxId::Panning, 25) == "P-25");
    CHECK(cell(FxId::Tempo, 4) == "TSTP");
    CHECK(cell(FxId::Off, 0) == "!OFF");
    CHECK(cell(FxId::Roll, 9 + 2) == "Rv 2");
    CHECK(cell(FxId::Roll, 53) == "RR16");
    CHECK(cell(FxId::None, 0) == "----");
    for (int t = 1; t < kFxCount; ++t)
        for (int v = 0; v < 256; v += 17) CHECK(cell(FxId(t), uint8_t(v)).size() == 4);
}

TEST(z_cell_text_and_help_range) {
    char b[8];
    fxCellText(0, uint8_t(kFxPresetCmdBase + 3), b);
    CHECK_STR(b, "Z  3");
    fxCellText(0, kFxPresetCmdBase, b);
    CHECK_STR(b, "Z  0");
    fxCellText(0, 50, b);
    CHECK_STR(b, "----");
    CHECK(std::strlen(fxDescription(kFxSynthPreset)) > 10);
    CHECK(std::strstr(fxHelpText(kFxSynthPreset), "From") != nullptr);
}

TEST(z_from_a_pad_and_the_last_fx_type_stays_a_stored_type) {
    Harness h;
    App& a = *h.app;
    pe(h);
    const uint8_t last = a.project.u8(pf::kLastFxType);
    h.tap(btn::Rec);
    h.tap(btn::Fx1);
    h.down(btn::Fx1);
    h.pad(43);
    h.up(btn::Fx1);
    const StepFx& f = a.pattern().tracks[0].steps[0].fx[fxSlotForColumn(2)];
    CHECK(isPresetCmd(f.type, f.value));
    CHECK_EQ(int(a.project.u8(pf::kLastFxType)), int(last));   // other firmware reads this byte
    pe(h).step = 0;
    h.pad(5);   // value
    CHECK_EQ(int(f.value), kFxPresetCmdBase + 5);
}

// Issue #186 (comment): an FX used on one step can be stamped on a blank
// step, as the last note and the current instrument are. On an empty FX
// cell in edit mode (one cell, not a selection):
//  - a pad writes the last chosen FX type (pf::kLastFxType) with the pad's
//    value (stock manual, "Detailed application of an effect to an empty
//    step"; MANUAL_AUDIT 5.16);
//  - the encoder push writes the FX touched last with its value [I];
//  - Fx1/Fx2 held into its list opens on the FX touched last [I]; the
//    release writes it only when the list was used or the key was held
//    for 500 ms, as the Note key, with the touched value [I].
// Before, all of them left the cell empty (the list opened on "None").
TEST(fx_stamp_last_used_on_a_blank_step) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    auto fx = [&](int s) -> const StepFx& { return a.pattern().tracks[0].steps[s].fx[fxSlotForColumn(2)]; };
    auto type = [&](int s) { return int(fxLogicalType(fx(s).type, fx(s).value)); };
    h.tap(btn::Rec);
    h.tap(btn::Fx1);
    CHECK_EQ(p.col, 2);
    // Step 0: Fx1 held + encoder picks Panning (None -> Off -> Volume -> Panning).
    h.down(btn::Fx1);
    h.enc(3);
    h.up(btn::Fx1);
    CHECK_EQ(p.col, 2);
    CHECK_EQ(type(0), int(FxId::Panning));
    const int def = fx(0).value;
    h.enc(10);   // its value
    const int used = fx(0).value;
    CHECK(used != def);
    // Encoder push on a blank step: the FX touched last with its value.
    p.step = 4;
    h.tap(btn::EncPush);
    CHECK_EQ(type(4), int(FxId::Panning));
    CHECK_EQ(int(fx(4).value), used);
    CHECK_EQ(p.step, 4 + a.stepJump());   // then advances, as for notes
    // A pad on a blank step: the last FX type with the pad's value.
    p.step = 8;
    h.pad(10);
    CHECK_EQ(type(8), int(FxId::Panning));
    CHECK_EQ(int(fx(8).value), int(pops::fxValueFromPad(uint8_t(FxId::Panning), 10)));
    // The value edited last is the one stamped next.
    p.step = 8;
    h.enc(5);
    const int used2 = fx(8).value;
    p.step = 10;
    h.tap(btn::EncPush);
    CHECK_EQ(type(10), int(FxId::Panning));
    CHECK_EQ(int(fx(10).value), used2);
    // Fx1 held 500 ms on a blank step: the list opens on the FX touched last
    // and the release writes it with the touched value.
    p.step = 12;
    h.down(btn::Fx1);
    h.run(550);
    CHECK(p.popup().isOpen());
    CHECK_EQ(p.popup().cursor(), pops::fxOrderIndex(uint8_t(FxId::Panning)));
    h.up(btn::Fx1);
    CHECK(!p.popup().isOpen());
    CHECK_EQ(type(12), int(FxId::Panning));
    CHECK_EQ(int(fx(12).value), used2);
    // Another type picked in the list gets its default value.
    p.step = 13;
    h.down(btn::Fx1);
    h.run(250);
    h.enc(-1);   // Panning -> Volume
    h.up(btn::Fx1);
    CHECK_EQ(type(13), int(FxId::Volume));
    const int volDef = fx(13).value;
    CHECK_EQ(volDef, int(pops::fxDefaultValue(uint8_t(FxId::Volume))));
    p.step = 16;
    h.tap(btn::EncPush);
    CHECK_EQ(type(16), int(FxId::Volume));
    CHECK_EQ(int(fx(16).value), volDef);
    // On a step that holds an FX the encoder push and pads keep their stock
    // meaning: value 0 (clamped) / the pad's value for the FX already there.
    p.step = 0;
    h.tap(btn::EncPush);
    CHECK_EQ(type(0), int(FxId::Panning));
    CHECK_EQ(int(fx(0).value), 0);
    p.step = 0;
    h.pad(20);
    CHECK_EQ(type(0), int(FxId::Panning));
    CHECK_EQ(int(fx(0).value), int(pops::fxValueFromPad(uint8_t(FxId::Panning), 20)));
}

// A plain Fx press that only lasts past the list delay (180 ms) on an empty
// step writes nothing: the release writes only when the list was used (the
// encoder, the arrows or a pad) or the key was held 500 ms. On a step that
// holds an FX the release keeps writing the list's choice.
TEST(fx_slow_press_on_a_blank_step_writes_nothing) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    auto fx = [&](int s) -> const StepFx& { return a.pattern().tracks[0].steps[s].fx[fxSlotForColumn(2)]; };
    auto type = [&](int s) { return int(fxLogicalType(fx(s).type, fx(s).value)); };
    h.tap(btn::Rec);
    h.tap(btn::Fx1);
    h.down(btn::Fx1);
    h.enc(3);   // Panning on step 0
    h.up(btn::Fx1);
    CHECK_EQ(type(0), int(FxId::Panning));
    p.step = 2;
    h.down(btn::Fx1);
    h.run(300);
    CHECK(p.popup().isOpen());
    h.up(btn::Fx1);
    CHECK(!p.popup().isOpen());
    CHECK_EQ(type(2), 0);
    // Moved away and back: used, so the release writes.
    h.down(btn::Fx1);
    h.run(250);
    h.enc(1);
    h.enc(-1);
    h.up(btn::Fx1);
    CHECK_EQ(type(2), int(FxId::Panning));
    // A pad picking an entry is a use too.
    p.step = 3;
    h.down(btn::Fx1);
    h.run(250);
    h.pad(2);   // Volume
    h.up(btn::Fx1);
    CHECK_EQ(type(3), int(FxId::Volume));
    // A step holding an FX: the release writes the choice as before.
    p.step = 0;
    h.down(btn::Fx1);
    h.run(250);
    h.enc(-1);   // Panning -> Volume
    h.up(btn::Fx1);
    CHECK_EQ(type(0), int(FxId::Volume));
}

// A held column key used as a modifier (Delete, the encoder, ...) no longer
// opens its list, so its release writes nothing: before, the list opened
// after 180 ms anyway and the release wrote its choice on the step the
// cursor had moved to (or put back the FX the encoder had just removed).
TEST(column_key_used_as_a_modifier_does_not_commit_its_list) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    auto fx = [&](int s) -> const StepFx& { return a.pattern().tracks[0].steps[s].fx[fxSlotForColumn(2)]; };
    auto type = [&](int s) { return int(fxLogicalType(fx(s).type, fx(s).value)); };
    h.tap(btn::Rec);
    h.tap(btn::Fx1);
    h.down(btn::Fx1);
    h.enc(3);   // Panning on step 0
    h.up(btn::Fx1);
    CHECK_EQ(type(0), int(FxId::Panning));
    // (A) Fx1 held + Delete: step 0 cleared, the cursor advances; the
    // release 300 ms later writes nothing on step 1.
    p.step = 0;
    h.down(btn::Fx1);
    h.tap(btn::Delete);
    CHECK_EQ(type(0), 0);
    CHECK_EQ(p.step, a.stepJump());
    h.run(300);
    CHECK(!p.popup().isOpen());
    h.up(btn::Fx1);
    CHECK_EQ(type(0), 0);
    CHECK_EQ(type(p.step), 0);
    CHECK_EQ(type(1), 0);
    // (B) Fx1 held, the encoder turns the FX back to None at once; the
    // release 300 ms later leaves it empty.
    p.step = 4;
    h.down(btn::Fx1);
    h.enc(3);   // None -> Panning
    h.enc(-3);  // -> None
    h.run(300);
    CHECK(!p.popup().isOpen());
    h.up(btn::Fx1);
    CHECK_EQ(type(4), 0);
    // Instr held + Delete: the instrument list does not open, the release
    // writes no instrument on the next step.
    h.tap(btn::Note);
    p.step = 8;
    Step& s8 = a.pattern().tracks[0].steps[8];
    s8.note = 60;
    s8.instrument = 5;
    const Step s9 = a.pattern().tracks[0].steps[8 + a.stepJump()];
    h.down(btn::Instr);
    h.tap(btn::Delete);
    h.run(300);
    CHECK(!p.popup().isOpen());
    h.up(btn::Instr);
    const Step& n9 = a.pattern().tracks[0].steps[8 + a.stepJump()];
    CHECK_EQ(int(n9.note), int(s9.note));
    CHECK_EQ(int(n9.instrument), int(s9.instrument));
}

// A selection keeps the stock rule: pads and the encoder push change only
// the cells that already hold an FX; the empty ones are not stamped.
TEST(fx_stamp_only_on_a_single_cell) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    auto fx = [&](int s) -> const StepFx& { return a.pattern().tracks[0].steps[s].fx[fxSlotForColumn(2)]; };
    auto type = [&](int s) { return int(fxLogicalType(fx(s).type, fx(s).value)); };
    h.tap(btn::Rec);
    h.tap(btn::Fx1);
    h.down(btn::Fx1);
    h.enc(2);   // Volume on step 0
    h.up(btn::Fx1);
    CHECK_EQ(type(0), int(FxId::Volume));
    p.step = 0;
    p.anchorStep = 3;
    p.anchorTrack = 0;
    p.selState = 2;
    h.pad(30);
    CHECK_EQ(type(0), int(FxId::Volume));
    CHECK_EQ(int(fx(0).value), int(pops::fxValueFromPad(uint8_t(FxId::Volume), 30)));
    for (int s = 1; s <= 3; ++s) CHECK_EQ(type(s), 0);
    p.step = 0;
    p.anchorStep = 3;
    p.selState = 2;
    h.tap(btn::EncPush);
    CHECK_EQ(type(0), int(FxId::Volume));
    for (int s = 1; s <= 3; ++s) CHECK_EQ(type(s), 0);
}

// Stock: pf::kLastFxType follows the type choices only (Fx key + encoder /
// pad, the list). Editing a value elsewhere changes the FX the encoder push
// stamps [I], not that byte: Fx-held + encoder push still writes the chosen
// type. Choosing None leaves the remembered type alone.
TEST(fx_last_type_follows_type_choices_only) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    auto fx = [&](int s) -> const StepFx& { return a.pattern().tracks[0].steps[s].fx[fxSlotForColumn(2)]; };
    auto type = [&](int s) { return int(fxLogicalType(fx(s).type, fx(s).value)); };
    const int volOrder = pops::fxOrderIndex(uint8_t(FxId::Volume));
    StepFx& f2 = a.pattern().tracks[0].steps[2].fx[fxSlotForColumn(2)];
    f2.type = uint8_t(FxId::Panning);
    f2.value = 30;
    h.tap(btn::Rec);
    h.tap(btn::Fx1);
    h.down(btn::Fx1);
    h.pad(uint8_t(volOrder));   // Volume chosen on step 0
    h.up(btn::Fx1);
    CHECK_EQ(type(0), int(FxId::Volume));
    CHECK_EQ(int(a.project.u8(pf::kLastFxType)), volOrder);
    p.step = 2;
    h.enc(1);   // nudge the Panning value
    CHECK_EQ(int(fx(2).value), 31);
    CHECK_EQ(int(a.project.u8(pf::kLastFxType)), volOrder);
    // Fx1 held + encoder push: the chosen type, default value (stock).
    p.step = 4;
    h.down(btn::Fx1);
    h.tap(btn::EncPush);
    h.up(btn::Fx1);
    CHECK_EQ(type(4), int(FxId::Volume));
    CHECK_EQ(int(fx(4).value), int(pops::fxDefaultValue(uint8_t(FxId::Volume))));
    // The plain encoder push stamps the FX touched last: the Panning nudge
    // was before the Fx-held push, which touched Volume.
    p.step = 6;
    h.tap(btn::EncPush);
    CHECK_EQ(type(6), int(FxId::Volume));
    p.step = 2;
    h.enc(1);
    p.step = 8;
    h.tap(btn::EncPush);
    CHECK_EQ(type(8), int(FxId::Panning));
    CHECK_EQ(int(fx(8).value), 32);
    CHECK_EQ(int(a.project.u8(pf::kLastFxType)), volOrder);
    // None picked with Fx1 + pad, or in the list, leaves the type alone.
    p.step = 10;
    h.down(btn::Fx1);
    h.pad(0);
    h.up(btn::Fx1);
    CHECK_EQ(int(a.project.u8(pf::kLastFxType)), volOrder);
    p.step = 0;
    h.down(btn::Fx1);
    h.run(250);
    h.enc(-10);   // -> None
    h.up(btn::Fx1);
    CHECK_EQ(type(0), 0);
    CHECK_EQ(int(a.project.u8(pf::kLastFxType)), volOrder);
    p.step = 12;
    h.pad(0);   // a pad on an empty step: the remembered type
    CHECK_EQ(type(12), int(FxId::Volume));
}

TEST(grid_cell_text_two_digit_instrument) {
    Harness h;
    App& a = *h.app;
    Step& s = a.pattern().tracks[0].steps[0];
    s.note = 60;
    s.instrument = 4;
    s.fx[0].type = uint8_t(FxId::Tempo);
    s.fx[0].value = 4;
    s.fx[1].type = uint8_t(FxId::Panning);
    s.fx[1].value = 25;
    Step& m = a.pattern().tracks[1].steps[0];
    m.note = 62;
    m.instrument = 48;
    a.ui.dirty();
    h.run(40);
    // One glyph run per column, each in its column colour (spec 20 §4.1).
    for (const char* t : {"\"C5\"", "\"05\"", "\"TSTP\"", "\"P-25\"", "\"D5\"", "\"M01\""})
        CHECK(h.disp.lastHasText(t));
}

TEST(rec_while_recording_keeps_playing_and_punch_in) {
    Harness h;
    App& a = *h.app;
    Sequencer& sq = a.seq;
    // Rec held + Play while idle: start live recording, edit mode off.
    h.down(btn::Rec);
    h.tap(btn::Play);
    h.up(btn::Rec);
    CHECK(sq.isRecording());
    CHECK(sq.isPlaying());
    CHECK(!a.editMode);
    h.audio.pump(200);
    // Rec while recording: recording off, transport keeps playing.
    h.tap(btn::Rec);
    CHECK(!sq.isRecording());
    CHECK(sq.isPlaying());
    CHECK(!a.editMode);
    h.audio.pump(200);
    const int before = sq.masterStep();
    CHECK(before > 0);
    // Rec held + Play while playing: punch in without restart.
    h.down(btn::Rec);
    h.tap(btn::Play);
    h.up(btn::Rec);
    CHECK(sq.isRecording());
    CHECK(sq.isPlaying());
    CHECK(!a.editMode);
    CHECK(sq.masterStep() >= before);
    // Play while playing stops.
    h.tap(btn::Play);
    CHECK(!sq.isPlaying());
}

TEST(rec_toggles_edit_mode_when_not_recording) {
    Harness h;
    App& a = *h.app;
    h.tap(btn::Rec);
    CHECK(a.editMode);
    h.tap(btn::Play);   // plain Play: play from step 0, edit mode kept
    CHECK(a.seq.isPlaying());
    CHECK(!a.seq.isRecording());
    h.tap(btn::Rec);
    CHECK(!a.editMode);
    CHECK(a.seq.isPlaying());
    h.tap(btn::Play);
    CHECK(!a.seq.isPlaying());
}

TEST(horizontal_arrangement_arrow_table) {
    Harness h;
    App& a = *h.app;
    a.cfg.arrangement = 2;
    PatternScreen& p = pe(h);
    h.tap(btn::Down);   // track + 1
    CHECK_EQ(p.track, 1);
    CHECK_EQ(p.step, 0);
    h.tap(btn::Right);  // step + 1
    CHECK_EQ(p.step, 1);
    h.tap(btn::Left);   // step - 1
    CHECK_EQ(p.step, 0);
    h.tap(btn::Left);   // wraps to len - 1
    CHECK_EQ(p.step, a.pattern().tracks[0].lastStep);
    h.tap(btn::Up);     // track - 1
    CHECK_EQ(p.track, 0);
    // Shift + Right extends the selection along the steps.
    h.tap(btn::Right);
    h.down(btn::Shift);
    h.tap(btn::Right);
    h.tap(btn::Right);
    h.up(btn::Shift);
    const SelRect r = p.target();
    CHECK_EQ(r.s0, 0);
    CHECK_EQ(r.s1, 2);
    CHECK_EQ(r.t0, 0);
    CHECK_EQ(r.t1, 0);
    // Vertical arrangements: Down = step + 1.
    a.cfg.arrangement = 1;
    h.tap(btn::Down);
    CHECK_EQ(p.track, 0);
    CHECK_EQ(p.step, 3);
}

TEST(column_view_mask_eight_tracks) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    Step& s = a.pattern().tracks[7].steps[0];
    s.note = 60;
    s.fx[0].type = uint8_t(FxId::Volume);
    s.fx[0].value = 50;
    h.down(btn::Pattern);
    h.tap(btn::Fx1);
    h.tap(btn::Fx2);
    h.up(btn::Pattern);
    CHECK_EQ(p.colMask, uint8_t((1u << 2) | (1u << 3)));
    a.ui.dirty();
    h.run(40);
    // Track 8 visible; only the two FX columns.
    CHECK(h.disp.lastHasText("\"Track 8\""));
    CHECK(h.disp.lastHasText("\"V 50\""));
    CHECK(!h.disp.lastHasText("\"C5\""));
    // Cursor to track 12: first visible track 4 (0..4 with a mask).
    for (int i = 0; i < 11; ++i) h.tap(btn::Right);
    CHECK_EQ(p.firstTrack, 4);
    // Encoder edits only when the cursor column is in the mask.
    h.tap(btn::Rec);
    h.tap(btn::Note);   // re-targets the mask to the Note column
    CHECK_EQ(p.colMask, uint8_t(1u << 0));
    h.down(btn::Pattern);
    h.tap(btn::Instr);
    h.up(btn::Pattern);
    CHECK_EQ(p.colMask, uint8_t(1u << 1));
    CHECK_EQ(p.col, 0);
    h.enc(1);   // Note column not in the mask: no edit
    CHECK(a.pattern().tracks[11].steps[0].note == kNoteEmpty);
    // Note + Instr: 3+1+3 chars.
    h.down(btn::Pattern);
    h.tap(btn::Note);
    h.tap(btn::Instr);
    h.up(btn::Pattern);
    CHECK_EQ(p.colMask, uint8_t(3));
    h.enc(1);
    CHECK(a.pattern().tracks[11].steps[0].note == 60);
    // Pattern + the same column twice clears the mask.
    h.down(btn::Pattern);
    h.tap(btn::Note);
    h.tap(btn::Note);
    h.up(btn::Pattern);
    CHECK_EQ(p.colMask, 0);
}

TEST(perf_marker_in_top_bar) {
    Harness h;
    App& a = *h.app;
    a.ui.dirty();
    h.run(40);
    CHECK(!h.disp.lastHasText("PERF"));
    static PerfPatternMemory mem;   // the app may already provide one
    a.seq.setPerfPatternMemory(&mem);
    CHECK(a.seq.setTrackPattern(0, 2, true));
    {
        a.seq.setPerformanceMode(true);
        CHECK(pe(h).perfMarker());
        a.ui.dirty();
        h.run(40);
        CHECK(h.disp.lastHasText("PERF"));
    }
}

TEST(column_key_hold_popup_timings) {
    // The harness delivers a press one 10 ms tick late and the update loop
    // runs every >= 20 ms, so the checks leave that much slack.
    Harness h;
    (void)h.app;
    h.down(btn::Note);
    h.run(440);   // < 500 ms
    CHECK(!pe(h).popup().isOpen());
    h.run(100);
    CHECK(pe(h).popup().isOpen());
    h.up(btn::Note);
    CHECK(!pe(h).popup().isOpen());
    h.down(btn::Instr);
    h.run(130);   // < 180 ms
    CHECK(!pe(h).popup().isOpen());
    h.run(80);
    CHECK(pe(h).popup().isOpen());
    h.up(btn::Instr);
    h.down(btn::Fx1);
    h.run(130);
    CHECK(!pe(h).popup().isOpen());
    h.run(80);
    CHECK(pe(h).popup().isOpen());
    h.up(btn::Fx1);
}

// Issue #186: a column key held as a modifier (a pad while it is down, or
// its hold popup) goes back to the column it came from on release; a tap
// alone still moves the cursor to that column.
TEST(column_key_held_as_modifier_returns_to_the_column) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    CHECK_EQ(p.col, 0);
    // Instr held, a pad picks instrument 6: back to the Note column.
    h.down(btn::Instr);
    CHECK_EQ(p.col, 1);
    h.pad(5);
    CHECK_EQ(a.currentInstrument(), 5);
    h.up(btn::Instr);
    CHECK_EQ(p.col, 0);
    // The pads play notes again: no instrument change.
    h.pad(9);
    CHECK_EQ(a.currentInstrument(), 5);
    // Held into its popup: back too.
    h.down(btn::Instr);
    h.run(220);
    CHECK(p.popup().isOpen());
    h.up(btn::Instr);
    CHECK(!p.popup().isOpen());
    CHECK_EQ(p.col, 0);
    // A tap alone moves to the column and stays.
    h.tap(btn::Instr);
    CHECK_EQ(p.col, 1);
    h.tap(btn::Note);
    CHECK_EQ(p.col, 0);
    // Fx1 held with a pad from the Instr column: back to Instr.
    h.tap(btn::Instr);
    h.tap(btn::Rec);
    h.down(btn::Fx1);
    CHECK_EQ(p.col, 2);
    h.pad(3);
    h.up(btn::Fx1);
    CHECK_EQ(p.col, 1);
}

TEST(fill_rekey_wraps_and_note_defaults) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    h.tap(btn::Rec);
    h.tap(btn::F4);
    CHECK(p.fillOpen);
    CHECK_EQ(p.fill[0].from, a.rootNote() + 12);
    CHECK_EQ(p.fill[0].scaleOrFx, a.scale());
    h.tap(btn::F5);   // select From
    for (int i = 0; i < 20; ++i) h.enc(10);
    CHECK_EQ(p.fill[0].from, 127);   // encoder clamps
    h.tap(btn::F5);   // re-press: +1, wraps to the minimum
    CHECK_EQ(p.fill[0].from, 0);
    p.fill[0].where = 5;   // Each: F2 = Step
    h.tap(btn::F2);
    p.fill[0].param[5] = 128;
    h.tap(btn::F2);
    CHECK_EQ(p.fill[0].param[5], 1);
    h.tap(btn::F7);
    CHECK(!p.fillOpen);
}

TEST(focus_blocks_note_entry_and_pattern_right) {
    Harness h;
    App& a = *h.app;
    h.tap(btn::Rec);
    h.down(btn::F6);   // Undo focus
    h.pad(36);
    h.up(btn::F6);
    CHECK(a.pattern().tracks[0].steps[0].note == kNoteEmpty);
    // Pattern focus (spec 16 §A.2): Right/Up = +1, Left/Down = -1 (stopped: at once).
    h.down(btn::F1);
    h.tap(btn::Right);
    CHECK_EQ(a.patternNumber(), 2);
    h.tap(btn::Up);
    CHECK_EQ(a.patternNumber(), 3);
    h.tap(btn::Left);
    CHECK_EQ(a.patternNumber(), 2);
    h.tap(btn::Down);
    CHECK_EQ(a.patternNumber(), 1);
    h.up(btn::F1);
}

TEST(pattern_pads_latch_on_f1_tap) {
    // F1 tapped alone keeps the Pattern focus: the pads pick patterns with
    // one finger, the current pattern's pad blinks. F1 again ends it.
    Harness h;
    App& a = *h.app;
    const uint8_t full = uint8_t(a.cfg.padFull() > 31 ? 255 : a.cfg.padFull() * 255 / 31);
    h.tap(btn::F1);
    CHECK_EQ(pe(h).focus, 0);
    h.pad(4);
    CHECK_EQ(a.patternNumber(), 5);
    h.pad(1);
    CHECK_EQ(a.patternNumber(), 2);
    CHECK_EQ(pe(h).focus, 0);
    int on = 0, off = 0;
    for (int i = 0; i < 40; ++i) {
        h.run(10);
        if (h.leds.level[1] == full) ++on;
        else if (h.leds.level[1] == 0) ++off;
    }
    CHECK(on > 0);
    CHECK(off > 0);
    // Play keeps the pads on patterns; a pad then switches at once, as with
    // F1 held. A Right queue lights its pad full while the current one
    // keeps blinking.
    h.tap(btn::Play);
    CHECK_EQ(pe(h).focus, 0);
    h.audio.pump(4);
    h.pad(6);
    h.audio.pump(1);
    CHECK_EQ(a.patternNumber(), 7);
    CHECK_EQ(a.seq.queuedPattern(), 0);
    h.tap(btn::Right);
    CHECK_EQ(a.seq.queuedPattern(), 8);
    h.run(10);
    CHECK_EQ(h.leds.level[7], full);
    h.tap(btn::Play);
    h.tap(btn::F1);
    CHECK_EQ(pe(h).focus, -1);
    // Held F1 with a pad is the stock hold: released, the focus ends.
    h.down(btn::F1);
    h.pad(2);
    h.up(btn::F1);
    CHECK_EQ(a.patternNumber(), 3);
    CHECK_EQ(pe(h).focus, -1);
    // Another F-key ends the latch.
    h.tap(btn::F1);
    h.tap(btn::F2);
    CHECK_EQ(pe(h).focus, -1);
}

TEST(pattern_latch_ends_through_the_rec_arm_page) {
    // F1 on the rec-arm page arms a track; the latch it ends must not come
    // back, so the next F1 tap latches again at once.
    Harness h;
    h.tap(btn::F1);
    CHECK_EQ(pe(h).focus, 0);
    h.down(btn::Shift);
    h.tap(btn::Rec);
    CHECK(pe(h).recArmPage);
    h.tap(btn::F1);
    h.up(btn::Shift);
    CHECK(!pe(h).recArmPage);
    CHECK_EQ(pe(h).focus, -1);
    h.tap(btn::F1);
    CHECK_EQ(pe(h).focus, 0);
    h.tap(btn::F1);
    CHECK_EQ(pe(h).focus, -1);
}

TEST(pattern_pads_switch_at_once_while_playing) {
    // spec 06 §1.7 / 16 §A.2: Pattern held + pad goes through 0x3d548 like
    // Up/Down, so while playing it changes the pattern at once (the next
    // step plays it) and keeps the step position; only Left/Right queue.
    Harness h;
    App& a = *h.app;
    h.tap(btn::Play);
    CHECK(a.seq.isPlaying());
    h.audio.pump(300);
    const int st = a.seq.step(0);
    CHECK(st > 0);
    h.down(btn::F1);
    h.pad(4);
    h.audio.pump(1);
    CHECK_EQ(a.patternNumber(), 5);
    CHECK_EQ(a.seq.queuedPattern(), 0);
    CHECK(a.seq.isPlaying());
    CHECK(a.seq.step(0) >= st);         // no restart from step 0
    h.pad(1);
    h.audio.pump(1);
    CHECK_EQ(a.patternNumber(), 2);
    h.up(btn::F1);
    CHECK_EQ(a.patternNumber(), 2);
    CHECK_EQ(a.seq.queuedPattern(), 0);
    h.tap(btn::Play);
}

TEST(pattern_up_down_switch_immediately_while_playing) {
    // spec 16 §A.2: Pattern + Up/Down = pattern +1/-1 at once, also while
    // playing (step position kept); Pattern + Left/Right queue.
    Harness h;
    App& a = *h.app;
    h.tap(btn::Play);
    CHECK(a.seq.isPlaying());
    h.audio.pump(300);
    h.down(btn::Pattern);
    h.tap(btn::Up);
    h.audio.pump(1);
    CHECK_EQ(a.patternNumber(), 2);
    CHECK_EQ(a.seq.queuedPattern(), 0);
    h.tap(btn::Up);
    h.tap(btn::Up);     // two presses inside one block both count
    h.audio.pump(1);
    CHECK_EQ(a.patternNumber(), 4);
    const int st = a.seq.step(0);
    h.tap(btn::Down);
    h.audio.pump(1);
    CHECK_EQ(a.patternNumber(), 3);
    CHECK(a.seq.isPlaying());
    CHECK(a.seq.step(0) >= st);         // no restart from step 0
    h.tap(btn::Right);
    h.audio.pump(1);
    CHECK_EQ(a.patternNumber(), 3);     // Right only queues
    CHECK_EQ(a.seq.queuedPattern(), 4);
    h.up(btn::Pattern);
    h.tap(btn::Play);
}

TEST(fx_values_use_engine_ranges) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    h.tap(btn::Rec);
    p.col = 2;
    Step& s = a.pattern().tracks[0].steps[0];
    s.fx[0].type = uint8_t(FxId::Roll);
    s.fx[0].value = 40;
    for (int i = 0; i < 3; ++i) h.enc(10);
    CHECK_EQ(s.fx[0].value, 53);   // 0..53, not tracker-lib 47
    s.fx[0].type = uint8_t(FxId::MidiChord);
    s.fx[0].value = 0;
    h.pad(47);
    CHECK_EQ(s.fx[0].value, 29);   // pad 47 = max (0..29)
    CHECK_EQ(seq::fxMax(uint8_t(FxId::BitDepth)), 16);
}

// ---------------------------------------------------------------------------
// 2.x M1 (docs/M1_PLAN.md §4, 2x-01 §2): tracks 13..16 in the pattern editor.

// The 4-track window scrolls to tracks 13..16 like it reaches 9..12 (first
// shown track 0..12; 0..8 with a column mask); Right at track 16 stops.
TEST(tracks_13_16_window_and_tabs) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    for (int i = 0; i < 20; ++i) h.tap(btn::Right);
    CHECK_EQ(p.track, kTrackCount - 1);
    CHECK_EQ(p.firstTrack, kTrackCount - 4);
    a.ui.dirty();
    h.run(40);
    for (const char* nm : {"\"Midi 13\"", "\"Midi 14\"", "\"Midi 15\"", "\"Midi 16\""}) CHECK(h.disp.lastHasText(nm));
    CHECK(!h.disp.lastHasText("\"Midi 12\""));
    // Back left: the window follows one track at a time, as on 1..12.
    for (int i = 0; i < 4; ++i) h.tap(btn::Left);
    CHECK_EQ(p.track, 11);
    CHECK_EQ(p.firstTrack, 11);
    // Column mask: 8 tracks, first shown track at most 8.
    for (int i = 0; i < 4; ++i) h.tap(btn::Right);
    h.down(btn::Pattern);
    h.tap(btn::Note);
    h.tap(btn::Fx1);
    h.up(btn::Pattern);
    CHECK(p.colMask != 0);
    h.tap(btn::Left);
    h.tap(btn::Right);
    CHECK_EQ(p.firstTrack, kTrackCount - 8);
    a.ui.dirty();
    h.run(40);
    CHECK(h.disp.lastHasText("\"Midi 9\""));
    CHECK(h.disp.lastHasText("\"Midi 16\""));
    // Horizontal arrangement keeps its window (rows = the same tracks).
    h.down(btn::Pattern);
    h.tap(btn::Fx1);
    h.tap(btn::Fx1);
    h.up(btn::Pattern);
    CHECK_EQ(p.colMask, 0);
    a.cfg.arrangement = 2;
    h.tap(btn::Down);   // track + 1 (already the last)
    CHECK_EQ(p.track, kTrackCount - 1);
    CHECK_EQ(p.firstTrack, kTrackCount - 4);
}

// Mute (Shift) and Live-REC arm (Shift + Rec) pages: bank B (cursor on 9..16)
// puts tracks 9..16 on F1..F8, so F5..F8 reach 13..16.
TEST(tracks_13_16_mute_and_arm_pages) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    for (int i = 0; i < 13; ++i) h.tap(btn::Right);
    CHECK_EQ(p.track, 13);
    h.down(btn::Shift);
    h.run(20);
    CHECK_STR(a.ui.bar.label[0].top, "Midi 9");
    CHECK_STR(a.ui.bar.label[4].top, "Midi 13");
    CHECK_STR(a.ui.bar.label[7].top, "Midi 16");
    CHECK(!a.ui.bar.label[7].hidden);
    CHECK_STR(a.ui.bar.label[7].bottom, a.trackMuted(15) ? "Unmute" : "Mute");
    h.tap(btn::Rec);   // arm page
    CHECK(p.recArmPage);
    CHECK(p.armed[12] && p.armed[15]);
    h.tap(btn::F5);
    h.tap(btn::F8);
    CHECK(!p.armed[12]);
    CHECK(!p.armed[15]);
    CHECK(p.armed[13] && p.armed[11]);
    CHECK_STR(a.ui.bar.label[4].bottom, "Unarmed");
    h.up(btn::Shift);
    // Bank A on tracks 1..8.
    for (int i = 0; i < 13; ++i) h.tap(btn::Left);
    h.down(btn::Shift);
    h.run(20);
    CHECK_STR(a.ui.bar.label[0].top, "Track 1");
    h.up(btn::Shift);
}

// Selections, copy / paste, note entry and Fill across 16 tracks; tracks
// 13..16 are stored in the ext-track pool.
TEST(tracks_13_16_selection_copy_paste_entry) {
    Harness h;
    App& a = *h.app;
    PatternScreen& p = pe(h);
    // Shift+Up at step 0 twice: all 16 tracks.
    h.down(btn::Shift);
    h.tap(btn::Up);
    h.tap(btn::Up);
    h.up(btn::Shift);
    SelRect r = p.target();
    CHECK_EQ(r.t0, 0);
    CHECK_EQ(r.t1, kTrackCount - 1);
    // Whole column at track 16, Shift+Right extends to all tracks.
    for (int i = 0; i < 16; ++i) h.tap(btn::Right);
    h.down(btn::Shift);
    h.tap(btn::Up);
    CHECK(p.wholeCol);
    h.tap(btn::Right);
    h.up(btn::Shift);
    CHECK(p.allTracks);
    // Note entry on track 13 (edit mode).
    h.tap(btn::Left);   // collapses, cursor to track 15
    for (int i = 0; i < 2; ++i) h.tap(btn::Left);
    CHECK_EQ(p.track, 12);
    h.tap(btn::Rec);
    CHECK(p.edit());
    a.setCurrentInstrument(kFirstMidiInstrument + 12);   // MIDI 13 = "M13"
    a.cfg.midiOut = 3;   // USB + jack
    const int n0 = h.midi.sent.size();
    h.pad(10);
    CHECK(int(h.midi.sent.size()) > n0);   // audition on track 13 (MIDI out)
    const Step& e = a.pattern().tracks[12].steps[0];
    CHECK(e.note >= 0);
    CHECK_EQ(int(e.instrument), kFirstMidiInstrument + 12);
    const int num = a.patternNumber();
    const Track* st = a.findStoredTrack(num, 12);
    CHECK(st != nullptr);
    if (st) CHECK_EQ(int(st->steps[0].note), int(e.note));
    a.ui.dirty();
    h.run(40);
    CHECK(h.disp.lastHasText("\"M13\""));
    // Copy tracks 13..14, step 0 and paste at track 15: the paste clamps at
    // track 16.
    p.step = 0;
    h.down(btn::Shift);
    h.tap(btn::Right);
    h.up(btn::Shift);
    r = p.target();
    CHECK_EQ(r.t0, 12);
    CHECK_EQ(r.t1, 13);
    h.tap(btn::Copy);
    CHECK(a.clipboardValid());
    h.tap(btn::Right);   // collapse, cursor to track 15
    CHECK_EQ(p.track, 14);
    p.step = 0;
    h.down(btn::Shift);
    h.tap(btn::Copy);    // paste
    h.up(btn::Shift);
    CHECK_EQ(int(a.pattern().tracks[14].steps[0].note), int(e.note));
    CHECK(a.pattern().tracks[15].steps[0].note == kNoteEmpty);
    CHECK(a.findStoredTrack(num, 14) != nullptr);
    // Fill over all 16 tracks (constant note).
    pops::FillParams f;
    f.where = 1;   // empty steps
    f.from = f.to = 62;
    SelRect all;
    all.s0 = 0;
    all.s1 = 3;
    all.t0 = 0;
    all.t1 = kTrackCount - 1;
    pops::fill(a.pattern(), all, 0, f, 0, uint8_t(kFirstMidiInstrument), nullptr, nullptr);
    for (int t = 0; t < kTrackCount; ++t) CHECK_EQ(int(a.pattern().tracks[t].steps[3].note), 62);
    // Pattern copy / paste carries all 16 tracks.
    a.patternEdited();
    p.page = 1;
    h.tap(btn::F6);     // Copy pattern
    a.pattern().tracks[15].steps[3].note = kNoteEmpty;
    h.tap(btn::F7);     // Paste pattern
    CHECK_EQ(int(a.pattern().tracks[15].steps[3].note), 62);
}

TEST(slide_description_says_16_is_a_semitone) {
    // Manual p.178-179 "A value of 16 will slide 1 Semitone" (MANUAL_AUDIT #22).
    CHECK(std::strstr(fxDescription(uint8_t(FxId::SlideUp)), "16 = 1 semitone") != nullptr);
    CHECK(std::strstr(fxDescription(uint8_t(FxId::SlideDown)), "16 = 1 semitone") != nullptr);
}

TEST(fx_help_ends_with_the_range) {
    // MANUAL_AUDIT_2026-10-23 #23 (manual p.142 / spec 16 §B.4: the FX
    // description window ends with the value range).
    const char* p = fxHelpText(uint8_t(FxId::Panning));
    CHECK(std::strstr(p, "From -50 to 50") != nullptr);
    CHECK(std::strstr(fxHelpText(uint8_t(FxId::BitDepth)), "From 4 to 16") != nullptr);
    CHECK(std::strstr(fxHelpText(uint8_t(FxId::None)), "From") == nullptr);   // no range
}

// Copy with the cursor on one FX column and Paste with it on the other: only the
// FX crosses over (the note, the instrument and the source column stay). The same
// column, and a copy from any other column, paste as always.
namespace {
struct FxPaste {
    Harness h;
    App& a;
    PatternScreen& p;
    FxPaste() : a(*h.app), p(pe(h)) {
        h.tap(btn::Rec);
        Step& s = cell(0, 0);
        s.note = 60;
        s.instrument = 3;
        s.fx[0] = StepFx{18, 40};
        s.fx[1] = StepFx{};
    }
    Step& cell(int t, int st) { return a.pattern().tracks[t].steps[st]; }
    void paste() {
        h.down(btn::Shift);
        h.tap(btn::Copy);
        h.up(btn::Shift);
    }
    bool same(const StepFx& x, int type, int value) { return x.type == type && x.value == value; }
};
}  // namespace

TEST(fx_copy_paste_fx1_to_fx2_on_the_same_step) {
    FxPaste f;
    f.h.tap(btn::Fx1);
    f.h.tap(btn::Copy);
    f.h.tap(btn::Fx2);
    f.paste();
    CHECK(f.same(f.cell(0, 0).fx[1], 18, 40));
    CHECK(f.same(f.cell(0, 0).fx[0], 18, 40));
    CHECK_EQ(int(f.cell(0, 0).note), 60);
    CHECK_EQ(int(f.cell(0, 0).instrument), 3);
    // Undo takes it back.
    CHECK(f.a.undoEdit());
    CHECK(f.same(f.cell(0, 0).fx[1], 0, 0));
}

TEST(fx_copy_paste_fx2_to_fx1_and_with_the_key_held) {
    {
        FxPaste f;
        f.cell(0, 0).fx[1] = StepFx{5, 9};
        f.h.tap(btn::Fx2);
        f.h.tap(btn::Copy);
        f.h.tap(btn::Fx1);
        f.paste();
        CHECK(f.same(f.cell(0, 0).fx[0], 5, 9));
        CHECK(f.same(f.cell(0, 0).fx[1], 5, 9));
    }
    {   // The target column's key held through the paste: the same.
        FxPaste f;
        f.h.tap(btn::Fx1);
        f.h.tap(btn::Copy);
        f.h.down(btn::Fx2);
        f.paste();
        f.h.up(btn::Fx2);
        CHECK(f.same(f.cell(0, 0).fx[1], 18, 40));
    }
}

TEST(fx_copy_paste_to_another_step_and_track_leaves_the_rest) {
    FxPaste f;
    f.cell(2, 5).note = 72;
    f.cell(2, 5).fx[0] = StepFx{7, 7};
    f.cell(2, 5).fx[1] = StepFx{9, 9};
    f.h.tap(btn::Fx1);
    f.h.tap(btn::Copy);
    f.p.track = 2;
    f.p.step = 5;
    f.h.tap(btn::Fx2);
    f.paste();
    CHECK(f.same(f.cell(2, 5).fx[1], 18, 40));
    CHECK(f.same(f.cell(2, 5).fx[0], 7, 7));
    CHECK_EQ(int(f.cell(2, 5).note), 72);
    // An empty source column clears the target: a paste overwrites.
    FxPaste g;
    g.cell(1, 1).fx[0] = StepFx{4, 4};
    g.h.tap(btn::Fx2);
    g.h.tap(btn::Copy);     // step 0's FX 2 is empty
    g.p.track = 1;
    g.p.step = 1;
    g.h.tap(btn::Fx1);
    g.paste();
    CHECK(g.same(g.cell(1, 1).fx[0], 0, 0));
}

TEST(fx_copy_paste_a_selection_across) {
    FxPaste f;
    for (int s = 0; s < 3; ++s) f.cell(0, s).fx[0] = StepFx{uint8_t(10 + s), uint8_t(20 + s)};
    f.cell(0, 3).fx[1] = StepFx{6, 6};
    f.h.tap(btn::Fx1);
    f.h.down(btn::Shift);
    f.h.tap(btn::Down);
    f.h.tap(btn::Down);
    f.h.up(btn::Shift);
    f.h.tap(btn::Copy);
    f.h.tap(btn::Left);    // collapse the selection
    f.p.step = 0;
    f.h.tap(btn::Fx2);
    f.paste();
    for (int s = 0; s < 3; ++s) CHECK(f.same(f.cell(0, s).fx[1], 10 + s, 20 + s));
    CHECK(f.same(f.cell(0, 3).fx[1], 6, 6));   // past the selection: untouched
}

TEST(fx_copy_paste_same_column_and_other_columns_as_before) {
    {   // The same column: the whole step.
        FxPaste f;
        f.h.tap(btn::Fx1);
        f.h.tap(btn::Copy);
        f.p.step = 4;
        f.paste();
        CHECK_EQ(int(f.cell(0, 4).note), 60);
        CHECK(f.same(f.cell(0, 4).fx[0], 18, 40));
    }
    {   // From the Note column: the whole step, on an FX column too.
        FxPaste f;
        f.h.tap(btn::Note);
        f.h.tap(btn::Copy);
        f.p.step = 4;
        f.h.tap(btn::Fx2);
        f.paste();
        CHECK_EQ(int(f.cell(0, 4).note), 60);
        CHECK(f.same(f.cell(0, 4).fx[0], 18, 40));
        CHECK(f.same(f.cell(0, 4).fx[1], 0, 0));
    }
    {   // To the Note column from an FX column: the whole step.
        FxPaste f;
        f.h.tap(btn::Fx1);
        f.h.tap(btn::Copy);
        f.p.step = 4;
        f.h.tap(btn::Note);
        f.paste();
        CHECK_EQ(int(f.cell(0, 4).note), 60);
    }
}

TEST(fx_copy_paste_the_column_is_forgotten_by_copy_pattern) {
    // Copy pattern (a menu copy, no cursor column) after an FX copy.
    FxPaste f;
    f.h.tap(btn::Fx1);
    f.h.tap(btn::Copy);
    SelRect all;
    all.s0 = 0;
    all.s1 = 15;
    all.t0 = 0;
    all.t1 = kTrackCount - 1;
    f.a.copyToClipboard(all);
    f.h.tap(btn::Fx2);
    f.p.step = 4;
    f.paste();
    CHECK_EQ(int(f.cell(0, 4).note), 60);   // the whole step
}

TEST(stop_clears_the_queued_pattern_on_f1) {
    Harness h;
    App& a = *h.app;
    pe(h);
    const int num = a.patternNumber();
    char cur[8];
    std::snprintf(cur, sizeof(cur), "%d", num);
    h.tap(btn::Play);
    h.audio.pump(4);
    h.down(btn::F1);
    h.tap(btn::Right);
    h.up(btn::F1);
    CHECK(a.seq.isPlaying());
    CHECK(a.seq.queuedPattern() != 0);
    h.tap(btn::Play);           // stop
    CHECK(!a.seq.isPlaying());
    CHECK_EQ(a.seq.queuedPattern(), 0);
    for (int k = 0; k < 8; ++k) h.run(100);   // past several 200 ms blinks
    CHECK_STR(a.ui.bar.label[0].bottom, cur);
    CHECK_EQ(a.patternNumber(), num);
    CHECK(!a.ui.bar.label[0].highlight);
}

// Issue #214: with the sequencer stopped and edit mode on, a pad in the
// Instr column writes the instrument and auditions it at note 60, as stock
// 1.9.2 does (and as it already did while playing or with edit mode off).
TEST(instr_column_pad_auditions_in_edit_mode_when_stopped) {
    Harness h;
    App& a = *h.app;
    std::vector<int16_t> s(20000);
    for (size_t i = 0; i < s.size(); ++i) s[i] = int16_t((i % 100) * 300 - 15000);
    std::vector<uint8_t> wav(s.size() * 2 + 64);
    wav.resize(wavEncode(s.data(), uint32_t(s.size()), 1, wav.data(), wav.size()));
    h.fs.files["tone.wav"] = wav;
    CHECK(a.importSample("tone.wav", 2));
    PatternScreen& p = pe(h);
    a.setStepJump(1);
    h.tap(btn::Rec);
    CHECK(a.editMode);
    CHECK(!a.seq.isPlaying());
    h.tap(btn::Instr);
    CHECK_EQ(p.col, 1);
    h.push(InputEvent::kPadDown, 2);
    CHECK_EQ(int(a.pattern().tracks[0].steps[0].instrument), 2);
    CHECK_EQ(a.currentInstrument(), 2);
    CHECK(a.auditionTrack(2) >= 0);
    h.push(InputEvent::kPadUp, 2);
    CHECK(a.auditionTrack(2) < 0);
}
