// Foundry's send effects: a reverb (eight delay lines in a feedback network, gently modulated, after a pre-delay
// and a low cut) and a tempo-synced delay (mono, ping-pong or tape). Both sleep while they have nothing to play,
// and wake on the next send; that is decided by the signal alone, so the output does not depend on block sizes.
#pragma once

#include "dsp.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

namespace foundry
{
struct Reverb
{
    static constexpr int lines = 8;
    std::vector<float> buf[lines];
    int len[lines] {}, size[lines] {}, w[lines] {};
    std::vector<float> pre;
    int preSize = 1, preW = 0, preDelay = 0;
    std::vector<float> ap[2];
    int apSize[2] {}, apW[2] {};
    float g[lines] {}, lp[lines] {}, modPh[lines] {}, modInc[lines] {};
    float dampA = 0.5f, lowState = 0.0f, lowA = 0.01f, modDepth = 0.0f, level = 0.5f;
    int quiet = 0, sleepAfter = 1;
    bool asleep = true;
#ifdef FOUNDRY_NEON
    bool vectorMod = false, empty = true;
#endif
    float rate = 48000.0f;

    void prepare (float sampleRate)
    {
        rate = sampleRate;
        static constexpr int base[lines] = { 1557, 1617, 1491, 1422, 1277, 1356, 1188, 1116 };
        const float scale = rate / 48000.0f;
        int longest = 0;
        for (int i = 0; i < lines; ++i)
        {
            len[i] = (int) std::lround (base[i] * scale);
            size[i] = len[i] + (int) (16.0f * scale) + 4;
            buf[i].assign ((size_t) size[i] + 2, 0.0f); // and two guards: copies of the first two samples, after the last
            w[i] = 0;
            modPh[i] = 0.13f * (float) i;
            modInc[i] = (0.31f + 0.07f * (float) i) / rate;
            longest = std::max (longest, len[i]);
        }
        static constexpr int apBase[2] = { 142, 107 };
        for (int a = 0; a < 2; ++a)
        {
            apSize[a] = (int) std::lround (apBase[a] * scale);
            ap[a].assign ((size_t) apSize[a], 0.0f);
            apW[a] = 0;
        }
        preSize = (int) (0.21f * rate) + 2;
        pre.assign ((size_t) preSize, 0.0f);
        preW = 0;
        sleepAfter = 6 * longest + preSize;
        clear();
    }
    void clear()
    {
        for (int i = 0; i < lines; ++i)
        {
            std::fill (buf[i].begin(), buf[i].end(), 0.0f);
            lp[i] = 0.0f;
            w[i] = 0;
            modPh[i] = 0.13f * (float) i;
        }
        preW = apW[0] = apW[1] = 0;
        for (auto& a : ap)
            std::fill (a.begin(), a.end(), 0.0f);
        std::fill (pre.begin(), pre.end(), 0.0f);
        lowState = 0.0f;
#ifdef FOUNDRY_NEON
        empty = true;
#endif
        asleep = true;
        quiet = 0;
    }
    // How long it rings after a full-scale sound, down to -100 dB: 5/3 of `seconds` (Tone only darkens it), after the
    // pre-delay; the constant is the network filling.
    static double tailSeconds (double seconds, double preMs) { return preMs * 0.001 + 0.3 + 1.7 * seconds; }
    // Time: seconds to fall 60 dB; tone 0..1 (dark to bright); pre-delay ms; low cut Hz; mod 0..1.
    void set (float seconds, float tone, float preMs, float lowCut, float mod, float lvl)
    {
        for (int i = 0; i < lines; ++i)
            g[i] = std::exp (-6.9077553f * (float) len[i] / (seconds * rate));
        dampA = onePoleCoef (1500.0f * std::pow (16.0f, tone), rate);
        preDelay = std::min (preSize - 1, (int) (preMs * 0.001f * rate));
        lowA = onePoleCoef (lowCut, rate);
        modDepth = mod * 12.0f * rate / 48000.0f;
        level = lvl;
    }

#ifdef FOUNDRY_NEON
    static float32x4_t advance (float32x4_t p, float32x4_t step)
    {
        const auto one = vdupq_n_f32 (1.0f);
        p = vaddq_f32 (p, step);
        return vsubq_f32 (p, vbslq_f32 (vcgeq_s32 (phaseBits (p), phaseBits (one)), one, vdupq_n_f32 (0.0f)));
    }

