// MIDI CC / SysEx template for external synths (OpenTracker extension).
//
// A template file (Patches/MIDI/<name>.ccmap) describes how a MIDI
// instrument's CC A..F slots transmit: either as a native Control Change or
// as a raw SysEx message. One template is held in RAM for the currently
// edited MIDI instrument; MidiInstrument stays 16 bytes.
//
// File format (INI, key = value, [sections]):
//
//   [synth]
//   name=AlphaJuno
//   channel_base=0        ; 0 -> channel byte is ch (0..15), 1 -> ch+1 (1..16)
//   device_id=0           ; optional unit/device ID byte (0x00..0x7F), -1 = absent
//
//   [slot.0]
//   label=DCO Env         ; <= 10 chars, stored in char label[12]
//   mode=cc               ; cc = native Control Change, sysex = raw SysEx
//   cc=74                 ; CC number (cc mode only)
//   min=0                 ; UI value range low (0..127)
//   max=127               ; UI value range high (0..127)
//
//   [slot.1]
//   label=VCF Cutoff
//   mode=sysex
//   msg=F0 41 36 ch 23 20 01 10 vv F7
//   min=0
//   max=127
//   checksum=none         ; none | roland
//   cs_start=1            ; first byte index included in checksum (default 1)
//   cs_end=-1             ; last byte index included (default -1 = last before F7)
//
// Byte tokens inside msg:
//   ch   -> MIDI channel byte, (channel + channel_base) & 0x7F
//   id   -> device_id byte (0x00..0x7F), 0 when device_id < 0
//   vv   -> single data byte: the scaled parameter value & 0x7F
//   cs   -> placeholder where the computed checksum byte is written
//   F0   -> SysEx start (0xF0)
//   F7   -> SysEx end (0xF7)
//   nn   -> literal hex byte
//
// Checksum (computed over msg[cs_start..cs_end], written at the `cs` token):
//   none      : no checksum byte
//   roland    : (128 - (sum & 0x7F)) & 0x7F
#pragma once

#include <cstddef>
#include <cstdint>
#include <type_traits>

#include "hal_api.h"

