// [I] Module effects in the Sample Editor: the image's per-instance effects
// (audio/inserts.h IEffect, the synth slot inserts) listed after the 17 stock
// effects (app/sample_fx.h) and run offline over a selection.
//
// The editor runs its own instance of an effect: state and work on the stack
// of run(), never the engine's (effectWindow() and the slot inserts stay
// untouched). Output length = input length (no tail), 44.1 kHz like the stock
// effects.
#pragma once

#include <cstdint>

#include "app/sample_fx.h"
#include "audio/inserts.h"

namespace ot {

namespace mod {
class ModuleHost;
}

namespace sfxmod {

// percent 0..100, called when it moved by 5 or more (and at 100).
using Progress = void (*)(void* ctx, int percent);

// Processes n frames through a fresh instance of fx (settings s, on): state
// and work zeroed, IEffect::reset, one silent block run and dropped (the
// effect starts fully wet instead of fading in from dry), then 128-frame
// blocks; the last partial block is padded with silence. Stereo: inL / inR
// to outL / outR in one pass. Mono (inR null): both sides get inL and outL
// gets their mean (outR unused). in and out may be the same buffers.
// Returns n.
uint32_t run(audio::IEffect& fx, const audio::EffectSettings& s, const int16_t* inL, const int16_t* inR, uint32_t n,
             int16_t* outL, int16_t* outR, Progress cb = nullptr, void* ctx = nullptr);

#if OT_SLOT_INSERTS
// Lists the host's effects after the stock ones (sfx::setExtra; module order,
// up to sfx::kMaxModuleFx, the image's compiled-in and card effects). Returns
// the count.
int build(mod::ModuleHost& host);
// The effect behind editor index fx (sfx::kEffectCount and up), or nullptr
// for a stock effect.
audio::IEffect* effectFor(int fx);
// The editor's parameter values of fx as the effect's stored settings
// (rounded and clamped to 0..max).
audio::EffectSettings settings(int fx, const float* params);
#endif

}  // namespace sfxmod
}  // namespace ot