    // After a clear, the pre-delay reads only zeros until its first input
    // reaches the tap. Keep all clocks running, including the exact sequence
    // of rounded phase increments. No feedback line has received audio yet.
    [[gnu::noinline]] void fillPreDelay (const float* in, float* left, float* right, int n)
    {
        auto a = vld1q_f32 (modPh), b = vld1q_f32 (modPh + 4);
        const auto da = vld1q_f32 (modInc), db = vld1q_f32 (modInc + 4);
        for (int i = 0; i < n; ++i)
        {
            pre[preW++] = in[i];
            quiet = in[i] == 0.0f ? quiet + 1 : 0;
            left[i] += 0.0f;
            right[i] += 0.0f;
            a = advance (a, da);
            b = advance (b, db);
        }
        vst1q_f32 (modPh, a);
        vst1q_f32 (modPh + 4, b);
        // A mixer span is at most 16 frames, shorter than the smallest ring.
        for (int i = 0; i < lines; ++i)
        {
            w[i] += n;
            if (w[i] >= size[i]) w[i] -= size[i];
        }
        for (int i = 0; i < 2; ++i)
        {
            apW[i] += n;
            if (apW[i] >= apSize[i]) apW[i] -= apSize[i];
        }
    }

    [[gnu::noinline]] void modulation (float* position)
    {
        static_assert (lines % 4 == 0, "The NEON path processes four delay lines at a time");
        const auto one = vdupq_n_f32 (1.0f);
        for (int i = 0; i < lines; i += 4)
        {
            const auto p = advance (vld1q_f32 (modPh + i), vld1q_f32 (modInc + i));
            vst1q_f32 (modPh + i, p);
            const auto length = vcvtq_f32_s32 (vld1q_s32 (len + i));
            const auto head = vcvtq_f32_s32 (vld1q_s32 (w + i));
            auto wrap = [&] (float32x4_t offset) {
                const auto at = vsubq_f32 (head, offset);
                // Finite head and offset. Under nearest rounding an exact
                // cancellation gives +0, so the sign bit is the wrap test.
                const auto neg = vcltq_s32 (phaseBits (at), vdupq_n_s32 (0));
                const auto back = vandq_s32 (vld1q_s32 (size + i), vreinterpretq_s32_u32 (neg));
                vst1q_f32 (position + i, vaddq_f32 (at, vcvtq_f32_s32 (back)));
            };
            if (modDepth == 0.0f)
            {
                wrap (length);
                continue;
            }
            // sin2pi on a wrapped phase. Fold the middle half directly.
            auto x = vbslq_f32 (vcgtq_s32 (phaseBits (p), phaseBits (vdupq_n_f32 (0.25f))), vsubq_f32 (vdupq_n_f32 (0.5f), p), p);
            x = vbslq_f32 (vcgeq_s32 (phaseBits (p), phaseBits (vdupq_n_f32 (0.75f))), vsubq_f32 (p, one), x);
            const auto t = vmulq_n_f32 (x, 2.0f * pi);
            const auto t2 = vmulq_f32 (t, t);
            auto y = vmlaq_n_f32 (vdupq_n_f32 (sinC5), t2, sinC7);
            y = vmlaq_f32 (vdupq_n_f32 (sinC3), t2, y);
            y = vmlaq_f32 (vdupq_n_f32 (sinC1), t2, y);
            const auto swing = vmlaq_f32 (one, t, y);
            wrap (vmlaq_n_f32 (length, swing, modDepth * 0.5f));
        }
    }
#endif

