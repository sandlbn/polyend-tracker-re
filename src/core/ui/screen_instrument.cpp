// Instrument parameters (spec 05 §2.7 and appendix C): Parameters 1/2,
// Effects, Automation 2/2, MIDI Mapping and MIDI instrument pages.
// Sample-instrument values go through app/instrument_edit (shared with the
// MIDI CC map, appendix C §8).
#include <cmath>
#include <cstdio>
#include <cstring>

#include "app/app.h"
#include "app/instrument_edit.h"
#include "app/midi_cc.h"
#include "app/midi_cc_template.h"
#include "formats/bytes.h"
#include "ui/screens.h"
#include "sdram_bss.h"

namespace ot {

// Bar glyphs (wave.cpp).
void barSelector(Gfx& g, const Theme& th, int i, const char* title, int d);

namespace {
int clampi(int v, int lo, int hi) { return v < lo ? lo : (v > hi ? hi : v); }

// Step a type=range slot 1:1 per jog click when its span is narrower than
// 127 (e.g. BankMSB 0..25). Converts the live 0..127 value to its discrete
// step, adds `d`, clamps to [0, span], and converts back to 0..127 so that
// scaleCcSlotValue(s, val) advances by exactly one displayed integer per click.
// span == 127 (min=0, max=127) is left unchanged (±1 per click across 0..127).
uint8_t stepCcRange(const CcSlot& s, uint8_t val, int d) {
    const int span = int(s.max) - int(s.min);
    if (span <= 0 || span >= 127) return uint8_t(clampi(int(val) + d, 0, 127));
    const int cur = int(scaleCcSlotValue(s, val)) - int(s.min);
    const int next = clampi(cur + d, 0, span);
    return uint8_t((next * 127 + span / 2) / span);
}

// Stock value labels (docs/STRINGS_DIFF_1.9.3.md §2).
const char* kFilterNames[4] = {"Disabled", "Low-pass", "High-pass", "Band-pass"};
const char* kDestNames[6] = {"Volume", "Panning", "Cutoff", "Wavetable Position", "Granular Position", "Finetune"};
const char* kTypeNames[3] = {"Off", "Envelope", "LFO"};
const char* kShapeNames[5] = {"Rev saw", "Saw", "Triangle", "Square", "Random"};
// "128 steps" ... "1/64 step" (stock table 0xa69cc); plural above one step
// is assumed for the entries between the two listed ends (README).
const char* kSpeedNames[29] = {"128 steps", "96 steps", "64 steps", "48 steps", "32 steps", "24 steps",
                               "16 steps",  "12 steps", "8 steps",  "6 steps",  "4 steps",  "3 steps",
                               "2 steps",   "3/2 steps", "1 step",  "3/4 step", "1/2 step", "3/8 step",
                               "1/3 step",  "1/4 step", "3/16 step", "1/6 step", "1/8 step", "1/12 step",
                               "1/16 step", "1/24 step", "1/32 step", "1/48 step", "1/64 step"};

// Column -> parameter for the sample-instrument pages (appendix C §4-§6).
const InstrParam kParamCols[7] = {InstrParam::Volume,     InstrParam::Panning, InstrParam::Tune,
                                  InstrParam::Finetune,   InstrParam::FilterType, InstrParam::Cutoff,
                                  InstrParam::Resonance};
const InstrParam kFxCols[4] = {InstrParam::Overdrive, InstrParam::BitDepth, InstrParam::ReverbSend,
                               InstrParam::DelaySend};
// Automation columns 1..6 for an envelope; an LFO uses columns 1..4.
const InstrParam kEnvCols[7] = {InstrParam::AutoType,    InstrParam::AutoType,    InstrParam::AutoAttackShape,
                                InstrParam::AutoDecaySpeed, InstrParam::AutoSustain, InstrParam::AutoRelease,
                                InstrParam::AutoAmount};
const InstrParam kLfoCols[5] = {InstrParam::AutoType, InstrParam::AutoType, InstrParam::AutoAttackShape,
                                InstrParam::AutoDecaySpeed, InstrParam::AutoAmount};

constexpr int kMapRows = 11;          // visible list rows (335 px / ~30 px)
constexpr int kMapRowH = 30;

void instrItem(void* ctx, int i, char* out, int cap) { instrumentChooserItem(ctx, i, out, cap); }

// Stock column layout (snap 011 / 042, VISUAL_DIFF §3.10, §8.26): 8 column
// panels, white 76-px value bars, value 0 = the 1.5-px line at the bottom
// (one fill row), bipolar parameters as a line around the centre, list
// columns (Filter Type, automation Destination / Type / LFO Shape / Speed)
// as lists with a white row frame, the selected column in a red frame.
constexpr float kMinBar = 1.0f / float(wg::kPanelH - 25);

void listItem(void* ctx, int i, char* out, int cap) {
    std::snprintf(out, size_t(cap), "%s", static_cast<const char* const*>(ctx)[i]);
}

void barColumn(Gfx& g, const Theme& th, int col, float frac, bool bipolar, bool enabled) {
    wg::ValueBarStyle st;
    st.bipolar = bipolar;
    if (!enabled) st.fill = th.slot(slot::kBottomLabelOff);
    float v = bipolar ? frac * 2.0f - 1.0f : (frac < kMinBar ? kMinBar : frac);
    wg::valueBar(g, th, wg::columnX(col), wg::kPanelY, wg::columnW(), wg::kPanelH, v, st);
}

// "More" label with page dots (stock 011: title at the two-line title row,
// 7-px dots 13 px apart from cx - 6, the other page in the label background
// colour). Local stand-in for wg::pageDots, which spaces them 14 px and uses
// slot kBottomLabel + 17.
void moreLabel(Gfx& g, const Theme& th, int i, const char* title, int pages, int page) {
    const int cx = wg::labelCentre(i);
    g.text(cx, wg::kLabelY1, kFont3, th.slot(slot::kBottomLabel), title, IDisplay::kOptCenter);
    const int x0 = cx - 6 - (pages - 2) * 13 / 2;
    for (int p = 0; p < pages; ++p)
        wg::dot(g, x0 + 13 * p, wg::kDotY, 3.0f, th.slot(p == page ? slot::kBottomLabel : slot::kBottomLabel + 1));
}

void listColumn(Gfx& g, const Theme& th, int col, int span, const char* const* items, int count, int sel) {
    wg::ListView v;
    v.x = wg::columnX(col);
    v.w = wg::columnW(span);
    v.count = count;
    v.sel = sel;
    v.top = wg::listFollow(sel, count, wg::listVisibleRows(v.h), 0);
    v.selStyle = wg::ListSel::kWhite;
    v.item = listItem;
    v.ctx = const_cast<const char**>(items);
    wg::list(g, th, v);
}

// MIDI instrument CC A-F: 131-item lists of CC names (spec 19 §4, manual
// p.256-261; MANUAL_AUDIT_2026-10-23 #6).
void ccItem(void*, int i, char* out, int cap) { midicc::ccValueName(i, out, cap); }

// Labelled template slots in slot order: the entries of Page 1's CC lists.

struct SlotList {
    uint8_t idx[kCcTemplateMaxSlots + 1] = {};
    int n = 0;
    // Position of `slot` in the list, 0 when it is not listed.
    int posOf(uint8_t slot) const {
        for (int i = 0; i < n; ++i)
            if (idx[i] == slot) return i;
        return 0;
    }
};
SlotList labelledSlots() {
    SlotList l;
    for (int i = 0; i < kCcTemplateMaxSlots; ++i)
        if (ccSlotLabel(gCcTemplate, uint8_t(i))) l.idx[l.n++] = uint8_t(i);
    l.idx[l.n++] = kTemplateProgramSlot;   // Program Change always last
    return l;
}

// The 16 fixed preset slots of a template (Patches/MIDI/<stem>/<name>.ccpre);
// bit n of presetMask_ is slot n.
constexpr int kPresetSlots = 16;
constexpr int kMaxTemplateList = 64;
OT_SDRAM_BSS char templateNames_[kMaxTemplateList][kCcStemCap];
constexpr const char* kPresetNames[kPresetSlots] = {
    "INIT", "preset_02", "preset_03", "preset_04", "preset_05", "preset_06", "preset_07", "preset_08",
    "preset_09", "preset_10", "preset_11", "preset_12", "preset_13", "preset_14", "preset_15", "preset_16",
};

// Forward declaration: page2RowAt is defined below but called by page2RowCount.
int page2RowAt(uint8_t group, int r, int* outCount = nullptr);

// Number of rows in Page 2's right pane for the given group tile.
int page2RowCount(uint8_t group) {
    int n = 0;
    page2RowAt(group, -1, &n);
    return n;
}

// Slot index (>= 0) or kRowNone for row `r` of Page 2's right pane.
int page2RowAt(uint8_t group, int r, int* outCount) {
    int seen = 0, found = -1;
    for (int i = 0; i < kCcTemplateMaxSlots; ++i) {
        const CcSlot& s = gCcTemplate.slots[i];
        if (!s.valid || s.group != group) continue;
        if (seen == r) found = i;
        ++seen;
    }
    if (outCount) *outCount = seen;
    return found;
}

// "Label: value" text of a Page 2 row.
void page2RowText(int row, char* out, size_t cap) {
    if (row >= 0) {
        const CcSlot& s = gCcTemplate.slots[row];
        const uint8_t v = gCcTemplate.values[row];
        const char* lab = s.label[0] ? s.label : "?";
        switch (ccSlotControlType(gCcTemplate, row)) {
            case CcControlType::Toggle:
                std::snprintf(out, cap, "%s: %s", lab, v >= 64 ? "On" : "Off");
                break;
            case CcControlType::Enum: {
                const int idx = ccSlotValueToIndex(gCcTemplate, row, v);
                char opt[24];
                if (ccSlotOptionLabel(gCcTemplate, row, idx, opt, sizeof(opt)) && opt[0])
                    std::snprintf(out, cap, "%s: %s %d/%d", lab, opt, idx + 1, ccSlotOptionCount(gCcTemplate, row));
                else
                    std::snprintf(out, cap, "%s: %d/%d", lab, idx + 1, ccSlotOptionCount(gCcTemplate, row));
                break;
            }
            default:
                std::snprintf(out, cap, "%s: %d", lab, int(scaleCcSlotValue(s, v)));
                break;
        }
    } else {
        out[0] = '\0';
    }
}

// 0..1 level of a Page 2 row for the right-edge meter.
float page2RowFrac(int row) {
    return row >= 0 ? float(gCcTemplate.values[row]) / 127.0f : 0.0f;
}

void ccListColumn(Gfx& g, const Theme& th, int col, int sel) {
    wg::ListView v;
    v.x = wg::columnX(col);
    v.w = wg::columnW(1);
    v.count = midicc::kCcValueCount;
    v.sel = sel;
    v.top = wg::listFollow(sel, v.count, wg::listVisibleRows(v.h), 0);
    v.selStyle = wg::ListSel::kWhite;
    v.item = ccItem;
    wg::list(g, th, v);
}

int firstRow(int sel, int count) {
    int f = sel - kMapRows / 2;
    if (f > count - kMapRows) f = count - kMapRows;
    return f < 0 ? 0 : f;
}
}  // namespace

void InstrumentScreen::start(int opt) {
    const uint8_t ci = app_.currentInstrument();
    // Appendix C §1: MIDI instruments force mode 3; re-entry keeps only
    // modes 0/1 (MIDI Mapping is entered from the Effects page).
    if (isMidiInstrument(ci)) mode = 3;
    else if (opt == 2) mode = 1;
    else if (mode == 3 || mode == 2) mode = 0;
    effects = false;
    ensureMidiChannelUiSynced();
    midiTemplatePage_ = false;
    midiPane_ = MidiPane::Templates;
    column = clampi(column, 0, columns() - 1);
    if (!isMidiInstrument(ci)) col0Presets_ = false;
    // Appendix C §6 entry fix-up: destination Off -> column <= 1.
    if (mode == 1 && ci < kSampleInstrumentCount && iedit::autoType(app_.instruments[ci], dest) == 0 && column > 1)
        column = 1;
    refreshBar();
}

bool InstrumentScreen::selectable(int c) const {
    // Appendix C §3: mode 1 columns > 1 unselectable while the type is Off,
    // > 4 while it is an LFO; mode 0 Cutoff/Resonance only with a filter.
    const uint8_t ci = app_.currentInstrument();
    if (c < 0 || c >= columns()) return false;
    if (ci >= kSampleInstrumentCount) return true;
    const Instrument& in = app_.instruments[ci];
    if (mode == 1) {
        const int t = iedit::autoType(in, dest);
        return t == 0 ? c <= 1 : (t == 2 ? c <= 4 : true);
    }
    if (mode == 0 && !effects && c >= 5) return in.filterEnabled != 0;
    return true;
}

int InstrumentScreen::columns() const {
    if (mode == 3) return 8;
    if (mode == 2) return 2;
    if (mode == 1) return 7;
    return effects ? 4 : 7;
}

void InstrumentScreen::valueText(int c, char* out, int cap, float* frac, bool* bipolar) const {
    *bipolar = false;
    *frac = 0;
    const uint8_t ci = app_.currentInstrument();
    if (mode == 3) {
        MidiInstrument m = app_.project.midiInstrument(ci - kFirstMidiInstrument);
        // Appendix C §7: col0 Velocity (rec+0), col1 Offset (rec+7 = the
        // sequencer's note-delay byte, spec 13 §I.1), col2..7 CC A..F.
        if (c == 0) {
            std::snprintf(out, size_t(cap), "%d", m.velocity);
            *frac = float(m.velocity) / 127.0f;
        } else if (c == 1) {
            const int o = m.extra[0] > 100 ? 100 : m.extra[0];
            std::snprintf(out, size_t(cap), "%d", o);
            *frac = float(o) / 100.0f;
        } else {
            const int slotIdx = c - 2;   // 0..5 for CC A..F
            if (app_.hasCcTemplate()) {
                if (m.cc[slotIdx] == kTemplateProgramSlot) {
                    // Program Change: display "Program" and set fraction from MIDI channel program
                    uint8_t prog = app_.midiChProgram(uint8_t(ci - kFirstMidiInstrument));
                    copyStr(out, size_t(cap), "Program");
                    *frac = prog == 0xFF ? 0.0f : float(prog) / 127.0f;
                } else {
                    const int tslot = ccFieldSlot(gCcTemplate, m.cc[slotIdx], uint8_t(slotIdx));
                    copyStr(out, size_t(cap), tslot >= 0 ? ccSlotLabel(gCcTemplate, uint8_t(tslot)) : "---");
                    // The live template value, not MidiInstrument::extra.
                    *frac = tslot >= 0 ? float(gCcTemplate.values[tslot]) / 127.0f : 0.0f;
                }
            } else {
                const int v = m.cc[slotIdx] > 130 ? 130 : m.cc[slotIdx];
                // Appendix C §7 list 0xa6750: CC number + role name, PC, AT.
                midicc::ccValueName(m.cc[slotIdx], out, cap);
                *frac = float(v) / 130.0f;
            }
        }
        return;
    }
    const Instrument& in = app_.instruments[ci < kSampleInstrumentCount ? ci : 0];
    if (mode == 1) {
        const Envelope& e = in.env[dest];
        const Lfo& l = in.lfo[dest];
        const int type = e.enabled ? (e.loop ? 2 : 1) : 0;
        switch (c) {
            case 0: std::snprintf(out, size_t(cap), "%s", kDestNames[dest]); *frac = float(dest) / 5.0f; return;
            case 1: std::snprintf(out, size_t(cap), "%s", kTypeNames[type]); *frac = float(type) / 2.0f; return;
            default: break;
        }
        if (type == 2) {
            if (c == 2) { std::snprintf(out, size_t(cap), "%s", kShapeNames[l.shape % 5]); *frac = float(l.shape) / 4.0f; }
            else if (c == 3) {
                const int idx = dest == 0 ? l.speed + 5 : l.speed;
                std::snprintf(out, size_t(cap), "%s", kSpeedNames[clampi(idx, 0, 28)]);
                *frac = float(l.speed) / (dest == 0 ? 23.0f : 28.0f);
            } else if (c == 4) { std::snprintf(out, size_t(cap), "%.0f", double(l.amount * 100)); *frac = l.amount; }
            else out[0] = 0;
            return;
        }
        if (type == 0) {
            out[0] = 0;
            return;
        }
        int ms = 0;
        switch (c) {
            case 2: ms = e.attackMs; break;
            case 3: ms = e.decayMs; break;
            case 5: ms = e.releaseMs; break;
            case 4: std::snprintf(out, size_t(cap), "%.0f", double(e.sustain * 100)); *frac = e.sustain; return;
            case 6: std::snprintf(out, size_t(cap), "%.0f", double(e.amount * 100)); *frac = e.amount; return;
        }
        std::snprintf(out, size_t(cap), "%.3fs", double(ms) / 1000.0);
        *frac = ms <= 1000 ? float(ms) * 0.5f / 1000.0f : 0.5f + float(ms - 1000) * 0.5f / 9000.0f;
        return;
    }
    if (effects) {
        switch (c) {
            case 0: std::snprintf(out, size_t(cap), "%d", in.overdrive); *frac = in.overdrive / 100.0f; break;
            case 1: std::snprintf(out, size_t(cap), "%d", in.bitDepth); *frac = (in.bitDepth - 4) / 12.0f; break;
            case 2:
            case 3: {
                const int v = c == 2 ? in.reverbSend : in.delaySend;
                if (v == 0) std::snprintf(out, size_t(cap), "-inf dB");
                else std::snprintf(out, size_t(cap), "%.2f dB", double((v - 100) * 0.4f));
                *frac = v / 100.0f;
                break;
            }
        }
        return;
    }
    switch (c) {
        case 0:
            if (in.volume == 0) std::snprintf(out, size_t(cap), "-inf dB");
            else std::snprintf(out, size_t(cap), "%.2f dB", double((in.volume - 50) * 0.48f));
            *frac = in.volume / 100.0f;
            break;
        case 1:
            std::snprintf(out, size_t(cap), "%d", in.panning - 50);
            *frac = in.panning / 100.0f;
            *bipolar = true;
            break;
        case 2:
            std::snprintf(out, size_t(cap), "%d", in.tune);
            *frac = 0.5f + in.tune / 48.0f;
            *bipolar = true;
            break;
        case 3:
            std::snprintf(out, size_t(cap), "%d", in.finetune);
            *frac = 0.5f + in.finetune / 200.0f;
            *bipolar = true;
            break;
        case 4: {
            const int ft = in.filterEnabled ? in.filterType + 1 : 0;
            std::snprintf(out, size_t(cap), "%s", kFilterNames[clampi(ft, 0, 3)]);
            *frac = ft / 3.0f;
            break;
        }
        case 5:
            std::snprintf(out, size_t(cap), "%d", int(std::lround(in.cutoff * 100)));
            *frac = in.cutoff;
            break;
        case 6:
            std::snprintf(out, size_t(cap), "%d", int(std::lround(in.resonance / 4.3f * 100)));
            *frac = in.resonance / 4.3f;
            break;
    }
}

static InstrParam paramFor(int mode, bool effects, int c, int type) {
    if (mode == 1) return type == 2 ? kLfoCols[c < 5 ? c : 4] : kEnvCols[c < 7 ? c : 6];
    if (effects) return kFxCols[c < 4 ? c : 3];
    return kParamCols[c < 7 ? c : 6];
}

void InstrumentScreen::edit(int c, int d, bool tap) {
    App& a = app_;
    const uint8_t ci = a.currentInstrument();
    if (mode == 2) return;
    if (mode == 3) {
        const int idx = ci - kFirstMidiInstrument;
        MidiInstrument m = a.project.midiInstrument(idx);
        if (c == 0) {
            m.velocity = uint8_t(clampi(m.velocity + d, 0, 127));
        } else if (c == 1) {
            m.extra[0] = uint8_t(clampi(clampi(m.extra[0], 0, 100) + d, 0, 100));
        } else if (a.hasCcTemplate()) {
            // Sweep the live value of the template slot this field addresses
            // (the values live in gCcTemplate, not in the project).
            if (m.cc[c - 2] == kTemplateProgramSlot) {
                // Program Change: step the program number
                a.stepProgram(d > 0 ? 1 : -1);
                return;
            }
            const int tslot = ccFieldSlot(gCcTemplate, m.cc[c - 2], uint8_t(c - 2));
            if (tslot >= 0) {
                uint8_t& live = gCcTemplate.values[tslot];
                live = stepCcRange(gCcTemplate.slots[tslot], live, d);
                a.sendCcSlot(uint8_t(tslot), live);
            }
            return;
        } else {
            // Stock mode: m.cc[c-2] holds the CC number (0..130).
            m.cc[c - 2] = uint8_t(clampi(clampi(m.cc[c - 2], 0, 130) + clampi(d, -10, 10), 0, 130));
        }
        a.project.setMidiInstrument(idx, m);
        a.markProjectDirty();
        return;
    }
    if (ci >= kSampleInstrumentCount) return;
    Instrument& in = a.instruments[ci];
    bool changed = false;
    if (mode == 1) {
        if (c == 0) {
            dest = clampi(dest + clampi(d, -3, 3), 0, 5);   // setter 0x2e168 clamps 0..5
            return;
        }
        const InstrParam p = paramFor(1, false, c, iedit::autoType(in, dest));
        if (p == InstrParam::AutoDecaySpeed && iedit::autoType(in, dest) == 2) d = clampi(d, -5, 5);
        // Type / LFO shape / LFO speed are lists: a tap wraps.
        changed = iedit::step(in, p, dest, d, tap);
    } else {
        const InstrParam p = paramFor(0, effects, c, 0);
        if (p == InstrParam::Tune && (d == 10 || d == -10)) d = d > 0 ? 12 : -12;   // appendix C col2
        changed = iedit::step(in, p, 0, d, tap && p == InstrParam::FilterType);
    }
    if (changed) a.markInstrumentDirty(ci);
}

void InstrumentScreen::reset(int c) {
    App& a = app_;
    const uint8_t ci = a.currentInstrument();
    if (mode == 2) return;
    if (mode == 3) {
        const int idx = ci - kFirstMidiInstrument;
        MidiInstrument m = a.project.midiInstrument(idx), def;
        if (c == 0) m.velocity = def.velocity;           // reset 127
        else if (c == 1) m.extra[0] = 0;                  // Offset reset 0
        else if (a.hasCcTemplate()) {
            // Back to the slot's default value, sent to the synth.
            const int tslot = ccFieldSlot(gCcTemplate, m.cc[c - 2], uint8_t(c - 2));
            if (tslot >= 0) {
                gCcTemplate.values[tslot] = gCcTemplate.slots[tslot].defaultVal;
                a.sendCcSlot(uint8_t(tslot), gCcTemplate.values[tslot]);
            }
            return;
        } else {
            m.cc[c - 2] = def.cc[c - 2];
        }
        a.project.setMidiInstrument(idx, m);
        a.markProjectDirty();
        return;
    }
    if (ci >= kSampleInstrumentCount) return;
    Instrument& in = a.instruments[ci];
    if (mode == 1) {
        // Appendix C §6: copy the single field of the selected destination
        // from the default image.
        if (c >= 1) {
            const InstrParam p = paramFor(1, false, c, iedit::autoType(in, dest));
            iedit::set(in, p, dest, iedit::defaultValue(p, dest));
        }
    } else {
        const InstrParam p = paramFor(0, effects, c, 0);
        if (p == InstrParam::FilterType) {
            in.filterEnabled = 0;
            in.filterType = 0;
        } else if (p == InstrParam::Cutoff) {
            in.cutoff = 1.0f;
        } else if (p == InstrParam::Resonance) {
            in.resonance = 0;
        } else {
            iedit::set(in, p, 0, iedit::defaultValue(p));
        }
    }
    a.markInstrumentDirty(ci);
}

void InstrumentScreen::refreshBar() {
    App& a = app_;
    BottomBar& b = ui_.bar;
    b.clear();
    char v[24];
    float fr;
    bool bi;
    static const char* kP[7] = {"Volume", "Panning", "Tune", "Finetune", "Filter Type", "Cutoff", "Resonance"};
    static const char* kE[4] = {"Overdrive", "Bit depth", "Reverb", "Delay"};
    static const char* kEnv[7] = {"Destination", "Type", "Attack", "Decay", "Sustain", "Release", "Amount"};
    static const char* kLfo[7] = {"Destination", "Type", "Shape", "Speed", "Amount", "", ""};
    static const char* kMidi[8] = {"Velocity", "Offset", "CC A", "CC B", "CC C", "CC D", "CC E", "CC F"};
    if (mode == 2) {
        // Appendix C §8 bottom labels.
        b.set(1, "CC List");
        b.set(5, "Instruments");
        b.set(7, "Back");
        b.highlight(1, column == 0);
        b.highlight(5, column == 1);
        return;
    }
    // The selected column's red frame marks the selection: no label frame,
    // 050505 strip [S snap 011, Part 2 C5].
    b.stripBg = wg::mix(0x000000, ui_.th().slot(slot::kStrip + 1), 128);
    if (mode == 3) {
        if (!midiTemplatePage_) {
            // Page 1: 8 clean columns (Velocity, Offset, CC A..CC F).
            for (int i = 0; i < 8; ++i) {
                valueText(i, v, sizeof(v), &fr, &bi);
                b.set(i, kMidi[i], v);
            }
        } else {
            // Page 2: F1 Presets/Templates, F2 Load, F3 Save, F5 Prog -,
            // F6 Prog +, F8 Back; F4 / F7 unused.
            const bool has = a.hasCcTemplate();
            const bool canLoad = col0Presets_ ? (has && presetSaved()) : templateCount_ > 0;
            b.set(0, col0Presets_ ? "Templates" : "Presets", "", has);
            b.set(1, "Load", "", canLoad);
            b.set(2, "Save", "", has);
            b.set(4, "Prog -", "", has);
            b.set(5, "Prog +", "", has);
            b.set(7, "Back");
        }
        return;
    }
    if (mode == 1) {
        const Instrument& in = app_.instruments[app_.currentInstrument() % kSampleInstrumentCount];
        const int type = in.env[dest].enabled ? (in.env[dest].loop ? 2 : 1) : 0;
        b.setWide(0, "Destination");   // "▲ Destination ▼": arrows drawn by draw() [Part 2 §8.26]
        for (int c = 1; c < 7; ++c) {
            valueText(c, v, sizeof(v), &fr, &bi);
            const char* nm = type == 2 ? kLfo[c] : kEnv[c];
            b.set(c + 1, nm, v, c == 1 || (type == 1) || (type == 2 && c <= 4));
        }
        return;
    }
    if (effects) {
        for (int c = 0; c < 4; ++c) {
            valueText(c, v, sizeof(v), &fr, &bi);
            b.set(c, kE[c], v);
        }
        b.set(4, "MIDI Map");   // appendix C §5 button 4 "Instrument / MIDI Mapping"
        b.set(7, "Back");
        return;
    }
    const Instrument& in = app_.instruments[app_.currentInstrument() % kSampleInstrumentCount];
    for (int c = 0; c < 7; ++c) {
        valueText(c, v, sizeof(v), &fr, &bi);
        b.set(c, kP[c], v, c < 5 || in.filterEnabled);
    }
    // "More" with two page dots, drawn by draw() (moreLabel) [S snap 011].
    b.set(7, "More");
    b.label[7].hidden = true;
}

// ---- MIDI template Page 2 (templates / presets, group tiles, parameters) ----

// Column 0 cursor: templates wrap, presets clamp. Moving never recalls a
// preset; F2 (Load) or the jog-wheel push does.
void InstrumentScreen::moveCol0(int d) {
    if (col0Presets_ && app_.hasCcTemplate()) {
        presetSel_ = clampi(presetSel_ + d, 0, kPresetSlots - 1);
    } else if (templateCount_ > 0) {
        templateSel_ = ((templateSel_ + d) % templateCount_ + templateCount_) % templateCount_;
    }
}

void InstrumentScreen::moveParamRow(int d) {
    if (gCcTemplate.groupCount == 0) return;
    const int nr = page2RowCount(midiGroup_);
    midiParamRow_ = uint8_t(clampi(int(midiParamRow_) + d, 0, nr > 0 ? nr - 1 : 0));
    midiListTop_ = wg::listFollow(int(midiParamRow_), nr, wg::listVisibleRows(wg::kPanelH), midiListTop_);
}

// Left/Right: enter the group tiles from column 0, walk them, and leave them
// again past the first tile.
void InstrumentScreen::moveGroup(int d) {
    const int count = int(gCcTemplate.groupCount);
    if (midiPane_ == MidiPane::Templates) {
        if (d > 0 && app_.hasCcTemplate() && count > 0) {
            midiPane_ = MidiPane::Groups;
            midiGroup_ = uint8_t(clampi(int(midiGroup_), 0, count - 1));
            midiParamRow_ = 0;
            midiListTop_ = 0;
        }
        return;
    }
    const int next = clampi(int(midiGroup_), 0, count > 0 ? count - 1 : 0) + d;
    if (count == 0 || next < 0) {
        midiPane_ = MidiPane::Templates;
    } else if (next < count) {
        midiGroup_ = uint8_t(next);
        midiParamRow_ = 0;
        midiListTop_ = 0;
    }
}

// Edit the highlighted parameter row: the jog wheel steps it, a push flips a
// Toggle. Program / Bank rows have no value here (F6 / F7 step the program).
void InstrumentScreen::adjustHighlighted(int d, bool push) {
    const int row = page2RowAt(midiGroup_, int(midiParamRow_));
    if (row < 0) return;
    const CcSlot& s = gCcTemplate.slots[row];
    uint8_t& val = gCcTemplate.values[row];
    const CcControlType ct = ccSlotControlType(gCcTemplate, row);
    if (push) {
        if (ct != CcControlType::Toggle) return;
        val = val ? 0 : 127;
    } else if (ct == CcControlType::Toggle) {
        val = (d > 0) ? 127 : 0;
    } else if (ct == CcControlType::Enum) {
        const int idx = clampi(ccSlotValueToIndex(gCcTemplate, row, val) + clampi(d, -1, 1), 0, ccSlotOptionCount(gCcTemplate, row) - 1);
        val = ccSlotIndexToValue(gCcTemplate, row, idx);
    } else {
        val = stepCcRange(s, val, d);
    }
    app_.sendCcSlot(uint8_t(row), val);
}

// Save: writes the highlighted preset slot (the slot last highlighted in the
// Presets list when the Templates list is shown).
void InstrumentScreen::savePreset() {
    if (!app_.saveCcPreset(kPresetNames[presetSel_])) return;
    scanPresets();
    col0Presets_ = true;
    midiPane_ = MidiPane::Templates;
}

void InstrumentScreen::page2FKey(int f) {
    App& a = app_;
    const bool has = a.hasCcTemplate();
    switch (f) {
        case 0:   // F1: column 0 shows Templates <-> Presets
            if (!has) break;
            col0Presets_ = !col0Presets_;
            if (col0Presets_) scanPresets();
            else scanTemplates();
            midiPane_ = MidiPane::Templates;
            break;
        case 1: loadSelectedCol0Item(); break;   // F2: Load
        case 2:                                  // F3: Save
            if (has) savePreset();
            break;
        case 4:                                  // F5 / F6: Prog -/+ (wraps 0..127)
        case 5:
            if (has) a.stepProgram(f == 4 ? -1 : 1);
            break;
        case 7:                                  // F8: Back to Page 1
            midiTemplatePage_ = false;
            midiPane_ = MidiPane::Templates;
            break;
        default: break;                          // F4 / F7: unused
    }
}

// Page 2 keys. False = not ours (Play, Shift, ... reach Screen::onButton).
bool InstrumentScreen::page2Button(uint8_t id, uint8_t state) {
    if (btn::isFKey(id)) {
        if (state == kPress) page2FKey(id);
        return true;   // both edges of F1..F8 belong to this page
    }
    if (state != kPress) return false;
    switch (id) {
        case btn::Up:
        case btn::Down: {
            const int d = id == btn::Down ? 1 : -1;
            if (midiPane_ == MidiPane::Templates) moveCol0(d);
            else moveParamRow(d);
            return true;
        }
        case btn::Left: moveGroup(-1); return true;
        case btn::Right: moveGroup(1); return true;
        case btn::EncPush:
            if (midiPane_ == MidiPane::Templates) loadSelectedCol0Item();
            else adjustHighlighted(0, true);
            return true;
        case btn::Delete:   // back to Page 1
            midiTemplatePage_ = false;
            midiPane_ = MidiPane::Templates;
            return true;
        default: return false;
    }
}

void InstrumentScreen::onButton(uint8_t id, uint8_t state) {
    App& a = app_;
    ensureMidiChannelUiSynced();
    const bool pickerOpen = ui_.picker.isOpen();
    if (id == btn::InstrParams) {
        // Own module key toggles Parameters <-> Automation (appendix C §1);
        // on a MIDI instrument it flips between Page 1 and the template page.
        if (state == kPress && mode != 3) {
            mode = mode == 0 ? 1 : 0;
            effects = false;
            column = 0;
        } else if (state == kPress && !pickerOpen) {
            midiTemplatePage_ = !midiTemplatePage_;
            midiPane_ = MidiPane::Templates;
            if (midiTemplatePage_) {
                scanTemplates();
                column = 0;
            }
        }
        refreshBar();
        return;
    }
    if (mode == 2) {
        // Appendix C §3 mode 2: Instr/Note/Delete/Rec and friends disabled.
        if (state == kPress) onMappingButton(id);
        refreshBar();
        return;
    }
    if (id == btn::Instr) {
        if (state == kPress) {
            ui_.picker.open(2, "Instrument", kInstrumentChooserCount, a.currentInstrument(), instrItem, &a);
        } else if (state == kRelease && ui_.picker.isOpen()) {
            a.setCurrentInstrument(uint8_t(ui_.picker.cursor()));
            ui_.picker.close();
            if (isSynthInstrument(a.currentInstrument())) {   // 2.x: the synth slot's page
                ui_.switchTo(kModInstrument);
                return;
            }
            const bool fx = effects;
            start(0);
            effects = fx && mode == 0;
        }
        refreshBar();
        return;
    }
    if (pickerOpen) return;
    if (mode == 3 && midiTemplatePage_ && page2Button(id, state)) {
        refreshBar();
        return;
    }
    if (mode == 3 && !midiTemplatePage_ && a.hasCcTemplate() && state == kPress &&
        column >= 2 && (id == btn::Up || id == btn::Down)) {
        stepPage1Slot((id == btn::Down) ? 1 : -1);
        return;
    }
    if (btn::isFKey(id)) {
        const int f = id;
        if (state == kPress) {
            if (mode == 0 && !effects && f == 7) {
                effects = true;
                column = 0;
            } else if (mode == 0 && effects && f == 7) {
                effects = false;
                column = 0;
            } else if (mode == 0 && effects && f == 4) {
                // Appendix C §3 Effects button 4 -> MIDI Mapping (mode 2); it
                // keeps its own instrument index (+0x335), seeded from a
                // sample instrument (§1).
                mode = 2;
                effects = false;
                column = 0;
                if (a.currentInstrument() < kSampleInstrumentCount) a.ccMapInstrument = a.currentInstrument();
                ccScroll = clampi(ccScroll, 0, midicc::kCcListCount - 1);
            } else {
                int c = mode == 1 ? (f <= 1 ? 0 : f - 1) : f;
                if (selectable(c)) {
                    // A tap on the already selected list column steps it with wrap.
                    const Instrument& ins = a.instruments[a.currentInstrument() % kSampleInstrumentCount];
                    const bool lfo = ins.env[dest].enabled && ins.env[dest].loop;
                    const bool listCol = mode == 0 ? (!effects && c == 4)
                                                   : mode == 1 ? (c == 1 || (lfo && (c == 2 || c == 3))) : false;
                    if (mode == 1 && c == 0 && column == 0) {
                        // P23: F1 = previous, F2 = next destination (clamped 0..5).
                        dest = clampi(dest + (f == 0 ? -1 : 1), 0, 5);
                        if (iedit::autoType(ins, dest) == 0 && column > 1) column = 1;
                    } else if (c == column && listCol) {
                        edit(c, 1, true);
                    }
                    column = c;
                    held_[f] = true;
                    usedWhileHeld_[f] = false;
                }
            }
        } else if (state == kRelease) {
            held_[f] = false;
        }
        refreshBar();
        return;
    }
    if (state != kPress) {
        if (id == btn::EncPush && state == kRelease) a.previewOff(App::kAuditionInstrument);
        return;
    }
    switch (id) {
        case btn::Left:
            if (selectable(column - 1)) --column;
            break;
        case btn::Right:
            if (selectable(column + 1)) ++column;
            break;
        case btn::Up:
        case btn::Down: {
            // Appendix C §3: list columns (filter type, LFO speed, CC choice)
            // invert the button direction so that Up moves up in the list.
            const uint8_t ci = a.currentInstrument();
            bool inv = false;
            if (mode == 0 && !effects) inv = column == 4;
            // Automation 2/2: Destination, Type and the LFO Shape are
            // top-down lists too (user reports: Up moved down in them).
            else if (mode == 1 && ci < kSampleInstrumentCount)
                inv = column <= 1 || ((column == 2 || column == 3) && iedit::autoType(a.instruments[ci], dest) == 2);
            else if (mode == 3) inv = column >= 2;
            const int d = id == btn::Up ? 1 : -1;
            edit(column, inv ? -d : d, false);
            break;
        }
        case btn::Delete: reset(column); break;
        case btn::EncPush: a.previewOn(App::kAuditionInstrument, a.currentInstrument(), auditionNote(), 127); break;
        default: Screen::onButton(id, state); break;
    }
    // Filter disabled: Cutoff/Resonance columns snap back to Filter type.
    if (mode == 0 && !effects && column >= 5 && a.currentInstrument() < kSampleInstrumentCount &&
        !a.instruments[a.currentInstrument()].filterEnabled)
        column = 4;
    refreshBar();
}

uint8_t InstrumentScreen::auditionNote() const {
    // 0x30138: pad 12's note; a Beat Slice instrument plays note 24 +
    // selected slice instead.
    const uint8_t ci = app_.currentInstrument();
    if (ci < kSampleInstrumentCount && app_.instruments[ci].playMode == uint8_t(PlayMode::BeatSlice))
        return uint8_t(24 + app_.instruments[ci].selectedSlice);
    // [I] the piano layout's pad 12 is a gap: its bottom-left C instead.
    return app_.cfg.padLayout == 1 ? app_.padNote(36) : app_.padNote(12);
}

#if !(defined(OT_TARGET_DEVICE) && OT_TARGET_DEVICE)
bool InstrumentScreen::encoderOnList() const {
    if (mode == 2) return true;   // CC mapping list
    if (mode == 0) return !effects && column == 4;   // filter type
    if (mode == 3) return column >= 2;
    const uint8_t ci = app_.currentInstrument();
    if (ci >= kSampleInstrumentCount) return false;
    // Automation 2/2: Destination, Type; LFO Shape and Speed.
    return column <= 1 || ((column == 2 || column == 3) && iedit::autoType(app_.instruments[ci], dest) == 2);
}
#endif

void InstrumentScreen::onEncoder(int d) {
    App& a = app_;
    ensureMidiChannelUiSynced();
    if (mode == 2) {
        mappingMove(d);
        return;
    }
    if (mode == 3 && midiTemplatePage_) {
        if (midiPane_ == MidiPane::Templates) moveCol0(d);
        else adjustHighlighted(ui_.shift() ? d * 10 : d, false);
        refreshBar();
        ui_.dirty();
        return;
    }
    if (mode == 3 && a.hasCcTemplate() && column >= 2 && d != 0) {
        stepPage1Slot(d);
        return;
    }
    // Several held F-keys edit all their columns at once (appendix C §3).
    bool any = false;
    for (int f = 0; f < 8; ++f) {
        if (!held_[f]) continue;
        const int c = mode == 1 ? (f <= 1 ? 0 : f - 1) : f;
        if (c < columns() && c != column) {
            edit(c, d, false);
            any = true;
        }
    }
    (void)any;
    edit(column, d, false);
    refreshBar();
}

// ---------------------------------------------------------------------------
// MIDI Mapping page (mode 2, appendix C §8)

void InstrumentScreen::mappingMove(int d) {
    App& a = app_;
    if (column == 0) {
        ccScroll = clampi(ccScroll + d, 0, midicc::kCcListCount - 1);
    } else {
        a.ccMapInstrument = uint8_t(clampi(a.ccMapInstrument + d, 0, kSampleInstrumentCount - 1));
        a.setCurrentInstrument(a.ccMapInstrument);
    }
    refreshBar();
}

void InstrumentScreen::onMappingButton(uint8_t id) {
    if (btn::isFKey(id)) {
        const int f = id;
        if (f <= 3) {
            // 0..3: focus the CC list; when focused, 0 = up, 3 = down.
            if (column != 0) column = 0;
            else if (f == 0) mappingMove(-1);
            else if (f == 3) mappingMove(1);
        } else if (f <= 6) {
            // 4..6: focus Instruments; when focused, 4 = previous, 6 = next.
            if (column != 1) column = 1;
            else if (f == 4) mappingMove(-1);
            else if (f == 6) mappingMove(1);
        } else {
            // 7: Back to the Effects page.
            mode = 0;
            effects = true;
            column = 0;
        }
        return;
    }
    switch (id) {
        case btn::InstrParams: mode = 0; effects = false; column = 0; break;   // §1: mode 2 -> 0
        case btn::Left: column = 0; break;
        case btn::Right: column = 1; break;
        case btn::Up: mappingMove(-1); break;     // lists: Up moves up (§3)
        case btn::Down: mappingMove(1); break;
        case btn::Play: Screen::onButton(id, kPress); break;
        default: break;                            // Instr, Note, Delete, Rec, ... disabled
    }
}

void InstrumentScreen::onPad(uint8_t pad, uint8_t state) {
    if (mode != 2) {
        Screen::onPad(pad, state);
        return;
    }
    // Appendix C §3: a pad selects the mapping instrument directly (0..47).
    // SPEC GAP: like the encoder it also becomes the current instrument.
    if (state != kPress) return;
    App& a = app_;
    a.ccMapInstrument = uint8_t(clampi(pad, 0, kSampleInstrumentCount - 1));
    a.setCurrentInstrument(a.ccMapInstrument);
    column = 1;
    refreshBar();
}

void InstrumentScreen::padLeds(uint8_t* lv) {
    // Appendix C §3 "Pad LEDs on entry": mode 2 lights the mapping instrument's pad.
    if (mode == 2) {
        lv[clampi(app_.ccMapInstrument, 0, kSampleInstrumentCount - 1)] = app_.cfg.padFull();
        return;
    }
    // 0x2fea4: a Beat Slice instrument lights one pad per slice.
    const uint8_t ci = app_.currentInstrument();
    if (ci < kSampleInstrumentCount && app_.instruments[ci].playMode == uint8_t(PlayMode::BeatSlice))
        for (int p = 0; p < app_.instruments[ci].sliceCount && p < kPadCount; ++p) lv[p] = app_.cfg.padDim();
    else
        pianoLeds(lv);   // [I]
}

void InstrumentScreen::drawMapping(Gfx& g) {
    App& a = app_;
    const Theme& th = ui_.th();
    char sub[48], row[48];
    const int mi = clampi(a.ccMapInstrument, 0, kSampleInstrumentCount - 1);
    std::snprintf(sub, sizeof(sub), "%d. %s%s", mi + 1, a.instrPresent[mi] ? a.instruments[mi].name : "(empty)",
                  a.streamed(mi) ? " (SD)" : "");
    ui_.drawTitle(g, "Instrument MIDI Mapping", sub);
    // Hint text box (appendix C §2, x=10 y=30 w=780 h=30). SPEC GAP: wording.
    g.text(10, 45, kFontSmall, a.seq.isPlaying() ? th.alert : th.dim,
           "MIDI CC mapping works only while the sequencer is stopped", IDisplay::kOptCenterY);
    // Left pane: CC reference list (x=1 y=80 w=397 h=335).
    g.fill(1, 80, 397, 335, th.panelDark);
    int first = firstRow(ccScroll, midicc::kCcListCount);
    for (int r = 0; r < kMapRows && first + r < midicc::kCcListCount; ++r) {
        const int i = first + r;
        const int y = 80 + 4 + r * kMapRowH;
        if (i == ccScroll) g.fill(3, y, 393, kMapRowH - 2, column == 0 ? th.accent : th.panel2);
        // "Name = CC" (spec 16 §A.13, manual p.265).
        std::snprintf(row, sizeof(row), "%s = %d", midicc::kCcList[i].label, midicc::kCcList[i].cc);
        g.text(12, y + kMapRowH / 2, kFontText, th.text, row, IDisplay::kOptCenterY);
    }
    // Right pane: the 48 sample instruments (x=401 y=80 w=297 h=335).
    g.fill(401, 80, 297, 335, th.panelDark);
    first = firstRow(mi, kSampleInstrumentCount);
    for (int r = 0; r < kMapRows && first + r < kSampleInstrumentCount; ++r) {
        const int i = first + r;
        const int y = 80 + 4 + r * kMapRowH;
        if (i == mi) g.fill(403, y, 293, kMapRowH - 2, column == 1 ? th.accent : th.panel2);
        instrItem(&a, i, row, sizeof(row));
        g.text(412, y + kMapRowH / 2, kFontText, a.instrPresent[i] ? th.text : th.dim, row, IDisplay::kOptCenterY);
    }
    // Selection frame (rect table 0xa69a8).
    if (column == 0) g.frame(1, 80, 397, 342, th.accent, 2);
    else g.frame(401, 80, 297, 342, th.accent, 2);
}

void InstrumentScreen::ensureMidiChannelUiSynced() {
    app_.syncCcTemplateForCurrentInstrument();
    const int ch = app_.activeMidiChannel();
    if (ch < 0 || ch == int(lastUiMidiCh_)) return;

    lastUiMidiCh_ = int8_t(ch);
    column = clampi(column, 0, columns() - 1);
    midiGroup_ = 0;
    midiParamRow_ = 0;
    midiListTop_ = 0;
    col0Presets_ = false;
    scanTemplates();   // sets templateSel_ to match app_.ccTemplateNameForChannel(uint8_t(ch))
    scanPresets();     // refreshes presetMask_ for the active template stem
    if (!app_.hasCcTemplate()) midiPane_ = MidiPane::Templates;   // pick a template on an unconfigured channel
}

void InstrumentScreen::loadSelectedCol0Item() {
    App& a = app_;
    midiPane_ = MidiPane::Templates;
    if (col0Presets_ && a.hasCcTemplate()) {
        if (presetSaved()) a.loadCcPreset(kPresetNames[presetSel_]);
        return;   // stay on the preset row until Right enters the group tiles
    }

    if (templateSel_ == 0) {
        a.clearCcTemplate();
        col0Presets_ = false;
    } else if (templateSel_ > 0 && templateSel_ < templateCount_ &&
               a.loadCcTemplateForInstrument(templateNames_[templateSel_])) {
        scanPresets();
        midiGroup_ = 0;
    midiParamRow_ = 0;
    midiListTop_ = 0;
        midiPane_ = MidiPane::Groups;
    }
}

void InstrumentScreen::scanTemplates() {
    copyStr(templateNames_[0], sizeof(templateNames_[0]), "Default");
    templateCount_ = scanStemList("Patches/MIDI", ".ccmap", templateNames_[0], sizeof(templateNames_[0]), 1, kMaxTemplateList);
    templateSel_ = 0;
    // Highlight the active MIDI channel's assigned template (0 = Default).
    const int ch = app_.activeMidiChannel();
    if (ch >= 0) {
        const char* stem = app_.ccTemplateNameForChannel(uint8_t(ch));
        if (stem[0] != '\0') {
            for (int i = 1; i < templateCount_; ++i) {
                if (std::strcmp(templateNames_[i], stem) == 0) {
                    templateSel_ = i;
                    break;
                }
            }
        }
    }
}

void InstrumentScreen::scanPresets() {
    presetMask_ = 0;
    for (int i = 0; i < kPresetSlots; ++i)
        if (app_.ccPresetExists(kPresetNames[i])) presetMask_ = uint16_t(presetMask_ | (1u << i));
}

// Directory scan for scanTemplates(): lists files in
// `dir` ending in `ext` and writes their stems into out[i * stride] for i in
// [startIdx, maxCount). Returns the new count (startIdx when the folder is
// missing). Hidden entries (macOS "._x" sidecars) and stems that do not fit
// `stride` are skipped rather than truncated into a different name.
int InstrumentScreen::scanStemList(const char* dir, const char* ext, char* out, size_t stride,
                                   int startIdx, int maxCount) {
    struct Ctx {
        const char* ext;
        char* out;
        size_t stride;
        int count;
        int maxCount;
    } ctx{ext, out, stride, startIdx, maxCount};
    auto fn = [](const IStorage::DirEntry& e, void* p) -> bool {
        Ctx* c = static_cast<Ctx*>(p);
        if (e.isDir || e.name[0] == '.' || c->count >= c->maxCount || !endsWithAsciiCI(e.name, c->ext)) return true;
        const size_t stemLen = std::strlen(e.name) - std::strlen(c->ext);
        if (stemLen == 0 || stemLen >= c->stride) return true;
        char* dst = c->out + size_t(c->count) * c->stride;
        std::memcpy(dst, e.name, stemLen);
        dst[stemLen] = '\0';
        ++c->count;
        return true;
    };
    return app_.fs().listDir(dir, fn, &ctx) >= 0 ? ctx.count : startIdx;
}

// Step the slot a CC A..F column addresses through the labelled template
// slots (wrapping), from both Up/Down and the jog wheel on Page 1.
void InstrumentScreen::stepPage1Slot(int delta) {
    App& a = app_;
    const uint8_t ci = a.currentInstrument();
    const SlotList slots = labelledSlots();
    if (!isMidiInstrument(ci) || slots.n == 0) return;
    const int idx = ci - kFirstMidiInstrument;
    MidiInstrument m = a.project.midiInstrument(idx);
    const uint8_t raw = m.cc[column - 2];
    const int cur = (raw == kTemplateProgramSlot) ? int(kTemplateProgramSlot) : ccFieldSlot(gCcTemplate, raw, uint8_t(column - 2));
    const int pos = cur >= 0 ? slots.posOf(uint8_t(cur)) : 0;
    m.cc[column - 2] = slots.idx[((pos + delta) % slots.n + slots.n) % slots.n];
    a.project.setMidiInstrument(idx, m);
    a.markProjectDirty();
    refreshBar();
    ui_.dirty();
}

void InstrumentScreen::drawMidiTemplatePage(Gfx& g) {
    App& a = app_;
    const Theme& th = ui_.th();

    // The title is drawn by draw(). Column 0: template list or preset list.
    {
        const char* items[kMaxTemplateList];
        int count = 0;
        int sel = 0;
        if (col0Presets_ && a.hasCcTemplate()) {
            for (int i = 0; i < kPresetSlots; ++i) items[i] = kPresetNames[i];
            count = kPresetSlots;
            sel = presetSel_;
        } else {
            for (int i = 0; i < templateCount_; ++i) items[i] = templateNames_[i];
            count = templateCount_;
            sel = templateSel_;
        }
        listColumn(g, th, 0, 1, items, count, sel);
    }

    if (!a.hasCcTemplate()) {
        // No template: draw empty column panels only (no full-height strokes
        // behind Column 0 or Columns 4..7).
        return;
    }

    // Columns 1..3: 3 x 5 grid of dynamic group tiles (up to 15). Tiles are
    // the dense groupNames[0..groupCount-1] array; unselected tiles render as
    // plain centered text (1 text command each) to stay inside the FT81x
    // display-list budget. Only the selected tile gets a focus border.
    constexpr int kGridCols = 3;
    constexpr int kGridRows = 5;
    constexpr int kTilePadX = 4;
    constexpr int kTileTopOffset = 8;
    constexpr int kTileH = 34;
    constexpr int kTileGapY = 6;

    const int gridX = wg::columnX(1);
    const int gridW = wg::columnX(4) - gridX;   // spans Columns 1..3
    const int cellW = gridW / kGridCols;
    wg::panel(g, th, gridX, wg::kPanelY, gridW, wg::kPanelH);
    const uint32_t focus = th.slot(slot::kFocusFrame);
    for (uint8_t idx = 0; idx < gCcTemplate.groupCount && idx < kGridCols * kGridRows; ++idx) {
        const int col = idx % kGridCols;
        const int row = idx / kGridCols;
        const int tx = gridX + col * cellW + kTilePadX;
        const int ty = wg::kPanelY + kTileTopOffset + row * (kTileH + kTileGapY);
        const int tw = cellW - 2 * kTilePadX;
        const bool selected = (idx == int(midiGroup_) && midiPane_ == MidiPane::Groups);
        const char* label = ccGroupLabel(gCcTemplate, idx);
        if (selected) {
            wg::key(g, th, tx, ty, tw, kTileH, label, true, wg::kThemeColour, focus);
        } else {
            g.text(tx + tw / 2, ty + kTileH / 2, kFont3, th.slot(slot::kList + 4), label,
                   IDisplay::kOptCenter);
        }
    }

    // Columns 4..7: parameter list for the selected group + right-edge meter.
    const int lx = wg::columnX(4);
    const int lw = wg::columnW(3);
    const int nr = page2RowCount(midiGroup_);
    wg::ListView v;
    v.x = lx;
    v.w = lw;
    v.count = nr;
    v.sel = int(midiParamRow_);
    midiListTop_ = wg::listFollow(int(midiParamRow_), nr, wg::listVisibleRows(v.h), midiListTop_);
    v.top = midiListTop_;
    v.selStyle = wg::ListSel::kWhite;
    wg::list(g, th, v);

    const uint32_t white = th.slot(slot::kList + 4), dim = th.slot(slot::kBottomLabel);
    const int visible = wg::listVisibleRows(v.h);
    for (int k = 0; k < visible && midiListTop_ + k < nr; ++k) {
        const int i = midiListTop_ + k;
        char line[48];
        page2RowText(page2RowAt(midiGroup_, i), line, sizeof(line));
        const int y = v.y + 17 + wg::kListRowH * k;
        const bool rowSel = (i == int(midiParamRow_) && midiPane_ == MidiPane::Groups);
        g.text(lx + 13, y, kFont1, rowSel ? white : dim, line, IDisplay::kOptCenterY);
    }

    // Right-edge vertical meter for the highlighted row.
    if (midiPane_ == MidiPane::Groups && nr > 0)
        barColumn(g, th, 7, page2RowFrac(page2RowAt(midiGroup_, int(midiParamRow_))), false, true);
}

void InstrumentScreen::draw(Gfx& g) {
    App& a = app_;
    // Sync template state when the active MIDI channel changes (from any
    // screen, picker, or shortcut) before drawing.
    ensureMidiChannelUiSynced();
    // Values may change from outside (MIDI CC, appendix C §8): rebuild the bar.
    refreshBar();
    if (mode == 2) {
        drawMapping(g);
        return;
    }
    const Theme& th = ui_.th();
    const uint8_t ci = a.currentInstrument();
    char titleBuf[64], sub[96];
    const char* title = "Instrument Parameters 1/2";
    if (mode == 3) {
        if (!midiTemplatePage_) title = "MIDI Instrument Parameters";
        else if (a.hasCcTemplate()) {
            std::snprintf(titleBuf, sizeof(titleBuf), "MIDI: %.31s", a.ccTemplate().name);
            title = titleBuf;
        } else title = "MIDI Template 2/2";
    } else if (mode == 1) title = "Instrument Automation 2/2";
    else if (effects) title = "Instrument Effects";
    if (ci < kSampleInstrumentCount)
        std::snprintf(sub, sizeof(sub), "%d. %s%s", ci + 1, a.instrPresent[ci] ? a.instruments[ci].name : "(empty)",
                      a.streamed(ci) ? " (SD)" : "");   // SD streaming badge
    else if (isSynthInstrument(ci)) synthui::slotLabel(a, synthSlotOf(ci), sub, sizeof(sub));
    else if (mode == 3 && a.hasCcTemplate()) {
        const CcTemplate& tm = a.ccTemplate();
        const uint8_t prog = a.midiChProgram(uint8_t(ci - kFirstMidiInstrument));
        char pbuf[8];
        if (prog != 0xFF) std::snprintf(pbuf, sizeof(pbuf), "%d", int(prog));
        else copyStr(pbuf, sizeof(pbuf), "--");
        std::snprintf(sub, sizeof(sub), "%d. Ch%d [%.31s] P:%s", ci + 1,
                      ci - kFirstMidiInstrument + 1, tm.name, pbuf);
    } else {
        std::snprintf(sub, sizeof(sub), "%d. MIDI Channel %d", ci + 1, ci - kFirstMidiInstrument + 1);
    }
    ui_.drawTitle(g, title, sub);
    if (mode == 3 && midiTemplatePage_) {
        drawMidiTemplatePage(g);
        return;
    }
    char v[24];
    float fr;
    bool bi;
    bool drawn[8] = {};
    int focusX = -1, focusW = wg::columnW();
    if (mode == 1) {
        // Destination list (columns 0-1), Type list, then the envelope bars
        // or the LFO Shape / Speed lists and Amount bar [S snap 042].
        const Instrument& in = a.instruments[ci % kSampleInstrumentCount];
        const int type = in.env[dest].enabled ? (in.env[dest].loop ? 2 : 1) : 0;
        listColumn(g, th, 0, 2, kDestNames, 6, dest);
        listColumn(g, th, 2, 1, kTypeNames, 3, type);
        drawn[0] = drawn[1] = drawn[2] = true;
        for (int c = 2; c < 7; ++c) {
            const int col = c + 1;
            if (type == 0 || (type == 2 && c > 4)) break;
            drawn[col] = true;
            if (type == 2 && c == 2) {
                listColumn(g, th, col, 1, kShapeNames, 5, in.lfo[dest].shape % 5);
            } else if (type == 2 && c == 3) {
                // Volume's LFO speeds run 24 steps .. 1/64 step: the list
                // starts at "24 steps", nothing above it is listed (stock).
                if (dest == 0) listColumn(g, th, col, 1, kSpeedNames + 5, 24, clampi(in.lfo[0].speed, 0, 23));
                else listColumn(g, th, col, 1, kSpeedNames, 29, clampi(in.lfo[dest].speed, 0, 28));
            } else {
                valueText(c, v, sizeof(v), &fr, &bi);
                barColumn(g, th, col, fr, false, true);
            }
        }
        focusX = column == 0 ? wg::columnX(0) : wg::columnX(column + 1);
        if (column == 0) focusW = wg::columnW(2);
        if (!ui_.askOpen()) barSelector(g, th, 0, nullptr, 67);
    } else {
        const Instrument& in = a.instruments[ci % kSampleInstrumentCount];
        const int n = columns();
        // Page 1 CC lists show the labelled template slots, 14 rows around
        // the addressed slot (built once, not per column).
        SlotList slots;
        if (mode == 3 && a.hasCcTemplate()) slots = labelledSlots();
        for (int c = 0; c < n; ++c) {
            drawn[c] = true;
            if (mode == 0 && !effects && c == 4) {
                const int ft = in.filterEnabled ? in.filterType + 1 : 0;
                listColumn(g, th, c, 1, kFilterNames, 4, clampi(ft, 0, 3));
                continue;
            }
            if (mode == 3 && c >= 2) {
                const MidiInstrument m = a.project.midiInstrument(ci - kFirstMidiInstrument);
                if (!a.hasCcTemplate()) {
                    ccListColumn(g, th, c, clampi(m.cc[c - 2], 0, midicc::kCcValueCount - 1));
                } else if (slots.n == 0) {
                    drawn[c] = false;   // no labelled slot: leave the empty panel
                } else {
                    constexpr int kRows = 12;
                    int tslot = ccFieldSlot(gCcTemplate, m.cc[c - 2], uint8_t(c - 2));
                    int pos = tslot >= 0 ? slots.posOf(uint8_t(tslot)) : 0;
                    // Adjust pos if the current slot is Program (last in list)
                    if (m.cc[c - 2] == kTemplateProgramSlot) {
                        pos = slots.posOf(kTemplateProgramSlot);
                    }
                    const int win = slots.n < kRows ? slots.n : kRows;
                    // Start position: center the Program slot in view, or use normal centering
                    const int start = clampi(pos - win / 2, 0, slots.n - win);
                    char shortBuf[kRows][8];
                    const char* labs[kRows];
                    for (int i = 0; i < win; ++i) {
                        uint8_t slotId = slots.idx[start + i];
                        if (slotId == kTemplateProgramSlot) {
                            // Render "Program" for the built-in Program Change slot
                            std::memcpy(shortBuf[i], "Program", 7);
                        } else {
                            // 7 visible characters fit a column.
                            std::strncpy(shortBuf[i], ccSlotLabel(gCcTemplate, slotId), 7);
                        }
                        shortBuf[i][7] = '\0';
                        labs[i] = shortBuf[i];
                    }
                    listColumn(g, th, c, 1, labs, win, pos - start);
                }
                continue;
            }
            valueText(c, v, sizeof(v), &fr, &bi);
            barColumn(g, th, c, fr, bi, selectable(c));
        }
        focusX = wg::columnX(column);
        if (mode == 0 && !effects && ui_.bar.label[7].hidden) moreLabel(g, th, 7, ui_.bar.label[7].top, 2, 0);
    }
    for (int c = 0; c < 8; ++c)
        if (!drawn[c]) wg::panelColumn(g, th, c);
    if (focusX >= 0) wg::panelFocus(g, th, focusX, focusW);
}

}  // namespace ot