namespace ot {

constexpr int kCcTemplateMaxSlots = 192;  // max template slots (full FM synths fit in 192)
constexpr uint8_t kTemplateProgramSlot = 0xFE;  // built-in Page 1 Program sentinel on template channels
constexpr size_t kCcStemCap = 18;         // template stem incl. NUL (per-channel assignment, 17 visible chars)
// Shared pipe-separated options pool for enum slots (external SDRAM).
constexpr size_t kCcOptionsPoolBytes = 1536;
// Max options per slot (48 covers Ambika YAM's 43 waveforms + headroom).
constexpr uint8_t kCcSlotMaxOptions = 48;

enum class CcSlotMode : uint8_t { Cc = 0, Sysex = 1 };

enum class CcChecksum : uint8_t { kNone = 0, kRoland = 1 };

// Control type of a slot. kUnset means "infer from min/max/options":
//   min==0 && max==1 && no options -> Toggle
//   options present -> Enum
//   everything else -> Range
enum class CcControlType : uint8_t {
    Range = 0,
    Toggle = 1,
    Enum = 2,
    kUnset = 0xFF,
};

// Dynamic group interning: up to 15 custom group labels per template,
// each up to 7 visible chars + NUL. group= strings are interned in
// first-seen file order; no fixed enum or alias table is needed.
constexpr size_t kCcTemplateMaxGroups = 15;
constexpr size_t kCcGroupNameCap = 8;   // 7 visible chars + '\0'
constexpr uint8_t kCcGroupUnset = 0xFF;

// One parsed slot. Fixed size, no dynamic allocation.
struct CcSlot {
    char label[12] = {};          // compact display label, <= 10 chars + NUL
    uint8_t group = kCcGroupUnset;   // group tile index; kCcGroupUnset until parsed/defaulted
    CcSlotMode mode = CcSlotMode::Cc;
    uint8_t cc = 0;               // CC number (cc mode only)
    uint8_t min = 0;              // UI range low
    uint8_t max = 127;            // UI range high
    uint8_t type = uint8_t(CcControlType::kUnset);  // control type; kUnset = infer
    uint16_t optionsOffset = 0xFFFF;   // offset into CcTemplate::optionPool (0xFFFF = none)
    uint8_t optionCount = 0;           // number of pipe-separated options
    uint8_t defaultVal = 0;       // value loaded into values[N] when the template loads
    uint8_t flags = 0;            // bit 0 = skip_recall (opt out of bulk preset recall)
    CcChecksum checksum = CcChecksum::kNone;
    int8_t csStart = 1;           // first msg byte index in checksum range
    int8_t csEnd = -1;            // last msg byte index (-1 = last before F7)
    uint8_t msg[32] = {};         // literal bytes; token positions tracked separately
    uint8_t msgLen = 0;           // number of valid bytes in msg
    uint8_t chIndex = 0xFF;       // position of `ch` token in msg (0xFF = none)
    uint8_t idIndex = 0xFF;       // position of `id` token in msg (0xFF = none)
    uint8_t vvIndex = 0xFF;       // position of the value byte in msg (0xFF = none)
    uint8_t csIndex = 0xFF;       // position of `cs` checksum placeholder (0xFF = none)
    bool valid = false;           // true when this slot was defined in the file
};

// One parsed template: synth header + up to kCcTemplateMaxSlots slots.
struct CcTemplate {
    char name[32] = {};           // synth name
    uint8_t channelBase = 0;      // 0 -> channel byte ch (0..15), 1 -> ch+1 (1..16)
    int8_t deviceId = -1;         // -1 = no device id byte
    uint8_t ownerChannel = 0xFF;  // MIDI channel (0..15) that owns this template; 0xFF = none/unassigned
    CcSlot slots[kCcTemplateMaxSlots] = {};
    uint8_t slotCount = 0;        // highest defined slot index + 1
    uint8_t values[kCcTemplateMaxSlots] = {};   // live 0..127 parameter values, one per slot
    // Shared pipe-separated options pool for enum slots (external SDRAM).
    char optionPool[kCcOptionsPoolBytes] = {};
    uint16_t optionPoolUsed = 0;  // next free byte in optionPool
    // Dynamically interned group labels (first-seen order). groupCount is the
    // dense tile count; groupNames[0..groupCount-1] are the tile labels.
    char groupNames[kCcTemplateMaxGroups][kCcGroupNameCap] = {};
    uint8_t groupCount = 0;
    bool valid = false;           // true after a successful parse
};

// Case-insensitive ASCII helpers shared by the parsers, App and the UI.
bool eqAsciiCI(const char* a, const char* b);
bool endsWithAsciiCI(const char* s, const char* suffix);
// Copy `in` to `out` (cap-bounded, NUL-terminated) without a trailing
// `suffix` (ASCII case-insensitive). Returns the length written.
size_t stripSuffixAsciiCI(const char* in, const char* suffix, char* out, size_t cap);

// Bounded string builder (replaces snprintf in the template code): append at
// out[n] and return the new length; the result is always NUL-terminated. A
// result >= cap means the text did not fit, and stays so for later appends.
size_t appendStr(char* out, size_t cap, size_t n, const char* s);
size_t appendUInt(char* out, size_t cap, size_t n, unsigned v);
// Reset `t` to its empty state without a large temporary on the stack.
// Hides the template from audio-context readers (valid = false, no owner)
// before touching any other field.
void resetCcTemplate(CcTemplate& t);

// Pure INI parser: no filesystem, no sscanf, no dynamic allocation.
// `text` must be null-terminated or `len` bytes long. Returns false (and leaves
// `out` empty) when the text defines no [slot.N] section. `out` is hidden from
// audio-context readers (valid = false) for the whole parse; ownerChannel stays
// unassigned, the caller sets it last.
bool parseCcTemplate(const char* text, size_t len, CcTemplate& out);

// Expand a template slot into a transmit-ready message.
// Returns message length (0 when slot is CC mode, invalid, or cap too small).
// `value` is the 0..127 parameter value being edited (not the slot index).
uint8_t buildCcMessage(const CcTemplate& tmpl, uint8_t slot, uint8_t channel,
                       uint8_t value, uint8_t* out, uint8_t cap);

// Values parsed from a .ccpre file. Small enough for the stack (the slot
// table lives in the template, not here).
struct CcPreset {
    char name[32] = {};           // template= field (the stem it was saved for)
    uint8_t present[(kCcTemplateMaxSlots + 7) / 8] = {};  // bit N set when the file carries slot N
    uint8_t values[kCcTemplateMaxSlots] = {};
    bool has(int slot) const {
        return slot >= 0 && slot < kCcTemplateMaxSlots && ((present[slot >> 3] >> (slot & 7)) & 1);
    }
    void set(int slot) {
        if (slot >= 0 && slot < kCcTemplateMaxSlots) present[slot >> 3] |= uint8_t(1u << (slot & 7));
    }
};

// Parse a .ccpre file. `out` is reset first. Returns false when the file has
// no [preset] section.
bool parseCcPreset(const char* text, size_t len, CcPreset& out);

// Format a CcTemplate's slot values into a .ccpre INI string.
// `stem` is the template stem written as the `template=` field. The output
// is NUL-terminated. Returns the number of bytes written (excluding NUL), or
// 0 if `cap` is too small.
size_t formatCcPreset(const CcTemplate& tmpl, const char* stem, char* out,
                      size_t cap);

// Scale a UI value (0..127) onto the slot's [min, max] range using signed
// int32 math. Returns the raw scaled int32 (callers clamp as needed).
// Shared by buildCcMessage() and drawMidiTemplatePage()
// so UI readouts and wire packets cannot diverge.
int32_t scaleCcSlotValue(const CcSlot& slot, uint8_t uiValue);

// Return the display label for a template slot, or nullptr when unset/invalid.
const char* ccSlotLabel(const CcTemplate& tmpl, uint8_t slot);

// Template slot addressed by a MidiInstrument CC A..F field: `ccValue` (the
// stored cc[letter]) when it names a labelled slot, else the slot with the
// field's own index (letter 0..5). -1 when neither is a labelled slot. The UI
// and Sequencer::sendCcFx() both resolve through this, so what a column shows
// is what the pattern FX transmits.
int ccFieldSlot(const CcTemplate& tmpl, uint8_t ccValue, uint8_t letter);

// Return the display label for a group tile index, or "" when out of range.
const char* ccGroupLabel(const CcTemplate& tmpl, uint8_t groupIdx);

// Resolved control type for a slot (inferred when unset).
CcControlType ccSlotControlType(const CcTemplate& tmpl, uint8_t slot);
// Number of pipe-separated options in an enum slot (0 when not an enum).
int ccSlotOptionCount(const CcTemplate& tmpl, uint8_t slot);
// Copy the label of option `idx` (0-based) of an enum slot into `out`.
// Returns false (and writes an empty string) when there is no such option.
bool ccSlotOptionLabel(const CcTemplate& tmpl, uint8_t slot, int idx, char* out, size_t cap);
// Convert a UI value (0..127) to a discrete enum index (0..N-1).
int ccSlotValueToIndex(const CcTemplate& tmpl, uint8_t slot, uint8_t value);
// Convert a discrete enum index (0..N-1) to a UI value (0..127).
uint8_t ccSlotIndexToValue(const CcTemplate& tmpl, uint8_t slot, int idx);

// Transmit-ready expansion of one slot: native CC or SysEx. Each
// packet is handed to send(ctx, data, len). The single place that turns a
// slot into wire bytes (App editing and Sequencer FX share it). Returns false
// when the template/slot is not usable or nothing was sent.
using CcPacketFn = void (*)(void* ctx, const uint8_t* data, uint8_t len);
bool emitCcSlotPackets(const CcTemplate& t, uint8_t slot, uint8_t channel, uint8_t value, CcPacketFn send,
                       void* ctx);

// Callable form of emitCcSlotPackets(): send(const uint8_t* data, uint8_t len).
template <class Send>
bool emitCcSlot(const CcTemplate& t, uint8_t slot, uint8_t channel, uint8_t value, Send&& send) {
    using Fn = std::remove_reference_t<Send>;
    return emitCcSlotPackets(
        t, slot, channel, value,
        [](void* ctx, const uint8_t* data, uint8_t len) { (*static_cast<Fn*>(ctx))(data, len); },
        const_cast<void*>(static_cast<const void*>(&send)));
}

// The one template held in RAM for the currently edited MIDI instrument.
// Defined in midi_cc_template.cpp; accessed by App and the UI.
extern CcTemplate& gCcTemplate;

}  // namespace ot
