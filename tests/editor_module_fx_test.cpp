// [I] Module effects in the Sample Editor (app/sample_fx_mod.*): the image's
// per-instance effects listed after the 17 stock effects, run offline over
// the selection (a fresh instance, one silent block first, 128-frame blocks,
// the length kept), with the stock apply / undo / preview behaviour.
#include <cmath>
#include <cstdio>
#include <cstring>
#include <vector>

#include "test.h"
#include "ui_fakes.h"

#include "app/sample_fx.h"
#include "app/sample_fx_mod.h"
#include "audio/audio_tables.h"
#include "audio/dsp.h"
#include "audio/inserts.h"
#include "formats/wav.h"
#include "modules/module.h"
#include "ui/screens.h"

using namespace ot;

namespace {
EditorScreen& ed(Harness& h) { return *static_cast<EditorScreen*>(h.app->ui.screen(kModEditor)); }

std::vector<int16_t> noise(uint32_t frames, uint32_t seed, int amp = 12000) {
    std::vector<int16_t> s(frames);
    uint32_t x = seed;
    for (uint32_t i = 0; i < frames; ++i) {
        x = x * 1103515245u + 12345u;
        s[i] = int16_t(int((x >> 16) % uint32_t(2 * amp + 1)) - amp);
    }
    return s;
}

std::vector<int16_t> addNoise(Harness& h, const char* path, uint32_t frames) {
    std::vector<int16_t> s = noise(frames, 12345);
    std::vector<uint8_t> out(frames * 2 + 64);
    out.resize(wavEncode(s.data(), frames, 1, out.data(), out.size()));
    h.fs.files[path] = out;
    return s;
}

std::vector<int16_t> slot0(App& a) { return std::vector<int16_t>(a.bank.left(0), a.bank.left(0) + a.bank.frames(0)); }

#if OT_SLOT_INSERTS
// A stereo sample straight into the bank (planar L then R), as from a .pti.
void addStereo(Harness& h, const std::vector<int16_t>& l, const std::vector<int16_t>& r) {
    App& a = *h.app;
    const uint32_t frames = uint32_t(l.size());
    int16_t* t = a.bank.tail();
    std::memcpy(t, l.data(), frames * sizeof(int16_t));
    std::memcpy(t + frames, r.data(), frames * sizeof(int16_t));
    a.bank.commitTail(0, frames, true);
    a.instruments[0].setDefault();
    std::snprintf(a.instruments[0].name, sizeof(a.instruments[0].name), "stereo");
    a.instruments[0].lengthFrames = frames;
    a.instrPresent[0] = true;
}

int16_t roundS16(float x) { return audio::toS16(x + (x >= 0.0f ? 0.5f / 32768.0f : -0.5f / 32768.0f)); }

// The bare effect by hand: fresh state, reset, one silent block dropped, then
// 128-frame blocks (the last padded with silence); float output per side.
void bare(audio::IEffect& fx, const audio::EffectSettings& s, const int16_t* inL, const int16_t* inR, uint32_t n,
          std::vector<float>* outL, std::vector<float>* outR, bool prime = true) {
    alignas(8) unsigned char state[audio::kEffectStateMax] = {};
    alignas(8) unsigned char work[audio::kEffectWorkMax] = {};
    void* w = fx.workBytes() ? work : nullptr;
    fx.reset(state, w);
    float l[audio::kBlock] = {}, r[audio::kBlock] = {};
    if (prime) fx.process(state, w, s, true, l, r, audio::kBlock);
    outL->assign(n, 0.0f);
    outR->assign(n, 0.0f);
    for (uint32_t d = 0; d < n; d += audio::kBlock) {
        for (uint32_t i = 0; i < audio::kBlock; ++i) {
            l[i] = d + i < n ? float(inL[d + i]) / 32768.0f : 0.0f;
            r[i] = d + i < n ? float(inR[d + i]) / 32768.0f : 0.0f;
        }
        fx.process(state, w, s, true, l, r, audio::kBlock);
        for (uint32_t i = 0; i < audio::kBlock && d + i < n; ++i) {
            (*outL)[d + i] = l[i];
            (*outR)[d + i] = r[i];
        }
    }
}

// Editor index of the module effect with this id, or -1.
int indexOf(const char* id) {
    for (int i = sfx::kEffectCount; i < sfx::effectCount(); ++i)
        if (std::strncmp(sfxmod::effectFor(i)->id(), id, 4) == 0) return i;
    return -1;
}

// Some effect of the image with parameters (the first; Drive on Full).
int firstModuleFx() {
    sfxmod::build(mod::ModuleHost::instance());
    return sfx::effectCount() > sfx::kEffectCount ? sfx::kEffectCount : -1;
}

// A sample in slot 0, the editor open on module effect fx.
EditorScreen& openOn(Harness& h, int fx) {
    App& a = *h.app;
    a.setCurrentInstrument(0);
    h.tap(btn::SampleEditor);
    EditorScreen& e = ed(h);
    h.tap(btn::F8);   // focus the list
    for (int i = 0; i < fx; ++i) h.tap(btn::Down);
    CHECK_EQ(e.effect, fx);
    return e;
}
#endif
}  // namespace

