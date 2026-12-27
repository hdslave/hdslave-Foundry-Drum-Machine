// A drum's own sound file (SP-16 edition): what the reader in wave_file.h hands to the engine, and the part of a
// voice that plays it. Nothing here opens a file, allocates or waits.
//
// The file joins the voice before its shared chain, so Drive, Filter, Gate, Choke, the sends and the side chain
// treat it as they treat the circuit. Wave Mix layers the two: 0 % the circuit alone, 50 % both at full, 100 % the
// file alone, and then the circuit is not run at all.
//
// Start, Reverse, Tune and Decay are read at the hit. Mix, Level and a Tune LFO move while the file plays, once a
// control tick, so the sound is the same whatever the host's block sizes.
#pragma once

#include "dsp.h"
#include "params.h"

#include <algorithm>
#include <cmath>
#include <cstdint>

namespace foundry
{
// One file in mono at the engine's rate. It never changes once the engine has it. Two frames of silence lie on each
// side of the sound, so the interpolation reads nothing else.
struct Wave
{
    static constexpr uint32_t guard = 2;
    const int16_t* data = nullptr;
    uint32_t frames = 0;
};
// What the main thread hands over to take a drum's file away.
inline constexpr Wave noWave {};

// What the sample rate makes of the file's times. Worked out by Engine::prepare.
struct WaveRates
{
    float rate = 48000.0f;
    float ease = 0.0f;  // a jump in the file fades over 2 ms, a sample at a time
    float glide = 1.0f; // Mix and Level reach a new setting in about 10 ms, a tick at a time
    void set (float hz)
    {
        rate = hz;
        ease = std::exp (-1.0f / (0.002f * hz));
        glide = 1.0f - std::exp (-(float) ticks / (0.004f * hz));
    }
    static constexpr int ticks = 16;
};

struct WaveVoice
{
    const Wave* wave = nullptr; // what plays, null once it has run out
    bool layered = false;       // the voice has anything to do here
    bool own = false;           // the drum had a file at this hit
    bool circuit = true;        // the voice's circuit sounds in this hit
    bool edge = false;          // the next sample starts a tick
    int stride = 1;             // -1 backwards
    int pos = 0;                // samples into the tick
    const int16_t* from = nullptr; // the first frame played
    uint64_t at = 0, end = 0;      // frames from there, 32.32
    uint64_t step = one;
    float pitch = 1.0f, bend = 1.0f;  // the hit's ratio, and the LFO's
    float strength = 0.0f, env = 1.0f, envTick = 1.0f;
    float level = 0.0f, g0 = 0.0f, g1 = 0.0f; // the file's gain: smoothed, then across the tick
    float share = 1.0f, c0 = 1.0f, c1 = 1.0f; // the circuit's
    float ease = 0.0f;                        // a jump on its way out
    float last = 0.0f, ring = 0.0f;           // the last sample of the file and of the circuit
    // The knobs the slow curves were last worked out for.
    float levelKnob = 0.0f, levelGain = 1.0f;
    float decayKnob = 1.0f, decayScale = 1.0f, decayRate = 0.0f, decayTick = 1.0f;

    static constexpr uint64_t one = 1ull << 32;
    static constexpr float unit = 1.0f / 32768.0f, silent = 1e-4f;

    void stop()
    {
        wave = nullptr;
        layered = own = edge = false;
        circuit = true;
        share = c0 = c1 = 1.0f;
        level = g0 = g1 = 0.0f;
        ease = last = ring = 0.0f;
    }

    // The two ends of Wave Mix, each at full to the middle.
    static float fileShare (float mix) { return mix >= 0.5f ? 1.0f : 2.0f * mix; }
    static float circuitShare (float mix) { return mix <= 0.5f ? 1.0f : 2.0f * (1.0f - mix); }
    float levelFor (const float* p)
    {
        if (p[V::waveLevel] != levelKnob)
            levelKnob = p[V::waveLevel], levelGain = dbGain (levelKnob);
        return levelGain * fileShare (p[V::waveMix]);
    }

    void retune (float lfo)
    {
        bend = lfo;
        const float ratio = clampf (pitch * lfo, 1.0f / 64.0f, 16.0f);
        step = (uint64_t) (uint32_t) (ratio * 0x1p24f) << 8; // a float holds 24 bits, so nothing is lost
    }