    // Adds the reverb of `in` (n samples) to left and right. Asleep, it wakes on the first sample sent; it falls
    // asleep on the sample its tail has been silent long enough.
    void process (const float* in, float* left, float* right, int n)
    {
        int s = 0;
        if (asleep)
        {
#ifdef FOUNDRY_NEON
            // Check a silent mixer tick at once. Ignore sign bits only.
            if (n == 16)
            {
                auto bits = [&] (int k) { return vreinterpretq_u32_f32 (vld1q_f32 (in + k)); };
                const auto all = vorrq_u32 (vorrq_u32 (bits (0), bits (4)), vorrq_u32 (bits (8), bits (12)));
                const auto pair = vorr_u32 (vget_low_u32 (all), vget_high_u32 (all));
                if (((vget_lane_u32 (pair, 0) | vget_lane_u32 (pair, 1)) & 0x7fffffffu) == 0)
                    return;
            }
#endif
            while (s < n && in[s] == 0.0f)
                ++s;
            if (s == n)
                return;
            asleep = false, quiet = 0;
        }
#ifdef FOUNDRY_NEON
        if (empty)
        {
            if (vectorMod && preW + (n - s) <= preDelay)
                return fillPreDelay (in + s, left + s, right + s, n - s);
            empty = false;
        }
#endif
        float* line[lines];
        for (int i = 0; i < lines; ++i)
            line[i] = buf[i].data();
        float* const delayed = pre.data();
        float* const diffuse[2] = { ap[0].data(), ap[1].data() };
        for (; s < n; ++s)
        {
            const float x = in[s];
            delayed[preW] = x;
            int r = preW - preDelay;
            r += r < 0 ? preSize : 0;
            float v = delayed[r];
            preW = preW + 1 == preSize ? 0 : preW + 1;
            lowState += (v - lowState) * lowA;
            v -= lowState;
            for (int a = 0; a < 2; ++a)
            {
                const float held = diffuse[a][apW[a]];
                const float y = held - 0.6f * v;
                diffuse[a][apW[a]] = v + 0.6f * y;
                apW[a] = apW[a] + 1 == apSize[a] ? 0 : apW[a] + 1;
                v = y;
            }
            float offset[lines];
#ifdef FOUNDRY_NEON
            if (vectorMod)
                modulation (offset);
            else
#endif
            {
                for (int i = 0; i < lines; ++i)
                {
                    modPh[i] += modInc[i];
                    modPh[i] -= modPh[i] >= 1.0f ? 1.0f : 0.0f;
                    // At Mod 0 the swing is exactly nothing; the phases still run, so Mod turned up later is as it was.
                    offset[i] = modDepth == 0.0f ? (float) len[i] : (float) len[i] + modDepth * 0.5f * (1.0f + sin2pi (modPh[i]));
#ifdef FOUNDRY_NEON
                    const float at = (float) w[i] - offset[i];
                    offset[i] = at + (at < 0.0f ? (float) size[i] : 0.0f);
#endif
                }
            }
            float d[lines], sum = 0.0f;
            for (int i = 0; i < lines; ++i)
            {
#ifdef FOUNDRY_NEON
                const float at = offset[i];
#else
                float at = (float) w[i] - offset[i];
                at += at < 0.0f ? (float) size[i] : 0.0f; // a hair under 0, plus the size, can round up to it: the guards
#endif
                const int i0 = (int) at;
                const float frac = at - (float) i0;
                const float* const b = line[i];
                const float y = b[i0] + frac * (b[i0 + 1] - b[i0]); // past the end, the guards: the first samples
                lp[i] += (y - lp[i]) * dampA;
                d[i] = lp[i];
                sum += d[i];
            }
            sum *= 2.0f / (float) lines;
            for (int i = 0; i < lines; ++i)
            {
                const float into = (d[i] - sum) * g[i] + ((i & 1) ? -0.35f : 0.35f) * v;
                line[i][w[i]] = into;
                if (w[i] < 2)
                    line[i][size[i] + w[i]] = into; // the guards keep up
                w[i] = w[i] + 1 == size[i] ? 0 : w[i] + 1;
            }
            // Level mutes the return. The feedback network must still decay.
            const float l = (d[0] - d[2] + d[4] - d[6]) * 0.5f, rr = (d[1] - d[3] + d[5] - d[7]) * 0.5f;
            left[s] += l * level;
            right[s] += rr * level;
            if (x == 0.0f && std::fabs (l) + std::fabs (rr) < 1e-7f)
            {
                if (++quiet > sleepAfter)
                {
                    // Stop exactly here even if the next hit is in this call.
                    while (s + 1 < n && in[s + 1] == 0.0f) ++s;
                    asleep = s + 1 == n;
                    if (!asleep) quiet = 0;
                }
            }
            else
                quiet = 0, asleep = false;
        }
    }
};

// Its time glides to a new setting while it plays (the echoes in flight bend, as a tape's do), and is set at once
// when it wakes: asleep, the line is silent, and the first echo comes on time and at pitch.
struct Delay
{
    std::vector<float> bl, br;
    int size = 1, w = 0;
    float cur = 1.0f, target = 1.0f, feedback = 0.0f, toneA = 0.5f, hpA = 0.005f, level = 0.5f, toRev = 0.0f;
    float lpL = 0.0f, lpR = 0.0f, hpL = 0.0f, hpR = 0.0f, wow = 0.0f, wowInc = 0.0f;
    int mode = 0, quiet = 0, sleepAfter = 1;
    // The line's last `real` samples are what it would hold had it run on while it slept: the silence it wrote
    // before sleeping, and what it has taken since. Older ones are from before that silence and read as the
    // silence those slept samples would have written, without zeroing the whole reach in one call.
    int real = 1;
    bool asleep = true;
    float rate = 48000.0f;