#if OT_SLOT_INSERTS

TEST(sfxmod_lists_the_image_effects_after_the_stock_ones) {
    mod::ModuleHost& host = mod::ModuleHost::instance();
    const int n = sfxmod::build(host);
    CHECK(n > 0);
    CHECK_EQ(n, host.effectCount());   // room for every effect of the image
    CHECK(n <= sfx::kMaxModuleFx);
    CHECK_EQ(sfx::effectCount(), sfx::kEffectCount + n);
    CHECK_STR(sfx::effectName(16), "Fade Out");   // the stock list first, unchanged
    CHECK(sfxmod::effectFor(16) == nullptr);
    for (int k = 0; k < n; ++k) {
        CHECK(sfxmod::effectFor(sfx::kEffectCount + k) == host.effectAt(k));
        CHECK_STR(sfx::effectName(sfx::kEffectCount + k), host.effectAt(k)->name());
    }
    CHECK(sfxmod::effectFor(sfx::kEffectCount + n) == nullptr);
#if defined(OT_MOD_PHSR)
    CHECK(indexOf("PHAS") >= sfx::kEffectCount);
#endif
}

TEST(sfxmod_params_follow_the_effect_table) {
    const int n = sfxmod::build(mod::ModuleHost::instance());
    for (int k = 0; k < n; ++k) {
        const int fx = sfx::kEffectCount + k;
        const audio::IEffect& e = *sfxmod::effectFor(fx);
        CHECK_EQ(sfx::paramCount(fx), e.paramCount());
        float p[sfx::kMaxParams];
        sfx::defaults(fx, p);
        const audio::EffectSettings def = audio::effectDefaults(e);
        const audio::EffectSettings s = sfxmod::settings(fx, p);
        for (int i = 0; i < e.paramCount(); ++i) {
            const audio::EffectParam& ep = e.param(i);
            const sfx::ParamDesc& pd = sfx::param(fx, i);
            CHECK_STR(pd.name, ep.label);
            CHECK_NEAR(pd.min, 0, 0);
            CHECK_NEAR(pd.max, ep.max, 0);
            CHECK_NEAR(pd.step, 1, 0);
            CHECK_NEAR(p[i], ep.def, 0);
            CHECK_EQ(int(s.v[i]), int(def.v[i]));
            CHECK_EQ(int(pd.fmt), int(ep.names ? sfx::kFmtLabel : sfx::kFmtInt));
            // The first enum value is the effect's own (no "Off" in front).
            char v[24];
            sfx::formatParam(fx, i, 0.0f, v, sizeof(v));
            if (ep.names) CHECK_STR(v, ep.names[0]);
            else CHECK_STR(v, "0");
            CHECK_NEAR(sfx::clampParam(fx, i, float(ep.max) + 7.0f), ep.max, 0);
            CHECK_NEAR(sfx::clampParam(fx, i, -3.0f), 0, 0);
        }
        // Editor values round to the stored bytes, clamped.
        p[0] = 0.6f;
        CHECK_EQ(int(sfxmod::settings(fx, p).v[0]), 1);
        p[0] = 1000.0f;
        CHECK_EQ(int(sfxmod::settings(fx, p).v[0]), int(e.param(0).max));
    }
}

