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

    [[gnu::noinline]] FOUNDRY_PLACE (71) void modulation (float* position)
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

    bool canBlock (int n) const { return !asleep && !empty && vectorMod && (n & 3) == 0 && n >= 4 && quiet + n <= sleepAfter; }
    // Up to a tick of the network, in groups of four samples: what process() gives. Every line is read further back
    // than a tick, so its taps, its damping and what goes back into it are worked out a stage at a time instead of a
    // sample at a time: the same sums in the same order. Counts the silent samples in `quiet`.
    [[gnu::noinline, gnu::optimize ("no-prefetch-loop-arrays")]] FOUNDRY_PLACE (77) void writeGroupWrapped (int base, const float (*src)[4], const float* sumBuf, const float* v, int n)
    {
        alignas (16) float wrap[4][16];
        for (int i = 0; i < n; i += 4)
        {
            const auto d4 = vld4q_f32 (src[i]);
            const auto sum = vld1q_f32 (sumBuf + i);
            const auto fresh = vmulq_n_f32 (vld1q_f32 (v + i), 0.35f);
            auto put = [&] (int j, float32x4_t from) {
                const int k = base + j;
                const auto back = vmulq_n_f32 (vsubq_f32 (from, sum), g[k]);
                vst1q_f32 (wrap[j] + i, k & 1 ? vsubq_f32 (back, fresh) : vaddq_f32 (back, fresh));
            };
            put (0, d4.val[0]), put (1, d4.val[1]), put (2, d4.val[2]), put (3, d4.val[3]);
        }
        for (int j = 0; j < 4; ++j)
        {
            const int k = base + j;
            for (int i = 0, at = w[k]; i < n; ++i, at = at == size[k] ? 0 : at)
            {
                buf[k][(size_t) at] = wrap[j][i];
                if (at < 2)
                    buf[k][(size_t) (size[k] + at)] = wrap[j][i];
                ++at;
            }
        }
    }
    FOUNDRY_HOT_MEMBER (40, void, block, (const float* in, float* left, float* right, int n, const float* levels = nullptr), (in, left, right, n, levels))
    {
        static_assert (lines == 8, "two groups of four lines");
        alignas (16) float v[16], d[2][16][4];
        // The pre-delay and the low cut.
        {
            float* const ring = pre.data();
            int to = preW, from = preW - preDelay;
            from += from < 0 ? preSize : 0;
            float low = lowState;
            const float a = lowA;
            const bool whole = to + n <= preSize && from + n <= preSize;
            for (int i = 0; i < n; ++i)
            {
                ring[to] = in[i];
                const float x = ring[from];
                low += (x - low) * a;
                v[i] = x - low;
                ++to, ++from;
                if (!whole)
                    to = to == preSize ? 0 : to, from = from == preSize ? 0 : from;
            }
            preW = to == preSize ? 0 : to;
            lowState = low;
        }
        for (int a = 0; a < 2; ++a)
        {
            float* const ring = ap[a].data();
            int at = apW[a];
            for (int i = 0; i < n;)
            {
                const int end = i + std::min (n - i, apSize[a] - at);
                for (; i + 4 <= end; i += 4, at += 4)
                {
                    const auto held = vld1q_f32 (ring + at), x = vld1q_f32 (v + i);
                    const auto y = vmlsq_n_f32 (held, x, 0.6f);
                    vst1q_f32 (ring + at, vmlaq_n_f32 (x, y, 0.6f));
                    vst1q_f32 (v + i, y);
                }
                for (; i < end; ++i, ++at)
                {
                    const float held = ring[at], y = held - 0.6f * v[i];
                    ring[at] = v[i] + 0.6f * y;
                    v[i] = y;
                }
                at = at == apSize[a] ? 0 : at;
            }
            apW[a] = at;
        }
        // The taps, swung by the modulation, and each line's damping: four lines side by side.
        const auto one = vdupq_n_f32 (1.0f);
        for (int g = 0; g < 2; ++g)
        {
            const int k = 4 * g;
            const uint32_t starts[] = { (uint32_t) (uintptr_t) buf[k].data(), (uint32_t) (uintptr_t) buf[k + 1].data(),
                                        (uint32_t) (uintptr_t) buf[k + 2].data(), (uint32_t) (uintptr_t) buf[k + 3].data() };
            const auto start = vld1q_u32 (starts);
            const auto step = vld1q_f32 (modInc + k), length = vcvtq_f32_s32 (vld1q_s32 (len + k)), whole = vcvtq_f32_s32 (vld1q_s32 (size + k));
            auto p = vld1q_f32 (modPh + k), head = vcvtq_f32_s32 (vld1q_s32 (w + k)), damped = vld1q_f32 (lp + k);
            const float half = modDepth * 0.5f, damp = dampA;
            auto tapLoop = [&] (auto mod) {
                for (int i = 0; i < n; ++i)
                {
                    p = advance (p, step);
                    float32x4_t at;
                    if constexpr (decltype (mod)::value)
                    {
                        // sin2pi on a wrapped phase. Fold the middle half directly.
                        auto x = vbslq_f32 (vcgtq_s32 (phaseBits (p), phaseBits (vdupq_n_f32 (0.25f))), vsubq_f32 (vdupq_n_f32 (0.5f), p), p);
                        x = vbslq_f32 (vcgeq_s32 (phaseBits (p), phaseBits (vdupq_n_f32 (0.75f))), vsubq_f32 (p, one), x);
                        const auto t = vmulq_n_f32 (x, 2.0f * pi);
                        const auto t2 = vmulq_f32 (t, t);
                        auto y = vmlaq_n_f32 (vdupq_n_f32 (sinC5), t2, sinC7);
                        y = vmlaq_f32 (vdupq_n_f32 (sinC3), t2, y);
                        y = vmlaq_f32 (vdupq_n_f32 (sinC1), t2, y);
                        at = vsubq_f32 (head, vmlaq_n_f32 (length, vmlaq_f32 (one, t, y), half));
                    }
                    else
                        at = vsubq_f32 (head, length);
                    // An exact cancellation gives +0, so the sign bit says whether it is before the line's start.
                    const auto before = vreinterpretq_u32_s32 (vshrq_n_s32 (phaseBits (at), 31));
                    at = vaddq_f32 (at, vreinterpretq_f32_u32 (vandq_u32 (vreinterpretq_u32_f32 (whole), before)));
                    const auto first = vcvtq_s32_f32 (at);
                    const auto part = vsubq_f32 (at, vcvtq_f32_s32 (first));
                    const auto where = vaddq_u32 (start, vshlq_n_u32 (vreinterpretq_u32_s32 (first), 2));
                    const float *t0, *t1, *t2_, *t3;
                    asm ("vmov %0, %1, %P2" : "=r"(t0), "=r"(t1) : "w"(vget_low_u32 (where)));
                    asm ("vmov %0, %1, %P2" : "=r"(t2_), "=r"(t3) : "w"(vget_high_u32 (where)));
                    const auto taps = vtrnq_f32 (vcombine_f32 (vld1_f32 (t0), vld1_f32 (t2_)), vcombine_f32 (vld1_f32 (t1), vld1_f32 (t3)));
                    const auto read = vmlaq_f32 (taps.val[0], part, vsubq_f32 (taps.val[1], taps.val[0]));
                    damped = vmlaq_n_f32 (damped, vsubq_f32 (read, damped), damp);
                    vst1q_f32 (d[g][i], damped);
                    head = vaddq_f32 (head, one);
                    head = vreinterpretq_f32_u32 (vbicq_u32 (vreinterpretq_u32_f32 (head), vceqq_s32 (phaseBits (head), phaseBits (whole))));
                }
            };
            if (half == 0.0f)
                tapLoop (std::false_type {});
            else
                tapLoop (std::true_type {});
            vst1q_f32 (modPh + k, p);
            vst1q_f32 (lp + k, damped);
        }
        alignas (16) float sumBuf[16];
        alignas (16) uint16_t still[16];
        for (int i = 0; i < n; i += 4)
        {
            const auto a = vld4q_f32 (d[0][i]), b = vld4q_f32 (d[1][i]);
            auto sum = vaddq_f32 (vaddq_f32 (vaddq_f32 (vaddq_f32 (vdupq_n_f32 (0.0f), a.val[0]), a.val[1]), a.val[2]), a.val[3]);
            sum = vaddq_f32 (vaddq_f32 (vaddq_f32 (vaddq_f32 (sum, b.val[0]), b.val[1]), b.val[2]), b.val[3]);
            vst1q_f32 (sumBuf + i, vmulq_n_f32 (sum, 2.0f / (float) lines));
            // Level mutes the return. The feedback network must still decay.
            const auto l = vmulq_n_f32 (vsubq_f32 (vaddq_f32 (vsubq_f32 (a.val[0], a.val[2]), b.val[0]), b.val[2]), 0.5f);
            const auto r = vmulq_n_f32 (vsubq_f32 (vaddq_f32 (vsubq_f32 (a.val[1], a.val[3]), b.val[1]), b.val[3]), 0.5f);
            if (levels)
            {
                const auto lv = vld1q_f32 (levels + i);
                vst1q_f32 (left + i, vmlaq_f32 (vld1q_f32 (left + i), l, lv));
                vst1q_f32 (right + i, vmlaq_f32 (vld1q_f32 (right + i), r, lv));
            }
            else
            {
                vst1q_f32 (left + i, vmlaq_n_f32 (vld1q_f32 (left + i), l, level));
                vst1q_f32 (right + i, vmlaq_n_f32 (vld1q_f32 (right + i), r, level));
            }
            const auto faint = vcgtq_s32 (phaseBits (vdupq_n_f32 (1e-7f)), phaseBits (vaddq_f32 (vabsq_f32 (l), vabsq_f32 (r))));
            const auto nothing = vceqq_s32 (vshlq_n_s32 (phaseBits (vld1q_f32 (in + i)), 1), vdupq_n_s32 (0));
            vst1_u16 (still + i, vmovn_u32 (vandq_u32 (faint, nothing)));
        }
        for (int group = 0; group < 2; ++group)
        {
            const int k = 4 * group;
            const bool ok = ((unsigned) (w[k] - 2) <= (unsigned) (size[k] - n - 2))
                && ((unsigned) (w[k + 1] - 2) <= (unsigned) (size[k + 1] - n - 2))
                && ((unsigned) (w[k + 2] - 2) <= (unsigned) (size[k + 2] - n - 2))
                && ((unsigned) (w[k + 3] - 2) <= (unsigned) (size[k + 3] - n - 2));
            if (__builtin_expect (ok, 1))
            {
                float* const t0 = buf[k].data() + w[k];
                float* const t1 = buf[k + 1].data() + w[k + 1];
                float* const t2 = buf[k + 2].data() + w[k + 2];
                float* const t3 = buf[k + 3].data() + w[k + 3];
                const float g0 = g[k], g1 = g[k + 1], g2 = g[k + 2], g3 = g[k + 3];
                for (int i = 0; i < n; i += 4)
                {
                    const auto d4 = vld4q_f32 (d[group][i]);
                    const auto sum = vld1q_f32 (sumBuf + i);
                    const auto fresh = vmulq_n_f32 (vld1q_f32 (v + i), 0.35f);
                    const auto b0 = vmulq_n_f32 (vsubq_f32 (d4.val[0], sum), g0);
                    const auto b1 = vmulq_n_f32 (vsubq_f32 (d4.val[1], sum), g1);
                    const auto b2 = vmulq_n_f32 (vsubq_f32 (d4.val[2], sum), g2);
                    const auto b3 = vmulq_n_f32 (vsubq_f32 (d4.val[3], sum), g3);
                    vst1q_f32 (t0 + i, vaddq_f32 (b0, fresh));
                    vst1q_f32 (t1 + i, vsubq_f32 (b1, fresh));
                    vst1q_f32 (t2 + i, vaddq_f32 (b2, fresh));
                    vst1q_f32 (t3 + i, vsubq_f32 (b3, fresh));
                }
            }
            else
                writeGroupWrapped (k, d[group], sumBuf, v, n);
            for (int j = 0; j < 4; ++j)
            {
                w[k + j] += n;
                w[k + j] -= w[k + j] >= size[k + j] ? size[k + j] : 0;
            }
        }
        int run = n;
        while (run > 0 && still[run - 1])
            --run;
        quiet = (run ? 0 : quiet) + n - run;
    }