    // A hit. `semis` is the drum's own pitch (Tune, Kit Tune and the key), `struck` whether its circuit is hit too.
    // `tail`: the voice's last sample when it still sounds from the hit before, else 0.
    void start (const Wave* w, const float* p, float semis, float strong, float decayMul, float lfo,
                const WaveRates& rates, bool struck, float tail, [[maybe_unused]] bool nearestFlush)
    {
        // The new hit has its own shares from its first sample. What they cut out of the old one eases away under it.
        const float before = pos ? c0 + ramp (pos - 1) * (c1 - c0) : c0;
        wave = w;
        own = w != nullptr;
        share = c0 = c1 = own ? circuitShare (p[V::waveMix]) : 1.0f;
        ease = last;
        if (circuit)
            ease += (layered ? ring : tail) * (before - (struck ? share : 0.0f));
        circuit = struck;
        edge = false;
        pos = 0;
        layered = own || ease != 0.0f;
        if (!own)
        {
            g0 = g1 = level = last = 0.0f;
            return;
        }
        strength = strong * unit;
        env = envTick = 1.0f;
        if (p[V::waveDecay] < 1.0f)
        {
            if (p[V::waveDecay] != decayKnob || decayMul != decayScale || rates.rate != decayRate)
            {
                decayKnob = p[V::waveDecay], decayScale = decayMul, decayRate = rates.rate;
                decayTick = decayCoef (waveDecaySeconds (decayKnob) * decayMul, rates.rate / (float) WaveRates::ticks);
            }
            envTick = decayTick;
        }
        level = levelFor (p);
        g0 = g1 = strength * level;
        pitch = exp2Fast ((p[V::waveTune] + semis) * (1.0f / 12.0f), nearestFlush);
        retune (lfo);
        const uint32_t skip = std::min (w->frames - 1, (uint32_t) (p[V::waveStart] * (float) w->frames));
        const bool reverse = p[V::waveReverse] > 0.5f;
        stride = reverse ? -1 : 1;
        from = w->data + (reverse ? w->frames - 1 : skip);
        at = 0;
        end = (uint64_t) (w->frames - skip) << 32;
        // Coming in partway through the sound is a jump as well. A file played from its top is left as it is.
        if (skip || reverse)
            ease -= (float) *from * g0;
    }

    void tick (const float* p, float lfo, const WaveRates& rates)
    {
        edge = false;
        pos = 0;
        auto glide = [&] (float& now, float target) {
            now += (target - now) * rates.glide;
            if (std::fabs (target - now) < 1e-4f) now = target;
        };
        const float targetShare = own ? circuitShare (p[V::waveMix]) : 1.0f;
        c0 = c1;
#ifdef FOUNDRY_NEON
        if (share != targetShare)
            glide (share, targetShare);
#else
        glide (share, targetShare);
#endif
        c1 = share;
        if (!wave)
            return;
#ifdef FOUNDRY_NEON
        if (envTick != 1.0f)
            env *= envTick;
        const float targetLevel = levelFor (p);
        if (level != targetLevel)
            glide (level, targetLevel);
#else
        env *= envTick;
        glide (level, levelFor (p));
#endif
        g0 = g1;
        g1 = strength * env * level;
        if (lfo != bend)
            retune (lfo);
    }

    // The part of the tick a sample is in, as Engine::chunk ramps the mix.
    static float ramp (int k) { return (float) (k + 1) * (1.0f / WaveRates::ticks); }