TEST(sfxmod_run_equals_the_bare_effect_in_blocks) {
    const int n = sfxmod::build(mod::ModuleHost::instance());
    const uint32_t frames = 1000;
    const auto l = noise(frames, 1, 9000), r = noise(frames, 2, 9000);
    for (int k = 0; k < n; ++k) {
        audio::IEffect& e = *sfxmod::effectFor(sfx::kEffectCount + k);
        audio::EffectSettings s = audio::effectDefaults(e);
        for (int i = 0; i < e.paramCount(); ++i)
            if (!e.param(i).names) s.v[i] = uint8_t(e.param(i).max * 3 / 4);
        std::vector<int16_t> oL(frames), oR(frames);
        CHECK_EQ(sfxmod::run(e, s, l.data(), r.data(), frames, oL.data(), oR.data()), frames);
        std::vector<float> fL, fR;
        bare(e, s, l.data(), r.data(), frames, &fL, &fR);
        int bad = 0;
        for (uint32_t i = 0; i < frames; ++i) bad += oL[i] != roundS16(fL[i]) || oR[i] != roundS16(fR[i]);
        CHECK_EQ(bad, 0);
        // In place gives the same.
        std::vector<int16_t> pL = l, pR = r;
        sfxmod::run(e, s, pL.data(), pR.data(), frames, pL.data(), pR.data());
        CHECK(pL == oL);
        CHECK(pR == oR);
    }
}

TEST(sfxmod_first_frame_is_fully_wet) {
    sfxmod::build(mod::ModuleHost::instance());
    const int fx = indexOf("DRIV");
    if (fx < 0) return;   // no Drive in this image
    audio::IEffect& e = *sfxmod::effectFor(fx);
    audio::EffectSettings s = audio::effectDefaults(e);
    s.v[1] = 90;   // Drive
    // A sine with a 32-frame period: blocks 0 and 2 see the same input.
    const uint32_t frames = 3 * audio::kBlock;
    std::vector<int16_t> in(frames);
    for (uint32_t i = 0; i < frames; ++i) in[i] = int16_t(16000.0 * std::sin(double(i) * 2.0 * 3.14159265358979 / 32.0));
    std::vector<int16_t> oL(frames), oR(frames);
    sfxmod::run(e, s, in.data(), in.data(), frames, oL.data(), oR.data());
    int worst = 0, wet = 0;
    for (uint32_t i = 0; i < audio::kBlock; ++i) {
        const int d = std::abs(oL[i] - oL[2 * audio::kBlock + i]);
        worst = d > worst ? d : worst;
        wet = std::abs(oL[i] - in[i]) > wet ? std::abs(oL[i] - in[i]) : wet;
    }
    CHECK(wet > 1000);   // the drive is heard ...
    CHECK(worst <= 8);   // ... from the first frame as later on
    // Without the silent block the first block would still fade in from dry.
    std::vector<float> fL, fR;
    bare(e, s, in.data(), in.data(), frames, &fL, &fR, false);
    CHECK(std::abs(roundS16(fL[0]) - oL[0]) + std::abs(roundS16(fL[4]) - oL[4]) > 0);
}

TEST(sfxmod_mono_is_the_mean_of_both_sides) {
    const int n = sfxmod::build(mod::ModuleHost::instance());
    const uint32_t frames = 700;
    const auto x = noise(frames, 3, 10000);
    for (int k = 0; k < n; ++k) {
        audio::IEffect& e = *sfxmod::effectFor(sfx::kEffectCount + k);
        const audio::EffectSettings s = audio::effectDefaults(e);
        std::vector<int16_t> m(frames + 1, 777);
        CHECK_EQ(sfxmod::run(e, s, x.data(), nullptr, frames, m.data(), nullptr), frames);
        std::vector<float> fL, fR;
        bare(e, s, x.data(), x.data(), frames, &fL, &fR);
        int bad = 0;
        for (uint32_t i = 0; i < frames; ++i) bad += m[i] != roundS16(0.5f * (fL[i] + fR[i]));
        CHECK_EQ(bad, 0);
        CHECK_EQ(m[frames], 777);
    }
}