#endif

    // Adds the reverb of `in` (n samples) to left and right. Asleep, it wakes on the first sample sent; it falls
    // asleep on the sample its tail has been silent long enough.
#ifdef FOUNDRY_NEON
    FOUNDRY_PLACE (39) void process (const float* in, float* left, float* right, int n, const float* levels = nullptr)
#else
    FOUNDRY_PLACE (39) void process (const float* in, float* left, float* right, int n)
#endif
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
        // Groups of four as far as the tail cannot end in them: it ends on its very sample, below.
        const int run = (n - s) & ~3;
        if (vectorMod && run && quiet + run <= sleepAfter)
        {
            block (in + s, left + s, right + s, run, levels ? levels + s : nullptr);
            if ((s += run) == n)
                return;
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
#ifdef FOUNDRY_NEON
    bool vectorMod = false;
#endif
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
    // Up to a tick of the echoes, in groups of four samples: the same sums in the same order as below, the two sides
    // side by side. Counts the silent samples in `quiet`.
    // Neither end of the line comes up in them, nor the silence slept through (Tape's wow reads up to 0.3 % further back).
    bool settled (int n) const { return w >= 2 && w + n <= size && higher (cur, target) * 1.004f + 8.0f <= (float) real; }
    bool canBlock (int n) const { return !asleep && vectorMod && (n & 3) == 0 && n >= 4 && quiet + n <= sleepAfter && settled (n); }
    template <int kind> [[gnu::always_inline]] void echoes (const float* in, float* left, float* right, float* rev, int n, const float* levels = nullptr)
    {
        alignas (16) float y[16][2];
        const auto tone = toneA, cut = hpA, fb = feedback, goal = target;
        const float sides[] = { lpL, lpR, hpL, hpR };
        auto low = vld1_f32 (sides), high = vld1_f32 (sides + 2);
        float at = cur, head = (float) w;
        const float whole = (float) size;
        float *const a = bl.data(), *const b = br.data();
        for (int i = 0; i < n; ++i)
        {
            at += (goal - at) * 0.0007f;
            float back = at;
            if constexpr (kind == 2)
            {
                wow += wowInc;
                wow -= wow >= 1.0f ? 1.0f : 0.0f;
                back *= 1.0f + 0.003f * sin2piNearest (wow);
            }
            float place = head - back;
            head += 1.0f;
            place += place < 0.0f ? whole : 0.0f;
            const int first = (int) place;
            const float part = place - (float) first;
            const auto l = vld1_f32 (a + first), r = kind == 1 ? vld1_f32 (b + first) : l;
            const auto taps = vtrn_f32 (l, r);
            const auto echo = vmla_n_f32 (taps.val[0], vsub_f32 (taps.val[1], taps.val[0]), part);
            vst1_f32 (y[i], echo);
            low = vmla_n_f32 (low, vsub_f32 (echo, low), tone);
            high = vmla_n_f32 (high, vsub_f32 (low, high), cut);
            const auto f = vsub_f32 (low, high);
            if constexpr (kind == 1)
            {
                // The right line takes the product alone. Adding -0 leaves any number as it is, its sign too.
                const auto out = vmla_n_f32 (vld1_lane_f32 (in + i, vdup_n_f32 (-0.0f), 0), vrev64_f32 (f), fb);
                vst1_lane_f32 (a + w + i, out, 0);
                vst1_lane_f32 (b + w + i, out, 1);
            }
            else
            {
                // The write head and history length advance for both channels.
                b[w + i] = 0.0f;
                const float fl = vget_lane_f32 (f, 0);
                a[w + i] = kind == 2 ? in[i] + fb * tanhFast (1.2f * fl) * 0.95f : in[i] + fb * fl;
            }
        }
        cur = at;
        lpL = vget_lane_f32 (low, 0), lpR = vget_lane_f32 (low, 1);
        hpL = vget_lane_f32 (high, 0), hpR = vget_lane_f32 (high, 1);
        w = w + n == size ? 0 : w + n;
        real = std::min (real + n, size);
        alignas (16) uint16_t still[16];
        for (int i = 0; i < n; i += 4)
        {
            const auto e = vld2q_f32 (y[i]);
            if (levels)
            {
                const auto lv = vld1q_f32 (levels + i);
                vst1q_f32 (left + i, vmlaq_f32 (vld1q_f32 (left + i), e.val[0], lv));
                vst1q_f32 (right + i, vmlaq_f32 (vld1q_f32 (right + i), e.val[1], lv));
            }
            else
            {
                vst1q_f32 (left + i, vmlaq_n_f32 (vld1q_f32 (left + i), e.val[0], level));
                vst1q_f32 (right + i, vmlaq_n_f32 (vld1q_f32 (right + i), e.val[1], level));
            }
            vst1q_f32 (rev + i, vmlaq_n_f32 (vld1q_f32 (rev + i), vmulq_n_f32 (vaddq_f32 (e.val[0], e.val[1]), 0.5f), toRev));
            const auto faint = vcgtq_s32 (phaseBits (vdupq_n_f32 (1e-7f)), phaseBits (vaddq_f32 (vabsq_f32 (e.val[0]), vabsq_f32 (e.val[1]))));
            const auto nothing = vceqq_s32 (vshlq_n_s32 (phaseBits (vld1q_f32 (in + i)), 1), vdupq_n_s32 (0));
            vst1_u16 (still + i, vmovn_u32 (vandq_u32 (faint, nothing)));
        }
        int run = n;
        while (run > 0 && still[run - 1])
            --run;
        quiet = (run ? 0 : quiet) + n - run;
    }
    FOUNDRY_HOT_MEMBER (61, void, clean, (const float* in, float* left, float* right, float* rev, int n, const float* levels = nullptr), (in, left, right, rev, n, levels)) { echoes<0> (in, left, right, rev, n, levels); }
    FOUNDRY_HOT_MEMBER (43, void, pingPong, (const float* in, float* left, float* right, float* rev, int n, const float* levels = nullptr), (in, left, right, rev, n, levels)) { echoes<1> (in, left, right, rev, n, levels); }
    FOUNDRY_HOT_MEMBER (62, void, tape, (const float* in, float* left, float* right, float* rev, int n, const float* levels = nullptr), (in, left, right, rev, n, levels)) { echoes<2> (in, left, right, rev, n, levels); }
    // Ping-pong delay (mode 1, the default) apart, so the generic loop keeps
    // its shape: the same echoes in the same order. ARMv7 only, as the
    // voice outlines.
    [[gnu::noinline]] FOUNDRY_PLACE (70) void processPingPong (const float* in, float* left, float* right, float* rev, int n, int s)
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
#ifdef FOUNDRY_NEON
    FOUNDRY_PLACE (42) void process (const float* in, float* left, float* right, float* rev, int n, const float* levels = nullptr)
#else
    FOUNDRY_PLACE (42) void process (const float* in, float* left, float* right, float* rev, int n)
#endif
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
        // Groups of four as far as nothing asks for a sample at a time.
        const int run = (n - s) & ~3;
        if (vectorMod && run && quiet + run <= sleepAfter && settled (run))
        {
            const auto run4 = mode == 1 ? &Delay::pingPong : mode == 2 ? &Delay::tape : &Delay::clean;
            (this->*run4) (in + s, left + s, right + s, rev + s, run, levels ? levels + s : nullptr);
            if ((s += run) == n)
                return;
        }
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