    static float hermite (float a, float b, float c, float d, float t)
    {
        const float c1 = 0.5f * (c - a), c3 = 1.5f * (b - c) + 0.5f * (d - a);
        const float c2 = (a - b) + c1 - c3;
        return ((c3 * t + c2) * t + c1) * t + b;
    }

#ifdef FOUNDRY_NEON
    // A gain across the tick, four samples at a time: first + ramp (k) * slope. Sixteenths add up exactly.
    struct Ramp
    {
        float32x4_t across, first;
        float slope;
        [[gnu::always_inline]] Ramp (int pos, float from, float by) : first (vdupq_n_f32 (from)), slope (by)
        {
            static const float steps[] = { 1.0f / WaveRates::ticks, 2.0f / WaveRates::ticks, 3.0f / WaveRates::ticks, 4.0f / WaveRates::ticks };
            across = vaddq_f32 (vdupq_n_f32 ((float) pos * (1.0f / WaveRates::ticks)), vld1q_f32 (steps));
        }
        [[gnu::always_inline]] float32x4_t next()
        {
            const auto now = vmlaq_n_f32 (first, across, slope);
            across = vaddq_f32 (across, vdupq_n_f32 (4.0f / WaveRates::ticks));
            return now;
        }
    };
    // `count` frames, a multiple of four, at any speed: `hermite` four at a time. Whole samples make its coefficients
    // exact, so twice each is a sum of integers. Returns the last value.
    template <bool forward, bool flat> [[gnu::always_inline]] float resample (float* out, int count, float slope)
    {
        Ramp gain (pos, g0, slope);
        const auto part = (uint32_t) step;
        const auto parts = vdupq_n_u32 (4 * part);
        const uint32_t starts[] = { 0, part, 2 * part, 3 * part };
        auto place = vaddq_u32 (vdupq_n_u32 ((uint32_t) at), vld1q_u32 (starts)); // the fractions wrap as `at`'s do
        const auto five = vdup_n_s16 (5), three = vdup_n_s16 (3);
        uint64_t frame = at;
        auto last4 = vdupq_n_f32 (0.0f);
        struct Group { float32x4_t c1, c2, c3, b, t; };
        auto fetch = [&]() __attribute__ ((always_inline)) {
            auto row = [&]() __attribute__ ((always_inline)) {
                const auto k = (int32_t) (frame >> 32);
                frame += step;
                return vld1_s16 (forward ? from + k - 1 : from - k - 2);
            };
            const auto r0 = row(), r1 = row(), r2 = row(), r3 = row();
            const auto low = vtrn_s16 (r0, r1), high = vtrn_s16 (r2, r3);
            const auto even = vtrn_s32 (vreinterpret_s32_s16 (low.val[0]), vreinterpret_s32_s16 (high.val[0]));
            const auto odd = vtrn_s32 (vreinterpret_s32_s16 (low.val[1]), vreinterpret_s32_s16 (high.val[1]));
            const auto w = vreinterpret_s16_s32 (even.val[0]), x = vreinterpret_s16_s32 (odd.val[0]);
            const auto y = vreinterpret_s16_s32 (even.val[1]), z = vreinterpret_s16_s32 (odd.val[1]);
            const auto a = forward ? w : z, b = forward ? x : y, c = forward ? y : x, d = forward ? z : w;
            Group g;
            g.c1 = vcvtq_n_f32_s32 (vsubl_s16 (c, a), 1);
            g.c3 = vcvtq_n_f32_s32 (vmlsl_s16 (vmlal_s16 (vsubl_s16 (d, a), b, three), c, three), 1);
            g.c2 = vcvtq_n_f32_s32 (vmlsl_s16 (vaddq_s32 (vshll_n_s16 (a, 1), vsubq_s32 (vshll_n_s16 (c, 2), vmovl_s16 (d))), b, five), 1);
            g.b = vcvtq_f32_s32 (vmovl_s16 (b));
            g.t = vcvtq_n_f32_u32 (place, 32); // `step` leaves its low eight bits clear, so nothing is rounded
            place = vaddq_u32 (place, parts);
            return g;
        };
        auto scale = [&] (float32x4_t x) __attribute__ ((always_inline)) {
            if constexpr (flat)
                return vmulq_n_f32 (x, g0);
            else
                return vmulq_f32 (x, gain.next());
        };
        int i = 0;
        for (; i + 8 <= count; i += 8) // two groups at once: one's sums go into the other's waits
        {
            const auto g = fetch(), h = fetch();
            auto u = vmlaq_f32 (g.c2, g.c3, g.t), v = vmlaq_f32 (h.c2, h.c3, h.t);
            u = vmlaq_f32 (g.c1, u, g.t), v = vmlaq_f32 (h.c1, v, h.t);
            u = vmlaq_f32 (g.b, u, g.t), v = vmlaq_f32 (h.b, v, h.t);
            u = scale (u);
            last4 = scale (v);
            vst1q_f32 (out + i, vaddq_f32 (vld1q_f32 (out + i), u));
            vst1q_f32 (out + i + 4, vaddq_f32 (vld1q_f32 (out + i + 4), last4));
        }
        if (i < count)
        {
            const auto g = fetch();
            auto u = vmlaq_f32 (g.c2, g.c3, g.t);
            u = vmlaq_f32 (g.b, vmlaq_f32 (g.c1, u, g.t), g.t);
            last4 = scale (u);
            vst1q_f32 (out + i, vaddq_f32 (vld1q_f32 (out + i), last4));
        }
        at = frame;
        return vgetq_lane_f32 (last4, 3);
    }
#endif