TEST(sfxmod_partial_last_block) {
    const int n = sfxmod::build(mod::ModuleHost::instance());
    const uint32_t frames = 2 * audio::kBlock + 44;
    const auto l = noise(frames, 4, 8000), r = noise(frames, 5, 8000);
    for (int k = 0; k < n; ++k) {
        audio::IEffect& e = *sfxmod::effectFor(sfx::kEffectCount + k);
        const audio::EffectSettings s = audio::effectDefaults(e);
        std::vector<int16_t> oL(frames + 16, 555), oR(frames + 16, 555);
        sfxmod::run(e, s, l.data(), r.data(), frames, oL.data(), oR.data());
        std::vector<float> fL, fR;
        bare(e, s, l.data(), r.data(), frames, &fL, &fR);   // padded with silence
        int bad = 0;
        for (uint32_t i = 2 * audio::kBlock; i < frames; ++i) bad += oL[i] != roundS16(fL[i]) || oR[i] != roundS16(fR[i]);
        CHECK_EQ(bad, 0);
        for (uint32_t i = frames; i < frames + 16; ++i) bad += oL[i] != 555 || oR[i] != 555;
        CHECK_EQ(bad, 0);   // nothing written past the selection
    }
}

TEST(sfxmod_keeps_the_length) {
    const int n = sfxmod::build(mod::ModuleHost::instance());
    CHECK(n > 0);
    audio::IEffect& e = *sfxmod::effectFor(sfx::kEffectCount);
    const audio::EffectSettings s = audio::effectDefaults(e);
    const uint32_t lens[] = {1, 127, 128, 129, 1000};
    for (uint32_t len : lens) {
        const auto x = noise(len, len, 9000);
        std::vector<int16_t> o(len + 4, 99);
        int calls = 0, last = -1;
        struct P {
            int* calls;
            int* last;
        } pc{&calls, &last};
        CHECK_EQ(sfxmod::run(e, s, x.data(), nullptr, len, o.data(), nullptr,
                             [](void* c, int pct) {
                                 auto* q = static_cast<P*>(c);
                                 ++*q->calls;
                                 *q->last = pct;
                             },
                             &pc),
                 len);
        CHECK_EQ(o[len], 99);
        CHECK_EQ(last, 100);   // the progress ends at 100
        CHECK(calls <= 21);
    }
    std::vector<int16_t> o(4, 99);
    CHECK_EQ(sfxmod::run(e, s, o.data(), nullptr, 0, o.data(), nullptr), 0u);
    CHECK_EQ(o[0], 99);
}

TEST(editor_module_effect_applies_to_the_selection_and_undoes) {
    Harness h;
    App& a = *h.app;
    const auto src = addNoise(h, "n.wav", 30000);
    CHECK(a.importSample("n.wav", 0));
    const int fx = firstModuleFx();
    CHECK(fx >= 0);
    if (fx < 0) return;
    EditorScreen& e = openOn(h, fx);
    CHECK_STR(a.ui.bar.label[5].top, "Select");   // parameters first, as the stock effects with some
    e.startM = 32768;
    h.tap(btn::F6);   // page 2
    CHECK_EQ(e.page, 2);
    CHECK_STR(a.ui.bar.label[0].top, sfxmod::effectFor(fx)->param(0).label);
    CHECK_STR(a.ui.bar.label[7].top, "Apply");
    h.tap(btn::F8);   // Apply
    CHECK_EQ(e.page, 1);
    CHECK(e.undoAvail);
    const auto now = slot0(a);
    CHECK_EQ(now.size(), src.size());
    const uint32_t s0 = uint32_t(uint64_t(32768) * 30000 / 65535);
    float p[sfx::kMaxParams];
    sfx::defaults(fx, p);
    std::vector<int16_t> want(src.begin() + s0, src.end());
    sfxmod::run(*sfxmod::effectFor(fx), sfxmod::settings(fx, p), want.data(), nullptr, uint32_t(want.size()), want.data(),
                nullptr);
    CHECK(std::equal(src.begin(), src.begin() + s0, now.begin()));   // before the selection: untouched
    CHECK(std::equal(want.begin(), want.end(), now.begin() + s0));
    CHECK(want != std::vector<int16_t>(src.begin() + s0, src.end()));
    h.tap(btn::F4);   // undo
    CHECK(slot0(a) == src);
    CHECK(!e.undoAvail);
}

