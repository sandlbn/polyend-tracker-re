#include "app/sample_fx_mod.h"

#include <cstring>

#include "audio/audio_tables.h"
#include "audio/dsp.h"
#include "modules/module.h"

namespace ot {
namespace sfxmod {

namespace {
constexpr uint32_t kRunBlock = audio::kBlock;   // IEffect::process takes kBlock frames

// float (+-1 full scale) -> int16, rounded to nearest (half a step added
// before toS16's truncation), saturated, NaN -> 0.
inline int16_t roundS16(float x) { return audio::toS16(x + (x >= 0.0f ? 0.5f / 32768.0f : -0.5f / 32768.0f)); }
}  // namespace

// The block buffers, state and work live in this one frame (~1.7 KB, main
// loop only): no static SRAM, and nothing shared with the audio engine.
__attribute__((noinline)) uint32_t run(audio::IEffect& fx, const audio::EffectSettings& s, const int16_t* inL,
                                       const int16_t* inR, uint32_t n, int16_t* outL, int16_t* outR, Progress cb,
                                       void* ctx) {
    float l[kRunBlock], r[kRunBlock];
    alignas(8) unsigned char state[audio::kEffectStateMax];
    alignas(8) unsigned char work[audio::kEffectWorkMax];
    std::memset(state, 0, sizeof(state));
    std::memset(work, 0, sizeof(work));
    void* w = fx.workBytes() ? work : nullptr;
    fx.reset(state, w);
    // One silent block first, dropped: the effect's fade-in from bypass
    // happens here, so the first frame of the selection is fully wet.
    std::memset(l, 0, sizeof(l));
    std::memset(r, 0, sizeof(r));
    fx.process(state, w, s, true, l, r, kRunBlock);
    const bool stereo = inR != nullptr && outR != nullptr;
    int last = 0;
    for (uint32_t done = 0; done < n;) {
        const uint32_t m = n - done < kRunBlock ? n - done : kRunBlock;
        const int16_t* a = inL + done;
        const int16_t* b = stereo ? inR + done : a;
        for (uint32_t i = 0; i < m; ++i) {
            l[i] = audio::s16ToF(a[i]);
            r[i] = audio::s16ToF(b[i]);
        }
        for (uint32_t i = m; i < kRunBlock; ++i) l[i] = r[i] = 0.0f;
        fx.process(state, w, s, true, l, r, kRunBlock);
        if (stereo) {
            for (uint32_t i = 0; i < m; ++i) {
                outL[done + i] = roundS16(l[i]);
                outR[done + i] = roundS16(r[i]);
            }
        } else {
            for (uint32_t i = 0; i < m; ++i) outL[done + i] = roundS16(0.5f * (l[i] + r[i]));
        }
        done += m;
        if (cb) {
            const int pct = int(uint64_t(done) * 100u / n);
            if (pct - last >= 5 || done == n) {
                last = pct;
                cb(ctx, pct);
            }
        }
    }
    return n;
}

#if OT_SLOT_INSERTS
namespace {
// The list asks the host on every call: no table, nothing in memory.
audio::IEffect* at(int k) { return mod::ModuleHost::instance().effectAt(k); }

const char* fxName(int k) {
    const audio::IEffect* e = at(k);
    return e ? e->name() : "";
}

int fxParams(int k) {
    const audio::IEffect* e = at(k);
    const int n = e ? e->paramCount() : 0;
    return n < 0 ? 0 : (n > audio::kEffectMaxParams ? audio::kEffectMaxParams : n);
}

sfx::ParamDesc fxParam(int k, int p) {
    if (p < 0 || p >= fxParams(k)) return sfx::ParamDesc{};
    const audio::EffectParam& ep = at(k)->param(p);
    // No "Off" in front of the first enum: offline the effect is always on.
    return sfx::ParamDesc{ep.label, 0.0f, float(ep.max), 1.0f, float(ep.def), ep.names ? sfx::kFmtLabel : sfx::kFmtInt,
                          ep.names};
}

constexpr sfx::ExtraFx kExtra = {&fxName, &fxParams, &fxParam};
}  // namespace

int build(mod::ModuleHost& host) {
    sfx::setExtra(&kExtra, host.effectCount());
    return sfx::effectCount() - sfx::kEffectCount;
}

audio::IEffect* effectFor(int fx) {
    return fx >= sfx::kEffectCount && fx < sfx::effectCount() ? at(fx - sfx::kEffectCount) : nullptr;
}

audio::EffectSettings settings(int fx, const float* params) {
    audio::EffectSettings s{};
    if (!effectFor(fx)) return s;
    const int n = sfx::paramCount(fx);
    for (int i = 0; i < n; ++i) {
        float v = params[i] + 0.5f;
        const float max = sfx::param(fx, i).max;
        if (v < 0.0f) v = 0.0f;
        if (v > max) v = max;
        s.v[i] = uint8_t(v);
    }
    return s;
}
#endif

}  // namespace sfxmod
}  // namespace ot