    // Up to n frames of the file into `out`. Returns how many there were and leaves the last one's value in `last`.
#ifdef FOUNDRY_NEON
    [[gnu::noinline, gnu::optimize ("no-prefetch-loop-arrays")]] FOUNDRY_PLACE (58) int play (float* out, int n, [[maybe_unused]] bool nearestFlush)
#else
    int play (float* out, int n, [[maybe_unused]] bool nearestFlush)
#endif
    {
        int count = n;
        if (at + step * (uint64_t) (n - 1) >= end)
            for (count = 0; count < n && at + step * (uint64_t) count < end;)
                ++count;
        const float slope = g1 - g0;
        const bool copy = step == one && (uint32_t) at == 0;
        int i = 0;
        float y = 0.0f;
#ifdef FOUNDRY_NEON
        if (nearestFlush && count >= 4)
        {
            if (copy)
            {
                if (slope == 0.0f)
                {
                    for (; i + 4 <= count; i += 4)
                    {
                        const int16_t* s = from + (int32_t) (at >> 32) * stride;
                        const auto four = stride > 0 ? vld1_s16 (s) : vrev64_s16 (vld1_s16 (s - 3));
                        const auto wave4 = vmulq_n_f32 (vcvtq_f32_s32 (vmovl_s16 (four)), g0);
                        vst1q_f32 (out + i, vaddq_f32 (vld1q_f32 (out + i), wave4));
                        y = vgetq_lane_f32 (wave4, 3);
                        at += 4 * one;
                    }
                }
                else
                {
                    Ramp gain (pos, g0, slope);
                    for (; i + 4 <= count; i += 4)
                    {
                        const int16_t* s = from + (int32_t) (at >> 32) * stride;
                        const auto four = stride > 0 ? vld1_s16 (s) : vrev64_s16 (vld1_s16 (s - 3));
                        const auto wave4 = vmulq_f32 (vcvtq_f32_s32 (vmovl_s16 (four)), gain.next());
                        vst1q_f32 (out + i, vaddq_f32 (vld1q_f32 (out + i), wave4));
                        y = vgetq_lane_f32 (wave4, 3);
                        at += 4 * one;
                    }
                }
            }
            else
            {
                i = count & ~3;
                if (slope == 0.0f)
                    y = stride > 0 ? resample<true, true> (out, i, slope) : resample<false, true> (out, i, slope);
                else
                    y = stride > 0 ? resample<true, false> (out, i, slope) : resample<false, false> (out, i, slope);
            }
        }
#endif
        for (; i < count; ++i)
        {
            const int16_t* s = from + (int32_t) (at >> 32) * stride;
            const float value = copy ? (float) *s
                : hermite ((float) s[-stride], (float) s[0], (float) s[stride], (float) s[2 * stride], (float) ((uint32_t) at >> 8) * 0x1p-24f);
            at += step;
            y = value * (g0 + ramp (pos + i) * slope);
            out[i] += y;
        }
        last = y;
        return count;
    }

    // n samples: the circuit's share of what `out` holds, then the file on top. `tickEnd`: the tick ends with them.
    // Returns whether the file, or what eases out after it, still holds the voice.
    [[gnu::noinline]] FOUNDRY_PLACE (59) bool render (float* out, int n, const float* p, float lfo, const WaveRates& rates, bool nearestFlush, bool tickEnd)
    {
        if (edge)
            tick (p, lfo, rates);
        ring = out[n - 1];
        if (circuit && (c0 != 1.0f || c1 != 1.0f))
        {
            int i = 0;
#ifdef FOUNDRY_NEON
            if (nearestFlush)
            {
                if (c0 == c1)
                    for (; i + 4 <= n; i += 4)
                        vst1q_f32 (out + i, vmulq_n_f32 (vld1q_f32 (out + i), c0));
                else
                    for (Ramp gain (pos, c0, c1 - c0); i + 4 <= n; i += 4)
                        vst1q_f32 (out + i, vmulq_f32 (vld1q_f32 (out + i), gain.next()));
            }
#endif
            for (; i < n; ++i)
                out[i] *= c0 + ramp (pos + i) * (c1 - c0);
        }
        int filled = 0;
        last = 0.0f;
        if (wave && g0 == 0.0f && g1 == 0.0f)
        {
            at += step * (uint64_t) n; // turned right down: only its place moves on
            filled = n;
        }
        else if (wave)
            filled = play (out, n, nearestFlush);
        auto fade = [&] (int from, int to) {
            if (ease != 0.0f)
                for (int i = from; i < to; ++i)
                    out[i] += ease *= rates.ease;
        };
        fade (0, filled);
        if (wave && (at >= end || (tickEnd && env < silent)))
        {
            ease += last; // a file need not end at zero
            last = 0.0f;
            wave = nullptr;
        }
        fade (filled, n);
        if (tickEnd && std::fabs (ease) < 1e-6f)
            ease = 0.0f;
        last += ease;
        pos += n;
        edge = tickEnd;
        return ease != 0.0f || (wave && (level > 0.0f || g1 > 0.0f));
    }
    // Whether the circuit is heard, or is on its way back up.
    bool circuitHeard() const { return circuit && (share > 0.0f || c1 > 0.0f); }
};
static_assert (Wave::guard >= 2, "the interpolation reads one frame back and two on");
} // namespace foundry