TEST(editor_module_effect_stereo_processes_both_channels_together) {
    Harness h;
    App& a = *h.app;
    const uint32_t frames = 20000;
    const auto l = noise(frames, 7), r = noise(frames, 8);
    addStereo(h, l, r);
    int fx = firstModuleFx();
    if (indexOf("PHAS") >= 0) fx = indexOf("PHAS");   // Spread: the sides differ through one LFO
    CHECK(fx >= 0);
    if (fx < 0) return;
    EditorScreen& e = openOn(h, fx);
    e.endM = 32767;
    CHECK(e.apply());
    CHECK(a.bank.stereo(0));
    CHECK_EQ(a.bank.frames(0), frames);
    const uint32_t s1 = uint32_t(uint64_t(32767) * frames / 65535);
    float p[sfx::kMaxParams];
    sfx::defaults(fx, p);
    std::vector<int16_t> wl(l.begin(), l.begin() + s1), wr(r.begin(), r.begin() + s1);
    sfxmod::run(*sfxmod::effectFor(fx), sfxmod::settings(fx, p), wl.data(), wr.data(), s1, wl.data(), wr.data());
    const int16_t* L = a.bank.left(0);
    const int16_t* R = a.bank.right(0);
    CHECK(std::equal(wl.begin(), wl.end(), L));
    CHECK(std::equal(wr.begin(), wr.end(), R));
    CHECK(std::equal(l.begin() + s1, l.end(), L + s1));   // after the selection: untouched
    CHECK(std::equal(r.begin() + s1, r.end(), R + s1));
    h.tap(btn::F4);
    CHECK(std::equal(l.begin(), l.end(), a.bank.left(0)));
    CHECK(std::equal(r.begin(), r.end(), a.bank.right(0)));
}

TEST(editor_module_effect_list_plays_the_plain_selection) {
    Harness h;
    App& a = *h.app;
    const auto src = addNoise(h, "n.wav", 30000);
    CHECK(a.importSample("n.wav", 0));
    const int fx = firstModuleFx();
    CHECK(fx >= 0);
    if (fx < 0) return;
    EditorScreen& e = openOn(h, fx);
    CHECK_EQ(e.page, 1);
    h.push(InputEvent::kPadDown, 5);
    h.run(10);
    CHECK(a.engine.previewBufferActive());
    CHECK(a.engine.previewBufferLeft() == a.bank.data(0));   // the sample itself
    CHECK_EQ(e.previewState, 0);
    h.push(InputEvent::kPadUp, 5);
    h.run(10);
    CHECK(!a.engine.previewBufferActive());
    CHECK(slot0(a) == src);
}

TEST(editor_module_effect_page_two_plays_processed) {
    Harness h;
    App& a = *h.app;
    const auto src = addNoise(h, "n.wav", 30000);
    CHECK(a.importSample("n.wav", 0));
    const int fx = firstModuleFx();
    CHECK(fx >= 0);
    if (fx < 0) return;
    EditorScreen& e = openOn(h, fx);
    h.tap(btn::F6);
    CHECK_EQ(e.page, 2);
    h.push(InputEvent::kPadDown, 5);
    h.run(10);
    CHECK(a.engine.previewBufferActive());
    CHECK(a.engine.previewBufferLeft() != a.bank.data(0));   // the processed copy
    CHECK(a.engine.previewBufferRight() == nullptr);
    CHECK_EQ(e.previewState, 1);
    float p[sfx::kMaxParams];
    sfx::defaults(fx, p);
    std::vector<int16_t> want = src;
    sfxmod::run(*sfxmod::effectFor(fx), sfxmod::settings(fx, p), want.data(), nullptr, uint32_t(want.size()), want.data(),
                nullptr);
    CHECK(std::equal(want.begin(), want.end(), a.engine.previewBufferLeft()));
    h.push(InputEvent::kPadUp, 5);
    h.run(10);
    CHECK(slot0(a) == src);   // heard, not applied
    CHECK(!e.undoAvail);
}

TEST(editor_module_effect_param_change_reprocesses) {
    Harness h;
    App& a = *h.app;
    const auto src = addNoise(h, "n.wav", 20000);
    CHECK(a.importSample("n.wav", 0));
    const int fx = firstModuleFx();
    CHECK(fx >= 0);
    if (fx < 0) return;
    EditorScreen& e = openOn(h, fx);
    h.tap(btn::F6);
    h.tap(btn::F2);   // the second parameter (a number on every effect so far)
    CHECK_EQ(e.paramFocus, 1);
    h.tap(btn::F7);   // Preview
    CHECK_EQ(e.previewState, 1);
    const std::vector<int16_t> first(a.engine.previewBufferLeft(), a.engine.previewBufferLeft() + src.size());
    h.tap(btn::F7);   // Stop
    const int before = int(sfxmod::settings(fx, e.row()).v[1]);
    h.enc(int8_t(before > 50 ? -40 : 40));
    CHECK_EQ(e.previewState, 0);
    char v[24];
    sfxmod::effectFor(fx)->valueText(1, sfxmod::settings(fx, e.row()).v[1], v, sizeof(v));
    CHECK_STR(a.ui.bar.label[1].bottom, v);   // the slot insert page's value text
    h.tap(btn::F7);
    CHECK_EQ(e.previewState, 1);
    std::vector<int16_t> want = src;
    sfxmod::run(*sfxmod::effectFor(fx), sfxmod::settings(fx, e.row()), want.data(), nullptr, uint32_t(want.size()),
                want.data(), nullptr);
    CHECK(std::equal(want.begin(), want.end(), a.engine.previewBufferLeft()));
    CHECK(want != first);
}

