// MIDI CC / SysEx templates and presets: the App side (load / assign / send /
// recall). Cold, non-audio code, kept out of app.cpp (which holds the audio
// callbacks and is built -O2); this file is built -Os with the rest of src/core/app.
#include <cstdio>
#include <cstring>

#include "app/app.h"
#include "app/midi_cc_template.h"
#include "formats/file_io.h"
#include "sequencer/seq_sink.h"

namespace ot {

namespace {
// A .ccmap / .ccpre read into scratch; larger files are rejected, not cut.
constexpr uint32_t kCcFileMax = 16384;

// Format a Patches/MIDI asset path: "Patches/MIDI/<stem><suffix>".
// Returns the number of bytes written (excluding NUL), or 0 if cap too small.
size_t formatMidiAssetPath(char* out, size_t cap, const char* stem, const char* suffix) {
    if (!out || cap == 0 || !stem || !suffix) return 0;
    int n = std::snprintf(out, cap, "Patches/MIDI/%s%s", stem, suffix);
    return n > 0 && size_t(n) < cap ? size_t(n) : 0;
}

// Build Patches/MIDI/<stem>/<presetName>.ccpre. Returns false if any argument
// is empty, the name holds a path separator, or the path would overflow `cap`.
bool formatPresetPath(char* out, size_t cap, const char* stem, const char* presetName) {
    if (!out || cap == 0 || !stem || !stem[0] || !presetName || !presetName[0]) return false;
    if (std::strpbrk(presetName, "/\\")) return false;
    const int n = std::snprintf(out, cap, "Patches/MIDI/%s/%s.ccpre", stem, presetName);
    return n > 0 && size_t(n) < cap;
}

// formatPresetPath() for a user-entered name: an optional ".ccpre" is dropped.
bool presetPathFromName(char* out, size_t cap, const char* stem, const char* name) {
    char cleanName[24];
    stripSuffixAsciiCI(name, ".ccpre", cleanName, sizeof(cleanName));
    return formatPresetPath(out, cap, stem, cleanName);
}
}  // namespace

const char* App::readCcFile(const char* path, uint32_t* got) {
    if (!mem_.scratch || mem_.scratchBytes <= kCcFileMax) return nullptr;
    if (jobBusy()) finishJob();
    *got = 0;
    // A file that fills the whole buffer may have been cut: reject it.
    if (readWholeFile(fs(), path, mem_.scratch, kCcFileMax, got) != FmtStatus::Ok || *got == 0 || *got >= kCcFileMax)
        return nullptr;
    return reinterpret_cast<const char*>(mem_.scratch);
}

// Internal helper: read Patches/MIDI/<stem>.ccmap into scratch and parse it.
// Returns false (and clears gCcTemplate) when the file is missing or malformed.
bool App::loadTemplateFile(const char* stem) {
    char cleanStem[64];
    stripSuffixAsciiCI(stem, ".ccmap", cleanStem, sizeof(cleanStem));

    char path[96];
    if (formatMidiAssetPath(path, sizeof(path), cleanStem, ".ccmap") == 0) {
        clearCcTemplate();
        return false;
    }

    uint32_t got = 0;
    const char* text = readCcFile(path, &got);
    if (!text || !parseCcTemplate(text, got, gCcTemplate)) {
        clearCcTemplate();
        return false;
    }
    return true;
}

bool App::loadCcTemplateForInstrument(const char* name) {
    const int ch = activeMidiChannel();
    if (ch < 0) { clearCcTemplate(); return false; }
    if (!name || !name[0] || std::strcmp(name, "Default") == 0) { clearCcTemplate(); return true; }

    // The per-channel stem is stored as-is; a name that would be cut could not
    // be found again by syncCcTemplateForCurrentInstrument().
    const size_t stemLen = std::strlen(name) - (endsWithAsciiCI(name, ".ccmap") ? 6 : 0);
    if (stemLen == 0 || stemLen >= kCcStemCap) return false;
    char cleanStem[kCcStemCap];
    stripSuffixAsciiCI(name, ".ccmap", cleanStem, sizeof(cleanStem));
    if (!loadTemplateFile(cleanStem)) return false;

    std::snprintf(midiChTemplate_[ch], sizeof(midiChTemplate_[ch]), "%s", cleanStem);
    midiChProgram_[ch] = 0xFF;   // a new synth: program Off until stepped
    gCcTemplate.ownerChannel = uint8_t(ch);   // published last: the sequencer reads it from the audio context
    loadedTemplateCh_ = uint8_t(ch);
    markProjectDirty();
    return true;
}

void App::clearCcTemplate() {
    const int ch = activeMidiChannel();
    if (ch >= 0) {
        midiChTemplate_[ch][0] = '\0';
        midiChProgram_[ch] = 0xFF;
    }
    resetCcTemplate(gCcTemplate);
    loadedTemplateCh_ = ch >= 0 ? uint8_t(ch) : uint8_t(0xFF);
    markProjectDirty();
}

void App::syncCcTemplateForCurrentInstrument() {
    const int ch = activeMidiChannel();
    if (ch < 0) return;
    if (loadedTemplateCh_ == uint8_t(ch)) return;   // fast path: already loaded

    // A failed load has already cleared the assignment (loadTemplateFile()).
    if (midiChTemplate_[ch][0] == '\0') resetCcTemplate(gCcTemplate);
    else if (loadTemplateFile(midiChTemplate_[ch])) gCcTemplate.ownerChannel = uint8_t(ch);   // published last (audio-context reader)
    loadedTemplateCh_ = uint8_t(ch);
}

const char* App::ccTemplateNameForChannel(uint8_t ch) const {
    if (ch >= 16) return "";
    return midiChTemplate_[ch];
}

uint8_t App::midiChProgram(uint8_t ch) const {
    if (ch >= 16) return 0xFF;
    return midiChProgram_[ch];
}

int App::activeMidiChannel() const {
    const uint8_t ci = currentInstrument();
    if (ci < kFirstMidiInstrument) return -1;
    const int ch = int(ci) - int(kFirstMidiInstrument);
    return (ch >= 0 && ch < 16) ? ch : -1;
}

bool App::sendCcSlot(uint8_t slot, uint8_t value) {
    const int ch = activeMidiChannel();
    if (ch < 0 || gCcTemplate.ownerChannel != uint8_t(ch)) return false;
    const uint8_t mask = uint8_t(cfg.midiOut & 3);
    return emitCcSlot(gCcTemplate, slot, uint8_t(ch), value, [&](const uint8_t* data, uint8_t len) {
        routeMidi(*hal_.midi, mask, data, len);
    });
}

bool App::stepProgram(int dir) {
    const int ch = activeMidiChannel();
    if (ch < 0 || !gCcTemplate.valid || gCcTemplate.ownerChannel != uint8_t(ch)) return false;
    uint8_t p = midiChProgram_[ch];
    if (p > 127) p = dir < 0 ? 0 : 127;
    p = uint8_t((p + (dir < 0 ? 127 : 1)) & 0x7F);
    midiChProgram_[ch] = p;
    const uint8_t msg[2] = {uint8_t(0xC0 | ch), p};
    routeMidi(*hal_.midi, uint8_t(cfg.midiOut & 3), msg, 2);
    return true;
}

// Shared helper: validate preset name, resolve path, and check preconditions.
// Returns true on success with `path` filled in; false otherwise.
bool App::resolveActivePreset(const char* name, char* path, size_t cap) {
    if (!name || !name[0] || !gCcTemplate.valid) return false;
    const int ch = activeMidiChannel();
    if (ch < 0 || gCcTemplate.ownerChannel != uint8_t(ch)) return false;
    const char* stem = midiChTemplate_[ch];
    if (!stem[0]) return false;
    return presetPathFromName(path, cap, stem, name);
}

bool App::saveCcPreset(const char* name) {
    char path[128];
    if (!resolveActivePreset(name, path, sizeof(path))) return false;

    if (!mem_.scratch || mem_.scratchBytes <= kCcFileMax) return false;
    if (jobBusy()) finishJob();

    char* buf = reinterpret_cast<char*>(mem_.scratch);
    const size_t n = formatCcPreset(gCcTemplate, midiChTemplate_[activeMidiChannel()], buf, kCcFileMax);
    if (n == 0) return false;

    // mkdir is single-level: Patches, Patches/MIDI, then the template folder.
    IStorage& f = fs();
    if (!f.mkdir("Patches") || !f.mkdir("Patches/MIDI")) return false;
    // Slice path in-place at the last '/' to get the template folder.
    char* slash = std::strrchr(path, '/');
    if (slash) *slash = '\0';
    if (!f.mkdir(path)) return false;
    if (slash) *slash = '/';

    // Write beside the target and rename, so a failed write keeps the old preset.
    char tmpPath[136];
    std::snprintf(tmpPath, sizeof(tmpPath), "%s.tmp", path);
    if (writeWholeFile(f, tmpPath, reinterpret_cast<const uint8_t*>(buf), uint32_t(n)) != FmtStatus::Ok) {
        f.remove(tmpPath);
        return false;
    }
    // FatFs f_rename() refuses an existing target: replace it and retry.
    if (!f.rename(tmpPath, path)) {
        if (!f.exists(path) || !f.remove(path) || !f.rename(tmpPath, path)) {
            f.remove(tmpPath);
            return false;
        }
    }
    markProjectDirty();
    return true;
}

bool App::ccPresetExists(const char* name) {
    char path[128];
    return resolveActivePreset(name, path, sizeof(path)) && fs().exists(path);
}

bool App::loadCcPreset(const char* name) {
    char path[128];
    if (!resolveActivePreset(name, path, sizeof(path))) return false;

    const int ch = activeMidiChannel();
    const char* stem = midiChTemplate_[ch];

    uint32_t got = 0;
    const char* text = readCcFile(path, &got);
    CcPreset parsed;
    if (!text || !parseCcPreset(text, got, parsed)) return false;

    // A preset belongs to the template it was saved for.
    if (!eqAsciiCI(parsed.name, stem)) return false;

    for (int i = 0; i < kCcTemplateMaxSlots; ++i) {
        if (parsed.has(i) && gCcTemplate.slots[i].valid)
            gCcTemplate.values[i] = parsed.values[i];
    }
    markProjectDirty();

    startCcRecall(uint8_t(ch));
    return true;
}

void App::startCcRecall(uint8_t ch, uint8_t initialDelay) {
    recall_ = CcRecallState{};
    recall_.active = true;
    recall_.ch = ch;
    recall_.nextSlot = 0;
    // Debounce (~2 ticks / ~15 ms) before transmitting slot 0 so rapid
    // preset scrolling cancels intermediate streams before flooding DIN MIDI.
    recall_.waitTicks = initialDelay;
}

void App::tickCcRecall() {
    if (!recall_.active) return;
    if (activeMidiChannel() != int(recall_.ch) || !hasCcTemplate()) {
        recall_.active = false;
        return;
    }
    if (recall_.waitTicks > 0) {
        --recall_.waitTicks;
        return;
    }

    // Parameter sweep: transmit up to 2 valid slots per tick.
    int sent = 0;
    while (recall_.nextSlot < kCcTemplateMaxSlots && sent < 2) {
        const uint8_t s = recall_.nextSlot++;
        const CcSlot& slot = gCcTemplate.slots[s];
        if (!slot.valid) continue;
        if (slot.flags & 0x01) continue;   // skip_recall
        // One SysEx slot per tick, up to 2 native CC slots.
        sent += slot.mode == CcSlotMode::Cc ? 1 : 2;
        sendCcSlot(s, gCcTemplate.values[s]);
    }

    if (recall_.nextSlot >= kCcTemplateMaxSlots)
        recall_.active = false;
    else
        recall_.waitTicks = 1;   // ~5-10 ms gap
}

}  // namespace ot