    void prepare (float sampleRate)
    {
        rate = sampleRate;
        size = (int) (2.6f * rate) + 4;
        bl.assign ((size_t) size + 2, 0.0f); // and two guards: copies of the first two samples, after the last
        br.assign ((size_t) size + 2, 0.0f);
        wowInc = 0.6f / rate;
        clear();
    }
    void clear()
    {
        std::fill (bl.begin(), bl.end(), 0.0f);
        std::fill (br.begin(), br.end(), 0.0f);
        lpL = lpR = hpL = hpR = wow = 0.0f;
        w = 0;
        asleep = true;
        quiet = 0;
        real = size;
    }
    // How long it repeats a full-scale sound that has ended, down to -100 dB: a repeat every `seconds`, each under the last
    // by what the loop passes at the pitch its two filters favour (as set() has them), from the 1 / (1 - loop) a held sound
    // builds up to. Tape's drive is steepest on a quiet repeat; where that brings the loop to 1 the repeats never die, and
    // this is infinite.
    static double tailSeconds (double seconds, float fb, float tone, int m, double sampleRate)
    {
        const double a = onePoleCoef (1000.0f * std::pow (16.0f, tone), (float) sampleRate), h = onePoleCoef (60.0f, (float) sampleRate);
        const double filters = a * (1.0 - h) / (a * std::sqrt (1.0 - h) + h * std::sqrt (1.0 - a));
        const double loop = fb * filters * (m == 2 ? 1.2 * 0.95 : 1.0);
        if (loop >= 1.0)
            return HUGE_VAL;
        return std::min (seconds, 2.6) * (1.0 + (loop > 1e-5 ? std::ceil ((std::log10 (1.0 - loop) - 5.0) / std::log10 (loop)) : 0.0));
    }
    void set (double seconds, float fb, float tone, int m, float lvl, float rev)
    {
        // Under the buffer with room for Tape's wow (up to 0.3 % longer).
        target = (float) std::fmin (std::fmax (seconds * rate, 1.0), (double) size / 1.004 - 8.0);
        feedback = fb, mode = m, level = lvl, toRev = rev;
        toneA = onePoleCoef (1000.0f * std::pow (16.0f, tone), rate);
        hpA = onePoleCoef (60.0f, rate);
        sleepAfter = (int) target * 2 + (int) (0.05f * rate);
    }
    float read (const std::vector<float>& b, float delay) const
    {
        float at = (float) w - delay;
        at += at < 0.0f ? (float) size : 0.0f; // a hair under 0, plus the size, can round up to it: the guards
        const int i0 = (int) at;
        const float frac = at - (float) i0;
        // How far back the two taps sit; past `real` they are the silence slept through, not what the line holds.
        const int back = w >= i0 ? w - i0 : w - i0 + size;
        const float a = back <= real ? b[(size_t) i0] : 0.0f;
        const float c = back - 1 <= real ? b[(size_t) i0 + 1] : 0.0f;
        return a + frac * (c - a);
    }
    // The same taps once the line is fully awake (`real == size`): both always valid, no per-tap test.
    float readAwake (const std::vector<float>& b, float delay) const
    {
        float at = (float) w - delay;
        at += at < 0.0f ? (float) size : 0.0f;
        const int i0 = (int) at;
        const float frac = at - (float) i0;
        return b[(size_t) i0] + frac * (b[(size_t) i0 + 1] - b[(size_t) i0]);
    }
#ifdef FOUNDRY_NEON
    // Ping-pong delay (mode 1, the default) apart, so the generic loop keeps
    // its shape: the same echoes in the same order. ARMv7 only, as the
    // voice outlines.
    [[gnu::noinline]] void processPingPong (const float* in, float* left, float* right, float* rev, int n, int s)
    {
        for (; s < n; ++s)
        {
            cur += (target - cur) * 0.0007f;
            const float delay = cur;
            // Past the post-wake ramp (`real == size`) both taps are always valid.
            const bool guarded = real < size;
            auto tap = [&] (const std::vector<float>& b) -> float {
                return guarded ? read (b, delay) : readAwake (b, delay);
            };
            const float yl = tap (bl), yr = tap (br);
            lpL += (yl - lpL) * toneA;
            lpR += (yr - lpR) * toneA;
            hpL += (lpL - hpL) * hpA;
            hpR += (lpR - hpR) * hpA;
            const float fl = lpL - hpL, fr = lpR - hpR;
            const float x = in[s];
            bl[(size_t) w] = x + feedback * fr;
            br[(size_t) w] = feedback * fl;
            if (w < 2) // the guards keep up
                bl[(size_t) (size + w)] = bl[(size_t) w], br[(size_t) (size + w)] = br[(size_t) w];
            w = w + 1 == size ? 0 : w + 1;
            real = std::min (real + 1, size);
            left[s] += yl * level;
            right[s] += yr * level;
            rev[s] += (yl + yr) * 0.5f * toRev;
            if (x == 0.0f && std::fabs (yl) + std::fabs (yr) < 1e-7f)
            {
                if (++quiet > sleepAfter)
                {
                    real = std::min (quiet, size);
                    // Stop exactly here even if the next hit is in this call.
                    while (s + 1 < n && in[s + 1] == 0.0f) ++s;
                    asleep = s + 1 == n;
                    if (!asleep) quiet = 0, cur = target;
                }
            }
            else
                quiet = 0, asleep = false;
        }
    }
#endif
    // Adds the echoes of `in` to left and right, and Delay > Reverb's share of them to `rev`.
    void process (const float* in, float* left, float* right, float* rev, int n)
    {
        int s = 0;
        if (asleep)
        {
            while (s < n && in[s] == 0.0f)
                ++s;
            if (s == n)
                return;
            asleep = false, quiet = 0;
            cur = target;
        }
#ifdef FOUNDRY_NEON
        if (mode == 1)
            processPingPong (in, left, right, rev, n, s);
        else
#endif
        for (; s < n; ++s)
        {
            cur += (target - cur) * 0.0007f;
            float delay = cur;
            if (mode == 2)
            {
                wow += wowInc;
                wow -= wow >= 1.0f ? 1.0f : 0.0f;
                delay *= 1.0f + 0.003f * sin2pi (wow);
            }
            // Past the post-wake ramp (`real == size`) both taps are always valid.
            const bool guarded = real < size;
            auto tap = [&] (const std::vector<float>& b) -> float {
                return guarded ? read (b, delay) : readAwake (b, delay);
            };
            const float yl = tap (bl), yr = mode == 1 ? tap (br) : yl;
            lpL += (yl - lpL) * toneA;
            lpR += (yr - lpR) * toneA;
            hpL += (lpL - hpL) * hpA;
            hpR += (lpR - hpR) * hpA;
            const float fl = lpL - hpL, fr = lpR - hpR;
            const float x = in[s];
            if (mode == 1)
            {
                bl[(size_t) w] = x + feedback * fr;
                br[(size_t) w] = feedback * fl;
            }
            else
            {
                // The write head and history length advance for both channels.
                br[(size_t) w] = 0.0f;
                bl[(size_t) w] = mode == 2 ? x + feedback * tanhFast (1.2f * fl) * 0.95f : x + feedback * fl;
            }
            if (w < 2) // the guards keep up
                bl[(size_t) (size + w)] = bl[(size_t) w], br[(size_t) (size + w)] = br[(size_t) w];
            w = w + 1 == size ? 0 : w + 1;
            real = std::min (real + 1, size);
            left[s] += yl * level;
            right[s] += yr * level;
            rev[s] += (yl + yr) * 0.5f * toRev;
            if (x == 0.0f && std::fabs (yl) + std::fabs (yr) < 1e-7f)
            {
                if (++quiet > sleepAfter)
                {
                    real = std::min (quiet, size);
                    // Stop exactly here even if the next hit is in this call.
                    while (s + 1 < n && in[s + 1] == 0.0f) ++s;
                    asleep = s + 1 == n;
                    if (!asleep) quiet = 0, cur = target;
                }
            }
            else
                quiet = 0, asleep = false;
        }
    }
};
} // namespace foundry