TEST(editor_module_effect_full_memory_plays_plain) {
    Harness h(true, 31000);
    App& a = *h.app;
    const auto src = addNoise(h, "n.wav", 30000);
    CHECK(a.importSample("n.wav", 0));
    CHECK(a.bank.freeSamples() < 30000);
    const int fx = firstModuleFx();
    CHECK(fx >= 0);
    if (fx < 0) return;
    EditorScreen& e = openOn(h, fx);
    e.startM = 32767;
    h.tap(btn::F6);   // page 2: pads would play the processed preview
    h.push(InputEvent::kPadDown, 5);
    h.run(10);
    CHECK(!a.ui.askOpen());
    CHECK(a.engine.previewBufferActive());
    CHECK(a.engine.previewBufferLeft() == a.bank.data(0) + uint32_t(uint64_t(32767) * 30000 / 65535));
    h.push(InputEvent::kPadUp, 5);
    h.run(10);
    CHECK(!e.preview());
    CHECK_STR(a.ui.askText(), "Not enough free sample memory");
    h.tap(btn::F8);
    CHECK(!e.apply());
    CHECK_STR(a.ui.askText(), "Not enough free sample memory");
    h.tap(btn::F8);
    CHECK(slot0(a) == src);
}

TEST(editor_list_reaches_the_last_module_effect) {
    Harness h;
    App& a = *h.app;
    addNoise(h, "n.wav", 10000);
    CHECK(a.importSample("n.wav", 0));
    a.setCurrentInstrument(0);
    h.tap(btn::SampleEditor);
    EditorScreen& e = ed(h);
    const int last = sfx::effectCount() - 1;
    CHECK(last > 16);
    h.tap(btn::F8);   // focus the list
    for (int i = 0; i < 20; ++i) h.enc(5);
    CHECK_EQ(e.effect, last);
    h.tap(btn::F8);
    h.tap(btn::Down);
    CHECK_EQ(e.effect, last);   // the end of the list
    char row[24];
    std::snprintf(row, sizeof(row), "*%s", sfx::effectName(last));
    a.ui.dirty();
    h.run(30);
    CHECK(h.disp.lastHasText(row));
    CHECK_STR(a.ui.bar.label[6].bottom, sfx::effectName(last));
    // Back up into the stock effects.
    for (int i = 0; i <= last - 16; ++i) h.tap(btn::Up);
    CHECK_EQ(e.effect, 15);
    a.ui.dirty();
    h.run(30);
    CHECK(h.disp.lastHasText("Fade In"));
}

namespace {
// Card-style effects the profile does not declare: a gain of v[0] / 100.
class GainFx final : public audio::IEffect {
public:
    char id_[5] = {};
    char name_[9] = {};
    const char* id() const override { return id_; }
    const char* name() const override { return name_; }
    uint32_t stateBytes() const override { return 0; }
    int paramCount() const override { return 1; }
    const audio::EffectParam& param(int) const override {
        static const audio::EffectParam p = {"Gain", 100, 50, nullptr};
        return p;
    }
    bool process(void*, void*, const audio::EffectSettings& s, bool, float* l, float* r, uint32_t n) override {
        for (uint32_t i = 0; i < n; ++i) {
            l[i] *= float(s.v[0]) * 0.01f;
            r[i] *= float(s.v[0]) * 0.01f;
        }
        return true;
    }
};
GainFx gGain[16];
class GainModule final : public mod::IModule {
public:
    GainModule(const char* id, int first, int n) : first_(first), n_(n) {
        std::memcpy(info_.id, id, 5);
        info_.api = mod::kModuleApi;
        info_.version = 100;
        info_.name = "Gains";
        info_.caps = mod::kCapEffect;
        info_.maxUnits = 1;
    }
    const mod::ModuleInfo& info() const override { return info_; }
    bool attach(mod::ModuleHost&) override { return true; }
    audio::IEffect* effect(int i) override { return i >= 0 && i < n_ ? &gGain[first_ + i] : nullptr; }

private:
    mod::ModuleInfo info_ = {};
    int first_, n_;
};
GainModule gGainA("TGA1", 0, 5), gGainB("TGB1", 5, 11);
}  // namespace

// Card effects the profile does not declare are listed too, up to 16 module
// effects; the list reaches the last one, and each keeps its own values.
TEST(editor_lists_undeclared_card_effects_up_to_16) {
    for (int i = 0; i < 16; ++i) {
        const char d[3] = {char('0' + i / 10), char('0' + i % 10), 0};
        std::snprintf(gGain[i].id_, sizeof(gGain[i].id_), "TG%s", d);
        std::snprintf(gGain[i].name_, sizeof(gGain[i].name_), "Gain%s", d);
    }
    mod::ModuleHost& host = mod::ModuleHost::instance();
    host.init();
    const int base = host.effectCount();
    CHECK(base + 5 <= sfx::kMaxModuleFx);
    CHECK(host.addForTest(gGainA));
    Harness h;
    App& a = *h.app;
    const auto src = addNoise(h, "n.wav", 10000);
    CHECK(a.importSample("n.wav", 0));
    a.setCurrentInstrument(0);
    h.tap(btn::SampleEditor);
    EditorScreen& e = ed(h);
    CHECK_EQ(sfx::effectCount(), sfx::kEffectCount + base + 5);
    h.tap(btn::F8);
    for (int i = 0; i < 20; ++i) h.enc(5);
    CHECK_EQ(e.effect, sfx::effectCount() - 1);
    CHECK_STR(sfx::effectName(e.effect), "Gain04");
    // Its own value, kept while another effect is chosen.
    h.tap(btn::F6);
    h.enc(-30);   // Gain 50 -> 20
    CHECK_STR(a.ui.bar.label[0].bottom, "20");
    h.tap(btn::F6);   // back to the list
    h.tap(btn::Up);
    h.tap(btn::F6);
    CHECK_STR(a.ui.bar.label[0].bottom, "50");   // Gain03 at its default
    h.tap(btn::F6);
    h.tap(btn::Down);
    h.tap(btn::F6);
    CHECK_STR(a.ui.bar.label[0].bottom, "20");
    h.tap(btn::F8);   // Apply: x 0.2
    const auto now = slot0(a);
    for (uint32_t i = 0; i < 10000; i += 501) CHECK(std::abs(now[i] - int(std::lround(src[i] * 0.2f))) <= 1);
    // More than 16 module effects: the first 16 are listed.
    CHECK(host.addForTest(gGainB));
    CHECK(host.effectCount() > sfx::kMaxModuleFx);
    h.tap(btn::Pattern);
    h.tap(btn::SampleEditor);
    CHECK_EQ(sfx::effectCount(), sfx::kEffectCount + sfx::kMaxModuleFx);
    h.tap(btn::F8);
    for (int i = 0; i < 20; ++i) h.enc(5);
    CHECK_EQ(e.effect, sfx::kEffectCount + sfx::kMaxModuleFx - 1);
    CHECK_STR(sfx::effectName(e.effect), host.effectAt(sfx::kMaxModuleFx - 1)->name());
    host.removeLoaded(gGainB);
    host.removeLoaded(gGainA);
}

#else

TEST(editor_without_effect_modules_has_17) {
    Harness h;
    App& a = *h.app;
    addNoise(h, "n.wav", 10000);
    CHECK(a.importSample("n.wav", 0));
    a.setCurrentInstrument(0);
    h.tap(btn::SampleEditor);
    EditorScreen& e = ed(h);
    CHECK_EQ(sfx::effectCount(), 17);
    CHECK_EQ(sfx::kMaxEffects, 17);
    h.tap(btn::F8);
    for (int i = 0; i < 10; ++i) h.enc(5);
    CHECK_EQ(e.effect, 16);
    CHECK_STR(sfx::effectName(17), "Normalizer");   // past the end: the first, as before
    CHECK(slot0(a).size() == 10000);
}

#endif
