// The voices' loops for the SP-16's processor (an ARMv7 Cortex-A9). voice.h says what each circuit is and holds the
// loops every other edition runs. These give the same samples to the last bit (`make sp16-neon-parity`), and leave the
// same state behind: the same sums and products in the same order, with the state held in registers across the run and
// whatever does not depend on the sample before it worked out four at a time.
//
// They run only while the audio thread rounds to nearest and flushes subnormals, as the vector unit always does
// (Shared::neon). ARMv7's vmla rounds its product before it adds, so it is a product and a sum like any other.
//
// Runs are at most a tick long. Arrays are a little longer than that, so a vector may cover the samples past the run's
// end: those lanes are worked out and never heard.
#pragma once

#include "voice.h"

#ifdef FOUNDRY_NEON
namespace foundry::fast
{
using F2 = float32x2_t;
using F4 = float32x4_t;
using F4x4 = float32x4x4_t;
struct alignas (16) Run
{
    float at[tick + 8];
    operator float*() { return at; }
};

// --- Small parts -------------------------------------------------------------------------------------------------
[[gnu::always_inline]] inline uint32_t stir (uint32_t s)
{
    s ^= s << 13;
    s ^= s >> 17;
    return s ^ (s << 5);
}
[[gnu::always_inline]] inline int32x2_t twoWords (uint32_t a, uint32_t b)
{
    int32x2_t d;
    asm ("vmov %P0, %1, %2" : "=w"(d) : "r"(a), "r"(b));
    return d;
}
// What n calls of Noise::next give.
FOUNDRY_HOT (26, void, noise, (Noise& from, float* to, int n), (from, to, n))
{
    uint32_t s = from.s;
    int i = 0;
    for (; i + 4 <= n; i += 4)
    {
        const uint32_t a = stir (s), b = stir (a), c = stir (b);
        s = stir (c);
        vst1q_f32 (to + i, vcvtq_n_f32_s32 (vcombine_s32 (twoWords (a, b), twoWords (c, s)), 31));
    }
    for (; i < n; ++i)
    {
        s = stir (s);
        to[i] = (float) (int32_t) s * (1.0f / 2147483648.0f);
    }
    from.s = s;
}
[[gnu::always_inline]] inline void skipNoise (Noise& from, int n)
{
    uint32_t s = from.s;
    do s = stir (s);
    while (--n);
    from.s = s;
}

// p - 1 where p has reached 1, else p, for p in [0, 2). Under 1 the difference is negative: as a word, the larger.
[[gnu::always_inline]] inline F4 wrapOnce (F4 p, F4 one)
{
    return vreinterpretq_f32_u32 (vminq_u32 (vreinterpretq_u32_f32 (p), vreinterpretq_u32_f32 (vsubq_f32 (p, one))));
}
[[gnu::always_inline]] inline F2 wrapOnce (F2 p, F2 one)
{
    return vreinterpret_f32_u32 (vmin_u32 (vreinterpret_u32_f32 (p), vreinterpret_u32_f32 (vsub_f32 (p, one))));
}
// ARMv7 divides one lane at a time.
[[gnu::always_inline]] inline F4 divide (F4 a, F4 b)
{
    register F4 q asm ("q0") = a;
    register F4 d asm ("q1") = b;
    asm ("vdiv.f32 s0, s0, s4" : "+w"(q) : "w"(d));
    asm ("vdiv.f32 s1, s1, s5" : "+w"(q) : "w"(d));
    asm ("vdiv.f32 s2, s2, s6" : "+w"(q) : "w"(d));
    asm ("vdiv.f32 s3, s3, s7" : "+w"(q) : "w"(d));
    return q;
}
// tanhFast, `limited` when the caller knows |x| <= 3.
template <bool limited = false> [[gnu::always_inline]] inline F4 tanh4 (F4 x)
{
    if constexpr (!limited)
        x = vminq_f32 (vmaxq_f32 (x, vdupq_n_f32 (-3.0f)), vdupq_n_f32 (3.0f));
    const auto x2 = vmulq_f32 (x, x);
    const auto k27 = vdupq_n_f32 (27.0f);
    return divide (vmulq_f32 (x, vaddq_f32 (k27, x2)), vmlaq_n_f32 (k27, x2, 9.0f));
}
// shapedTriangle for wrapped phases.
template <bool limited> [[gnu::always_inline]] inline F4 triangle4 (F4 phase, float drive, float norm)
{
    const auto one = vdupq_n_f32 (1.0f);
    const auto t = wrapOnce (vaddq_f32 (phase, vdupq_n_f32 (0.25f)), one);
    const auto y = vmlsq_n_f32 (one, vabdq_f32 (t, vdupq_n_f32 (0.5f)), 4.0f);
    return vmulq_n_f32 (tanh4<limited> (vmulq_n_f32 (y, drive)), norm);
}
// sin2pi for wrapped phases, as phaseSines.
[[gnu::always_inline]] inline F4 sines4 (F4 p)
{
    auto x = vbslq_f32 (vcgtq_s32 (phaseBits (p), phaseBits (vdupq_n_f32 (0.25f))), vsubq_f32 (vdupq_n_f32 (0.5f), p), p);
    x = vbslq_f32 (vcgeq_s32 (phaseBits (p), phaseBits (vdupq_n_f32 (0.75f))), vsubq_f32 (p, vdupq_n_f32 (1.0f)), x);
    const auto t = vmulq_n_f32 (x, 2.0f * pi);
    const auto t2 = vmulq_f32 (t, t);
    auto y = vmlaq_n_f32 (vdupq_n_f32 (sinC5), t2, sinC7);
    y = vmlaq_f32 (vdupq_n_f32 (sinC3), t2, y);
    y = vmlaq_f32 (vdupq_n_f32 (sinC1), t2, y);
    return vmulq_f32 (t, y);
}

// --- Filters side by side ------------------------------------------------------------------------------------------
// Svf::run in lanes: low and band as there, `kb` k times the band (the band pass's answer), `high` the high pass's.
static_assert (sizeof (Svf) == 6 * sizeof (float));
struct Duo
{
    F2 ic1, ic2, a1, a2, a3, k;
    [[gnu::always_inline]] Duo (const Svf& a, const Svf& b)
    {
        const auto state = vtrn_f32 (vld1_f32 (&a.ic1), vld1_f32 (&b.ic1));
        const auto near = vtrn_f32 (vld1_f32 (&a.a1), vld1_f32 (&b.a1));
        const auto far = vtrn_f32 (vld1_f32 (&a.a3), vld1_f32 (&b.a3));
        ic1 = state.val[0], ic2 = state.val[1];
        a1 = near.val[0], a2 = near.val[1];
        a3 = far.val[0], k = far.val[1];
    }
    [[gnu::always_inline]] void keep (Svf& a, Svf& b) const
    {
        const auto state = vtrn_f32 (ic1, ic2);
        vst1_f32 (&a.ic1, state.val[0]);
        vst1_f32 (&b.ic1, state.val[1]);
    }
    [[gnu::always_inline]] void run (F2 x, F2& low, F2& kb)
    {
        const auto v3 = vsub_f32 (x, ic2);
        const auto band = vmla_f32 (vmul_f32 (a1, ic1), a2, v3);
        low = vmla_f32 (vmla_f32 (ic2, a2, ic1), a3, v3);
        ic1 = vsub_f32 (vadd_f32 (band, band), ic1);
        ic2 = vsub_f32 (vadd_f32 (low, low), ic2);
        kb = vmul_f32 (k, band);
    }
};
struct Quad
{
    F4 ic1, ic2, a1, a2, a3, k;
    [[gnu::always_inline]] Quad (const Svf& a, const Svf& b, const Svf& c, const Svf& d)
    {
        auto four = [&] (float Svf::* from, F4& first, F4& second) {
            const auto t = vtrnq_f32 (vcombine_f32 (vld1_f32 (&(a.*from)), vld1_f32 (&(c.*from))),
                                      vcombine_f32 (vld1_f32 (&(b.*from)), vld1_f32 (&(d.*from))));
            first = t.val[0], second = t.val[1];
        };
        four (&Svf::ic1, ic1, ic2);
        four (&Svf::a1, a1, a2);
        four (&Svf::a3, a3, k);
    }
    [[gnu::always_inline]] void keep (Svf& a, Svf& b, Svf& c, Svf& d) const
    {
        const auto t = vtrnq_f32 (ic1, ic2);
        vst1_f32 (&a.ic1, vget_low_f32 (t.val[0]));
        vst1_f32 (&b.ic1, vget_low_f32 (t.val[1]));
        vst1_f32 (&c.ic1, vget_high_f32 (t.val[0]));
        vst1_f32 (&d.ic1, vget_high_f32 (t.val[1]));
    }
    [[gnu::always_inline]] void run (F4 x, F4& low, F4& kb)
    {
        const auto v3 = vsubq_f32 (x, ic2);
        const auto band = vmlaq_f32 (vmulq_f32 (a1, ic1), a2, v3);
        low = vmlaq_f32 (vmlaq_f32 (ic2, a2, ic1), a3, v3);
        ic1 = vsubq_f32 (vaddq_f32 (band, band), ic1);
        ic2 = vsubq_f32 (vaddq_f32 (low, low), ic2);
        kb = vmulq_f32 (k, band);
    }
};

// Svf::run, in the loop that asks for it.
[[gnu::always_inline]] inline void filterStep (Svf& f, float x, float& low, float& band)
{
    const float v3 = x - f.ic2;
    band = f.a1 * f.ic1 + f.a2 * v3;
    low = f.ic2 + f.a2 * f.ic1 + f.a3 * v3;
    f.ic1 = 2.0f * band - f.ic1;
    f.ic2 = 2.0f * low - f.ic2;
}

// Passes several voices share. One copy of each: GCC does not place a template's instances, so each has a function.
enum class Pass { low, band, high };
template <Pass pass> [[gnu::always_inline]] inline void filter (Svf& f, const float* in, float* out, int n)
{
    Svf s = f;
    for (int i = 0; i < n; ++i)
    {
        const float x = in[i];
        float low, band;
        filterStep (s, x, low, band);
        out[i] = pass == Pass::low ? low : pass == Pass::band ? band * s.k : x - s.k * band - low;
    }
    f.ic1 = s.ic1, f.ic2 = s.ic2;
}
FOUNDRY_HOT (27, void, filterLow, (Svf& f, const float* in, float* out, int n), (f, in, out, n)) { filter<Pass::low> (f, in, out, n); }
FOUNDRY_HOT (28, void, filterBand, (Svf& f, const float* in, float* out, int n), (f, in, out, n)) { filter<Pass::band> (f, in, out, n); }
FOUNDRY_HOT (29, void, filterHigh, (Svf& f, const float* in, float* out, int n), (f, in, out, n)) { filter<Pass::high> (f, in, out, n); }
template <Pass pass> [[gnu::always_inline]] inline F2 answer (F2 x, F2 low, F2 kb)
{
    return pass == Pass::low ? low : pass == Pass::band ? kb : vsub_f32 (vsub_f32 (x, kb), low);
}
// Two filters on one input.
template <Pass one, Pass two> [[gnu::always_inline]] inline void filterBoth (Svf& a, Svf& b, const float* in, float* first, float* second, int n)
{
    Duo f (a, b);
    for (int i = 0; i < n; ++i)
    {
        const auto x = vld1_dup_f32 (in + i);
        F2 low, kb;
        f.run (x, low, kb);
        vst1_lane_f32 (first + i, answer<one> (x, low, kb), 0);
        vst1_lane_f32 (second + i, answer<two> (x, low, kb), 1);
    }
    f.keep (a, b);
}
FOUNDRY_HOT (30, void, filterHighBand, (Svf& a, Svf& b, const float* in, float* first, float* second, int n), (a, b, in, first, second, n))
{
    filterBoth<Pass::high, Pass::band> (a, b, in, first, second, n);
}
FOUNDRY_HOT (54, void, filterBandBand, (Svf& a, Svf& b, const float* in, float* first, float* second, int n), (a, b, in, first, second, n))
{
    filterBoth<Pass::band, Pass::band> (a, b, in, first, second, n);
}
FOUNDRY_HOT (55, void, filterBandHigh, (Svf& a, Svf& b, const float* in, float* first, float* second, int n), (a, b, in, first, second, n))
{
    filterBoth<Pass::band, Pass::high> (a, b, in, first, second, n);
}
// The second filter on the first one's answer, a sample behind it.
template <Pass one, Pass two> [[gnu::always_inline]] inline void filterRow (Svf& a, Svf& b, const float* in, float* first, float* second, int n)
{
    auto alone = [] (Svf& f, Pass pass, float x) {
        float low, band;
        f.run (x, low, band);
        return pass == Pass::low ? low : pass == Pass::band ? band * f.k : x - f.k * band - low;
    };
    // Only the 909 snare also needs the first filter's output.
    float last = alone (a, one, in[0]);
    if (first) first[0] = last;
    if (n > 1)
    {
        Duo f (a, b);
        auto between = vdup_n_f32 (last);
        for (int i = 1; i < n; ++i)
        {
            const auto x = vld1_lane_f32 (in + i, between, 0);
            F2 low, kb;
            f.run (x, low, kb);
            between = vdup_lane_f32 (answer<one> (x, low, kb), 0);
            if (first) vst1_lane_f32 (first + i, between, 0);
            vst1_lane_f32 (second + i - 1, answer<two> (x, low, kb), 1);
        }
        f.keep (a, b);
        last = vget_lane_f32 (between, 0);
    }
    second[n - 1] = alone (b, two, last);
}
FOUNDRY_HOT (15, void, filterHighHigh, (Svf& a, Svf& b, const float* in, float* out, int n), (a, b, in, out, n))
{
    filterRow<Pass::high, Pass::high> (a, b, in, nullptr, out, n);
}
FOUNDRY_HOT (16, void, filterLowHigh, (Svf& a, Svf& b, const float* in, float* first, float* second, int n), (a, b, in, first, second, n))
{
    filterRow<Pass::low, Pass::high> (a, b, in, first, second, n);
}
FOUNDRY_HOT (56, void, filterHighLow, (Svf& a, Svf& b, const float* in, float* out, int n), (a, b, in, out, n))
{
    filterRow<Pass::high, Pass::low> (a, b, in, nullptr, out, n);
}
// The low pass on `io` and `share` of the band pass's answer to `in`, a sample behind it.
FOUNDRY_HOT (17, void, filterAdded, (Svf& band, Svf& low, const float* in, float share, float* io, int n), (band, low, in, share, io, n))
{
    float l, b;
    filterStep (band, in[0], l, b);
    float next = io[0] + share * (b * band.k);
    if (n > 1)
    {
        Duo f (band, low);
        const auto part = vset_lane_f32 (share, vdup_n_f32 (0.0f), 0);
        auto x = vld1_lane_f32 (&next, vdup_n_f32 (0.0f), 1);
        for (int i = 1; i < n; ++i)
        {
            x = vld1_lane_f32 (in + i, x, 0);
            F2 lows, kb;
            f.run (x, lows, kb);
            // The added sample goes into the lane beside it, where the next step reads it.
            x = vdup_lane_f32 (vmla_f32 (vld1_dup_f32 (io + i), kb, part), 0);
            vst1_lane_f32 (io + i - 1, lows, 1);
        }
        f.keep (band, low);
        next = vget_lane_f32 (x, 1);
    }
    filterStep (low, next, l, b);
    io[n - 1] = l;
}
// The same filter on each side.
template <Pass pass> [[gnu::always_inline]] inline void filterPair (Svf& a, Svf& b, float* left, float* right, int n)
{
    Duo f (a, b);
    for (int i = 0; i < n; ++i)
    {
        const auto x = vld1_lane_f32 (right + i, vld1_dup_f32 (left + i), 1);
        F2 low, kb;
        f.run (x, low, kb);
        const auto y = answer<pass> (x, low, kb);
        vst1_lane_f32 (left + i, y, 0);
        vst1_lane_f32 (right + i, y, 1);
    }
    f.keep (a, b);
}
FOUNDRY_HOT (45, void, filterPairLow, (Svf& a, Svf& b, float* left, float* right, int n), (a, b, left, right, n)) { filterPair<Pass::low> (a, b, left, right, n); }
FOUNDRY_HOT (46, void, filterPairHigh, (Svf& a, Svf& b, float* left, float* right, int n), (a, b, left, right, n)) { filterPair<Pass::high> (a, b, left, right, n); }
// Four envelopes falling side by side: row i holds them before their (i + 1)th step.
struct Falls
{
    alignas (16) float at[tick][4];
    [[gnu::always_inline]] void run (float& a, float& b, float& c, float& d, float fa, float fb, float fc, float fd, int n)
    {
        alignas (16) float now[4] = { a, b, c, d };
        alignas (16) const float fall[4] = { fa, fb, fc, fd };
        auto e = vld1q_f32 (now);
        const auto by = vld1q_f32 (fall);
        for (int i = 0; i < n; ++i)
        {
            vst1q_f32 (at[i], e);
            e = vmulq_f32 (e, by);
        }
        vst1q_f32 (now, e);
        a = now[0], b = now[1], c = now[2], d = now[3];
    }
};
// Resonator::tuneLow, its result in the caller's registers.
[[gnu::always_inline]] inline void tuneLow (float r, float cycles, float& c, float& s)
{
    if (__builtin_expect (cycles > 0.05f, 0))
    {
        Resonator slow;
        slow.r = r;
        slow.tuneNearest (cycles);
        c = slow.c, s = slow.s;
        return;
    }
    const float w = 2.0f * pi * cycles, w2 = w * w;
    const float c4 = cycles > 0.03f ? 1.0f / 24.0f - w2 * (1.0f / 720.0f) : 1.0f / 24.0f;
    c = r * (1.0f - w2 * (0.5f - w2 * c4));
    s = r * w * (1.0f - w2 * (1.0f / 6.0f) * (1.0f - w2 * (1.0f / 20.0f)));
}
// Resonator::tune, then its ring: the cosine and the sine side by side. For a resonator retuned every sample.
[[gnu::always_inline]] inline float tunedRing (Resonator& o, float cycles)
{
    if (__builtin_expect (o.r > 0.999998f || ! (std::fabs (cycles) < 0x1p20f), 0))
    {
        o.tuneNearest (cycles);
        return o.ring();
    }
    const auto sign = vdup_n_u32 (0x80000000u);
    auto x = vset_lane_f32 (cycles + 0.25f, vdup_n_f32 (cycles), 0);
    // Less the nearest whole number, with rint's signed zero; then folded to a quarter.
    const auto bias = vbsl_f32 (sign, x, vdup_n_f32 (0x1p23f));
    x = vsub_f32 (x, vbsl_f32 (sign, x, vsub_f32 (vadd_f32 (x, bias), bias)));
    const auto folded = vsub_f32 (vbsl_f32 (sign, x, vdup_n_f32 (0.5f)), x);
    x = vbsl_f32 (vcgt_s32 (phaseBits (vabs_f32 (x)), phaseBits (vdup_n_f32 (0.25f))), folded, x);
    const auto t = vmul_n_f32 (x, 2.0f * pi), t2 = vmul_f32 (t, t);
    auto y = vmla_n_f32 (vdup_n_f32 (sinC5), t2, sinC7);
    y = vmla_f32 (vdup_n_f32 (sinC3), t2, y);
    y = vmla_f32 (vdup_n_f32 (sinC1), t2, y);
    const auto turn = vmul_n_f32 (vmul_f32 (t, y), o.r);
    vst1_f32 (&o.c, turn);
    const auto now = vld1_f32 (&o.re);
    const auto across = vreinterpret_f32_u32 (veor_u32 (vreinterpret_u32_f32 (vrev64_f32 (now)), vset_lane_u32 (0x80000000u, vdup_n_u32 (0), 0)));
    vst1_f32 (&o.re, vmla_lane_f32 (vmul_lane_f32 (now, turn, 0), across, turn, 1));
    return vget_lane_f32 (now, 0);
}
// Two resonators' Resonator::ring.
struct Rings
{
    F2 re, im, c, s;
    [[gnu::always_inline]] Rings (const Resonator& a, const Resonator& b)
    {
        const auto now = vtrn_f32 (vld1_f32 (&a.re), vld1_f32 (&b.re));
        const auto turn = vtrn_f32 (vld1_f32 (&a.c), vld1_f32 (&b.c));
        re = now.val[0], im = now.val[1], c = turn.val[0], s = turn.val[1];
    }
    [[gnu::always_inline]] F2 ring()
    {
        const auto y = re;
        const auto next = vmls_f32 (vmul_f32 (c, re), s, im);
        im = vmla_f32 (vmul_f32 (s, re), c, im);
        re = next;
        return y;
    }
    [[gnu::always_inline]] void keep (Resonator& a, Resonator& b) const
    {
        const auto now = vtrn_f32 (re, im);
        vst1_f32 (&a.re, now.val[0]);
        vst1_f32 (&b.re, now.val[1]);
    }
};
static_assert (sizeof (Resonator) == 5 * sizeof (float));

// --- Kick ----------------------------------------------------------------------------------------------------------
FOUNDRY_HOT (10, bool, kick909, (Voice& v, float* out, int n), (v, out, n))
{
    Run phase, held, hiss;
    {
        const float base = v.hz * v.lfoPitch * v.invRate, pcoef = v.pcoef, bend = v.bendMul, fall = v.ec[0], hold = v.x[5];
        float penv = v.penv, p = v.ph[0], e0 = v.e[0], e3 = v.e[3];
        for (int i = 0; i < n; ++i)
        {
            penv *= pcoef;
            p += base * (1.0f + bend * penv);
            p = wrapPhase (p);
            phase[i] = p;
            held[i] = e0 + e3;
            e3 = fall * (e3 + hold * e0);
            e0 *= fall;
        }
        v.penv = penv, v.ph[0] = p, v.e[0] = e0, v.e[3] = e3;
    }
    noise (v.noise, hiss, n);
    const auto full = vdupq_n_f32 (1.0f), lean = vdupq_n_f32 (v.x[4]);
    for (int i = 0; i < n; i += 4)
    {
        const auto w = triangle4<false> (vld1q_f32 (phase + i), v.x[1], v.x[2]);
        const auto side = vbslq_f32 (vcltq_s32 (phaseBits (w), vdupq_n_s32 (0)), full, lean);
        vst1q_f32 (held + i, vmulq_f32 (vld1q_f32 (held + i), vmulq_f32 (w, side)));
    }
    const float couple = v.couple, tone = v.lpa[0], f1 = v.ec[1], f2 = v.ec[2];
    float e1 = v.e[1], e2 = v.e[2], lp0 = v.lp[0], lp1 = v.lp[1];
    for (int i = 0; i < n; ++i)
    {
        float y = held[i];
        lp1 += (y - lp1) * couple;
        y -= lp1;
        const float click = e2 * hiss[i] + e1;
        e1 *= f1, e2 *= f2;
        lp0 += (click - lp0) * tone;
        out[i] = y + lp0;
    }
    v.e[1] = e1, v.e[2] = e2, v.lp[0] = lp0, v.lp[1] = lp1;
    return v.e[0] + v.e[3] > silent || e2 > silent || std::fabs (lp0) > silent || std::fabs (lp1) > silent;
}
FOUNDRY_HOT (50, bool, kickRing, (Voice& v, float* out, int n), (v, out, n))
{
    const bool is808 = v.model == m808;
    const float base = v.hz * v.lfoPitch * v.invRate, excite = v.x[0], sigh = v.x[3], asym = v.x[4];
    const float pcoef = v.pcoef, bend = v.bendMul, boost = v.ec[3], tone = v.lpa[0], r = v.res[0].r;
    float re = v.res[0].re, im = v.res[0].im, c = v.res[0].c, s = v.res[0].s;
    float penv = v.penv, last = v.lastFc, e3 = v.e[3], lp = v.lp[0];
    Resonator click = v.res[1];
    for (int i = 0; i < n; ++i)
    {
        const float y = re;
        penv *= pcoef;
        float fc = base * (1.0f + bend * penv);
        if (y < -0.05f)
            fc *= 1.0f + sigh * (-y - 0.05f);
        if (fc != last)
            tuneLow (r, fc, c, s), last = fc;
        const float next = c * re - s * im;
        im = s * re + c * im;
        re = next;
        float w = y * (1.0f + e3);
        e3 *= boost;
        if (w < 0.0f)
            w *= 1.0f + asym * lower (1.0f, -w);
        if (!is808)
            w += click.ring();
        lp += (w - lp) * tone;
        w = rails (lp);
        if (excite > 0.0f)
            w += excite * (tanhFast (3.0f * w) - w);
        out[i] = w;
    }
    v.res[0].re = re, v.res[0].im = im, v.res[0].c = c, v.res[0].s = s;
    v.penv = penv, v.lastFc = last, v.e[3] = e3, v.lp[0] = lp;
    if (!is808)
        v.res[1] = click;
    return v.res[0].size() > silent || (!is808 && v.res[1].size() > silent) || std::fabs (lp) > silent;
}

// --- Rim shot --------------------------------------------------------------------------------------------------------
FOUNDRY_HOT (20, bool, rim, (Voice& v, float* out, int n), (v, out, n))
{
    const bool three = v.model == m909, vca = v.model == m808;
    Run y, hiss;
    alignas (16) float two[tick + 4][2];
    if (v.x[2] > 0.0f) // O1 swings O2
    {
        const float base = v.hz * v.lfoPitch * v.ratio * v.invRate;
        for (int i = 0; i < n; ++i)
        {
            two[i][0] = v.res[0].ring();
            two[i][1] = tunedRing (v.res[1], base * (1.0f + v.x[2] * two[i][0]));
        }
    }
    else
    {
        Rings r (v.res[0], v.res[1]);
        for (int i = 0; i < n; ++i)
            vst1_f32 (two[i], r.ring());
        r.keep (v.res[0], v.res[1]);
    }
    if (three)
    {
        Resonator r = v.res[2];
        for (int i = 0; i < n; ++i)
            y[i] = 0.5f * r.ring();
        v.res[2] = r;
    }
    Falls e;
    e.run (v.e[0], v.e[1], v.e[2], v.e[3], vca ? v.ec[0] : 1.0f, v.ec[1], v.ec[2], 1.0f, n);
    noise (v.noise, hiss, n);
    if (vca) // the 808's: its strike's highs
        filterHigh (v.f[0], hiss, hiss, n);
    else
        filterBand (v.f[0], hiss, hiss, n);
    for (int i = 0; i < n; i += 4)
    {
        const auto o = vld2q_f32 (two[i]);
        const auto fall = vld4q_f32 (e.at[i]);
        auto sum = vmlaq_n_f32 (vmulq_n_f32 (o.val[0], v.x[0]), o.val[1], v.x[1]);
        if (three)
            sum = vaddq_f32 (sum, vld1q_f32 (y + i));
        if (vca)
            sum = vmulq_f32 (vmulq_n_f32 (fall.val[0], 0.6f), tanh4 (vmulq_n_f32 (sum, 3.0f)));
        vst1q_f32 (y + i, vaddq_f32 (vmlaq_f32 (sum, vld1q_f32 (hiss + i), fall.val[1]), fall.val[2]));
    }
    filterHigh (v.f[1], y, out, n);
    if (!vca)
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (out + i, vmulq_n_f32 (vld1q_f32 (out + i), 0.55f));
    return (v.e[0] > silent && (v.res[0].size() > silent || v.res[1].size() > silent || (three && v.res[2].size() > silent)))
        || v.e[1] > silent || v.e[2] > silent;
}

// --- Snare -----------------------------------------------------------------------------------------------------------
FOUNDRY_HOT (11, bool, snare909, (Voice& v, float* out, int n), (v, out, n))
{
    const float base = v.hz * v.lfoPitch * v.invRate, ratio = v.ratio, swing = 1.5f * v.x[2];
    alignas (16) float phase[tick + 4][2];
    Run fc, hiss, low, high, swell;
    float penv = v.penv;
    if (swing == 0.0f)
    {
        const float both[] = { 1.0f, ratio };
        const auto detune = vld1_f32 (both);
        auto p = vld1_f32 (v.ph);
        for (int i = 0; i < n; ++i)
        {
            float f = base;
            if (penv > 1e-5f)
            {
                penv *= v.pcoef;
                f = base * (1.0f + v.bendMul * penv);
            }
            p = vmla_n_f32 (p, detune, f);
            p = vsub_f32 (p, vcvt_f32_u32 (vcvt_u32_f32 (p)));
            vst1_f32 (phase[i], p);
        }
        vst1_f32 (v.ph, p);
    }
    else
    {
        float p = v.ph[0];
        for (int i = 0; i < n; ++i)
        {
            float f = base;
            if (penv > 1e-5f)
            {
                penv *= v.pcoef;
                f = base * (1.0f + v.bendMul * penv);
            }
            fc[i] = f;
            p = wrapPhase (p + f);
            phase[i][0] = p;
        }
        v.ph[0] = p;
    }
    v.penv = penv;
    Falls e;
    e.run (v.e[0], v.e[1], v.e[2], v.e[3], v.ec[0], v.ec[1], v.ec[2], v.ec[3], n);
    if (swing != 0.0f) // the first swings the second's pitch
    {
        float p = v.ph[1];
        for (int i = 0; i < n; ++i)
        {
            const float y1 = e.at[i][0] * shapedTriangle (phase[i][0], v.x[3], v.x[4]);
            p += fc[i] * ratio * (1.0f + swing * y1);
            p = wrapModulatedPhase (p);
            phase[i][1] = p;
        }
        v.ph[1] = p;
    }
    noise (v.noise, hiss, n);
    filterLowHigh (v.f[0], v.f[1], hiss, low, high, n);
    {
        const float rise = v.lpa[1];
        float s = v.lp[1];
        for (int i = 0; i < n; ++i)
            swell[i] = s += (1.0f - s) * rise;
        v.lp[1] = s;
    }
    for (int i = 0; i < n; i += 4)
    {
        const auto p = vld2q_f32 (phase[i]);
        const auto fall = vld4q_f32 (e.at[i]);
        const auto y1 = vmulq_f32 (fall.val[0], triangle4<true> (p.val[0], v.x[3], v.x[4]));
        const auto y2 = vmulq_f32 (fall.val[3], triangle4<true> (p.val[1], v.x[3], v.x[4]));
        const auto nz = vmulq_f32 (vmlaq_f32 (vmulq_f32 (vld1q_f32 (high + i), fall.val[1]), vld1q_f32 (low + i), fall.val[2]), vld1q_f32 (swell + i));
        vst1q_f32 (out + i, vaddq_f32 (vmlaq_n_f32 (vmulq_n_f32 (y1, v.x[0]), y2, v.x[1]), nz));
    }
    return v.e[0] + v.e[3] > silent || v.e[1] > silent;
}
FOUNDRY_HOT (51, bool, snareRing, (Voice& v, float* out, int n), (v, out, n))
{
    const float base = v.hz * v.lfoPitch * v.invRate;
    alignas (16) float two[tick + 4][2];
    Run hiss, nz;
    int i = 0;
    for (float penv = v.penv; i < n; ++i)
    {
        const bool sweeping = penv > 1e-5f;
        if (!sweeping && v.x[2] == 0.0f)
            break;
        float fc = base;
        if (sweeping)
        {
            penv *= v.pcoef;
            fc = base * (1.0f + v.bendMul * penv);
            v.penv = penv;
            two[i][0] = tunedRing (v.res[0], fc);
        }
        else
            two[i][0] = v.res[0].ring();
        two[i][1] = tunedRing (v.res[1], fc * v.ratio * (1.0f + 1.5f * v.x[2] * two[i][0]));
    }
    if (i < n)
    {
        Rings r (v.res[0], v.res[1]);
        for (; i < n; ++i)
            vst1_f32 (two[i], r.ring());
        r.keep (v.res[0], v.res[1]);
    }
    noise (v.noise, hiss, n);
    filterHighLow (v.f[0], v.f[1], hiss, nz, n);
    {
        const float fall = v.ec[1];
        float e = v.e[1];
        for (i = 0; i < n; ++i)
        {
            nz[i] *= e;
            e *= fall;
        }
        v.e[1] = e;
    }
    for (i = 0; i < n; i += 4)
    {
        const auto o = vld2q_f32 (two[i]);
        vst1q_f32 (out + i, vaddq_f32 (vmlaq_n_f32 (vmulq_n_f32 (o.val[0], v.x[0]), o.val[1], v.x[1]), vld1q_f32 (nz + i)));
    }
    if (v.model == m606)
        filterHigh (v.f[2], out, out, n);
    return v.res[0].size() + v.res[1].size() > silent || v.e[1] > silent;
}

// --- Hand clap -------------------------------------------------------------------------------------------------------
FOUNDRY_HOT (21, bool, clap, (Voice& v, float* out, int n), (v, out, n))
{
    Run hiss, band, wide, burst, room;
    {
        const float rampStep = v.x[4] / (float) v.rampLen;
        float e0 = v.e[0], e1 = v.e[1], f0 = v.ec[0];
        const float f1 = v.ec[1];
        int count = v.count;
        for (int i = 0; i < n; ++i, ++count)
        {
            if (v.burstsLeft > 0 && count >= v.countNext) // burst k starts k gaps after the hit
            {
                e0 = v.x[4];
                --v.burstsLeft;
                f0 = v.burstsLeft > 0 ? v.x[5] : v.x[6];
                v.countNext += v.burstGap;
            }
            if (count <= v.rampLen)
                e1 = rampStep * (float) count;
            else
                e1 *= f1;
            burst[i] = e0;
            room[i] = e1;
            e0 *= f0;
        }
        v.count = count;
        v.e[0] = e0, v.e[1] = e1, v.ec[0] = f0;
    }
    noise (v.noise, hiss, n);
    if (v.x[2] > 0.0f)
    {
        filterBandBand (v.f[0], v.f[1], hiss, band, wide, n);
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (band + i, vmlaq_n_f32 (vld1q_f32 (band + i), vld1q_f32 (wide + i), v.x[2]));
    }
    else
        filterBand (v.f[0], hiss, band, n);
    {
        const float a = v.lpa[0], dry = v.x[0], wet = v.x[1];
        float lp = v.lp[0];
        for (int i = 0; i < n; ++i)
        {
            const float b = band[i];
            lp += (b - lp) * a;
            band[i] = dry * b * burst[i] + wet * lp * room[i];
        }
        v.lp[0] = lp;
    }
    filterHigh (v.f[2], band, band, n);
    {
        const float a = v.lpa[1], dark = 1.0f - v.x[3], bright = 1.0f + v.x[3], gain = clapGain[v.model];
        float lp = v.lp[1];
        for (int i = 0; i < n; ++i)
        {
            const float y = band[i];
            lp += (y - lp) * a;
            out[i] = (lp * dark + (y - lp) * bright) * gain;
        }
        v.lp[1] = lp;
    }
    return v.burstsLeft > 0 || v.e[0] > silent || v.count <= v.rampLen || v.e[1] > silent;
}

// --- Tom and conga -----------------------------------------------------------------------------------------------------
// The rings from a retuning on that takes one above tuneLow's range.
[[gnu::noinline, gnu::cold]] inline void highTom (Voice& v, float* out, int n, float base)
{
    const bool second = v.x[1] > 0.0f, shape = v.x[2] > 0.0f;
    for (int i = 0; i < n; ++i)
    {
        if ((++v.count & 3) == 0)
        {
            v.penv *= v.pcoef;
            const float fc = base * (1.0f + v.x[5] * 0.75f * v.res[0].size() + v.x[6] * v.penv);
            v.res[0].tuneLow (fc);
            if (second)
                v.res[1].tuneLow (fc * v.ratio);
        }
        float y = v.res[0].ring();
        if (shape)
        {
            const float size = v.res[0].size() + 1e-9f, w = y / size;
            y += v.x[2] * (tanhFast (v.x[3] * w) * v.x[4] - w) * size;
        }
        out[i] = v.x[0] * y + (second ? v.x[1] * v.res[1].ring() : 0.0f);
    }
}
[[gnu::always_inline]] inline bool tomTail (Voice& v, float* out, int n, bool vco)
{
    Run hiss;
    // Color. With none of it left the noise only moves on.
    if (v.e[1] == 0.0f && v.lp[0] == 0.0f && v.lp[1] == 0.0f)
    {
        v.lp[0] = v.lp[1] = 0.0f; // as a sample of nothing leaves them: +0
        skipNoise (v.noise, n);
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (out + i, vaddq_f32 (vld1q_f32 (out + i), vdupq_n_f32 (0.0f)));
    }
    else
    {
        noise (v.noise, hiss, n);
        const float fall = v.ec[1], a = v.lpa[0];
        float e = v.e[1], lp0 = v.lp[0], lp1 = v.lp[1];
        for (int i = 0; i < n; ++i)
        {
            const float nz = hiss[i] * e;
            e *= fall;
            lp0 += (nz - lp0) * a;
            lp1 += (lp0 - lp1) * a;
            out[i] += 2.0f * lp1;
        }
        v.e[1] = e, v.lp[0] = lp0, v.lp[1] = lp1;
    }
    // Attack, Detail and Tone, over the tom.
    if (v.e[2] > 0.0f)
    {
        const float fall = v.ec[2];
        float e = v.e[2];
        Noise click = v.clickNoise;
        for (int i = 0; i < n && e > 0.0f; ++i)
        {
            out[i] += e * (0.6f + 0.5f * click.next());
            e *= fall;
        }
        v.e[2] = e, v.clickNoise = click;
    }
    if (v.x[7] > 0.0f)
    {
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (hiss + i, tanh4 (vmulq_n_f32 (vld1q_f32 (out + i), 8.0f)));
        filterHigh (v.f[2], hiss, hiss, n);
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (out + i, vmlaq_n_f32 (vld1q_f32 (out + i), vld1q_f32 (hiss + i), v.x[7]));
    }
    if (v.x[8] == 1.0f)
        filterLow (v.f[3], out, out, n);
    else if (v.x[8] == 2.0f)
        filterHigh (v.f[3], out, out, n);
    const float body = vco ? v.e[0] : v.res[0].size() + v.res[1].size();
    return body > silent || v.e[1] > silent || std::fabs (v.lp[1]) > silent || v.e[2] > silent;
}
FOUNDRY_HOT (18, bool, tom909, (Voice& v, float* out, int n), (v, out, n))
{
    const float base = v.hz * v.lfoPitch * v.invRate;
    const bool second = v.x[1] > 0.0f, shape = v.x[2] > 0.0f;
    {
        alignas (16) float phase[tick + 4][2];
        Run level;
        {
            const float both[] = { 1.0f, v.ratio };
            const auto detune = vld1_f32 (both);
            const float pcoef = v.pcoef, bend = v.bendMul, fall = v.ec[0];
            auto p = vld1_f32 (v.ph);
            float penv = v.penv, e = v.e[0];
            for (int i = 0; i < n; ++i)
            {
                float fc = base;
                if (penv > 1e-5f)
                {
                    penv *= pcoef;
                    fc = base * (1.0f + bend * penv);
                }
                p = vmla_n_f32 (p, detune, fc);
                p = vsub_f32 (p, vcvt_f32_u32 (vcvt_u32_f32 (p)));
                vst1_f32 (phase[i], p);
                level[i] = e;
                e *= fall;
            }
            vst1_f32 (v.ph, p);
            v.penv = penv, v.e[0] = e;
        }
    if (second)
    {
        for (int i = 0; i < n; i += 4)
        {
            const auto p = vld2q_f32 (phase[i]);
            auto w = sines4 (p.val[0]);
            if (shape)
                w = vmlaq_n_f32 (w, vsubq_f32 (vmulq_n_f32 (tanh4 (vmulq_n_f32 (w, v.x[3])), v.x[4]), w), v.x[2]);
            const auto sum = vmlaq_n_f32 (vmulq_n_f32 (w, v.x[0]), sines4 (p.val[1]), v.x[1]);
            vst1q_f32 (out + i, vmulq_f32 (vld1q_f32 (level + i), sum));
        }
    }
    else
    {
        for (int i = 0; i < n; i += 4)
        {
            const auto p = vld2q_f32 (phase[i]);
            auto w = sines4 (p.val[0]);
            if (shape)
                w = vmlaq_n_f32 (w, vsubq_f32 (vmulq_n_f32 (tanh4 (vmulq_n_f32 (w, v.x[3])), v.x[4]), w), v.x[2]);
            // When Osc Mix is at -1, x[1] is +0.0f: keep sines4(p.val[1])'s sign bit without the polynomial.
            const auto zeroSign = vreinterpretq_f32_u32 (vandq_u32 (vreinterpretq_u32_f32 (vsubq_f32 (vdupq_n_f32 (0.5f), p.val[1])), vdupq_n_u32 (0x80000000u)));
            const auto sum = vaddq_f32 (vmulq_n_f32 (w, v.x[0]), zeroSign);
            vst1q_f32 (out + i, vmulq_f32 (vld1q_f32 (level + i), sum));
        }
    }
    }
    return tomTail (v, out, n, true);
}
FOUNDRY_HOT (22, bool, tomRing, (Voice& v, float* out, int n), (v, out, n))
{
    const float base = v.hz * v.lfoPitch * v.invRate;
    const bool second = v.x[1] > 0.0f, shape = v.x[2] > 0.0f;
    {
        // The two rings side by side. Without a second its lane holds nothing and adds +0.
        Resonator spare;
        Resonator& other = second ? v.res[1] : spare;
        Rings o (v.res[0], other);
        const auto size = vset_lane_f32 (other.r, vdup_n_f32 (v.res[0].r), 1), mix = vset_lane_f32 (second ? v.x[1] : 0.0f, vdup_n_f32 (v.x[0]), 1);
        const float diode = v.x[5] * 0.75f, glide = v.x[6], ratio = second ? v.ratio : 0.0f;
        float penv = v.penv;
        int count = v.count, i = 0;
        for (; i < n; ++i)
        {
            if ((++count & 3) == 0) // the diodes follow the ring's size: retuned every fourth sample
            {
                const float before = penv;
                penv *= v.pcoef;
                const float ring = vget_lane_f32 (o.re, 0), turned = vget_lane_f32 (o.im, 0);
                const float fc = base * (1.0f + diode * (std::fabs (ring) + std::fabs (turned)) + glide * penv), over = fc * ratio;
                if (__builtin_expect (fc > 0.05f || over > 0.05f, 0))
                {
                    penv = before, --count;
                    break;
                }
                // Resonator::tuneLow
                const auto cycles = vset_lane_f32 (over, vdup_n_f32 (fc), 1), one = vdup_n_f32 (1.0f);
                const auto w = vmul_n_f32 (cycles, 2.0f * pi), w2 = vmul_f32 (w, w), fourth = vdup_n_f32 (1.0f / 24.0f);
                const auto c4 = vbsl_f32 (vcgt_s32 (phaseBits (cycles), phaseBits (vdup_n_f32 (0.03f))), vmls_n_f32 (fourth, w2, 1.0f / 720.0f), fourth);
                o.c = vmul_f32 (size, vmls_f32 (one, w2, vmls_f32 (vdup_n_f32 (0.5f), w2, c4)));
                o.s = vmul_f32 (vmul_f32 (size, w), vmls_f32 (one, vmul_n_f32 (w2, 1.0f / 6.0f), vmls_n_f32 (one, w2, 1.0f / 20.0f)));
            }
            auto y = o.ring();
            if (shape)
            {
                const float ring = std::fabs (vget_lane_f32 (o.re, 0)) + std::fabs (vget_lane_f32 (o.im, 0)) + 1e-9f;
                const float x = vget_lane_f32 (y, 0), at = x / ring;
                y = vset_lane_f32 (x + v.x[2] * (tanhFast (v.x[3] * at) * v.x[4] - at) * ring, y, 0);
            }
            const auto both = vmul_f32 (mix, y);
            vst1_lane_f32 (out + i, vpadd_f32 (both, both), 0);
        }
        v.count = count, v.penv = penv;
        o.keep (v.res[0], other);
        const auto turn = vtrn_f32 (o.c, o.s);
        vst1_f32 (&v.res[0].c, turn.val[0]);
        vst1_f32 (&other.c, turn.val[1]);
        if (__builtin_expect (i < n, 0))
            highTom (v, out + i, n - i, base);
    }
    return tomTail (v, out, n, false);
}

// --- Hats and cymbals --------------------------------------------------------------------------------------------------
// The six oscillators' samples, or their phases: the first four side by side, then the other two.
struct Bank
{
    alignas (16) float a[tick + 4][4];
    float b[tick + 4][2];
    [[gnu::always_inline]] float& at (int i, int k) { return k < 4 ? a[i][k] : b[i][k - 4]; }
};
// A sample away from both edges is exactly 1 or -1; only one inside an edge's window needs rectAt and its division.
// `reach` is half a plateau less that window: a phase nearer than it to the plateau's middle is clear.
[[gnu::always_inline]] inline F4 squares (F4 p, F4 reach, uint32x4_t& edges)
{
    const auto side = vsubq_f32 (vdupq_n_f32 (0.5f), p); // its sign is the oscillator's
    const auto off = vabdq_f32 (vabsq_f32 (side), vdupq_n_f32 (0.25f));
    // Oscillator k's flag ends up in bit 26 + k.
    edges = vsriq_n_u32 (vcgeq_s32 (phaseBits (off), phaseBits (reach)), edges, 1);
    return vbslq_f32 (vdupq_n_u32 (0x80000000u), side, vdupq_n_f32 (1.0f));
}
[[gnu::always_inline]] inline F4 rectangles (F4 p, F4 reach, uint32x4_t& edges)
{
    const auto side = vsubq_f32 (vdupq_n_f32 (0.4798f), p);
    const auto off = vminq_u32 (vreinterpretq_u32_f32 (vabsq_f32 (side)),
                                vreinterpretq_u32_f32 (vsubq_f32 (vdupq_n_f32 (0.5f), vabdq_f32 (p, vdupq_n_f32 (0.5f)))));
    edges = vsriq_n_u32 (vcgeq_u32 (vreinterpretq_u32_f32 (reach), off), edges, 1);
    return vbslq_f32 (vdupq_n_u32 (0x80000000u), side, vdupq_n_f32 (1.0f));
}
// The window's margin covers the rounding in phase + 1 - duty and in the wrap.
template <bool even> [[gnu::always_inline]] inline float reachOf (float step)
{
    const float margin = step + 0x1p-21f;
    return even ? 0.25f - margin : margin;
}
// No cross-modulation: each oscillator runs on its own.
template <bool even> [[gnu::always_inline]] inline void bankPlain (Voice& v, Bank& o, int n)
{
    Bank phase;
    alignas (16) uint32_t flags[tick / 2];
    {
        const auto one = vdupq_n_f32 (1.0f);
        const auto da = vld1q_f32 (v.dt);
        const auto db = vld1_f32 (v.dt + 4);
        auto a = vld1q_f32 (v.ph);
        auto b = vld1_f32 (v.ph + 4);
        for (int i = 0; i < n; ++i)
        {
            vst1q_f32 (phase.a[i], a);
            vst1_f32 (phase.b[i], b);
            a = wrapOnce (vaddq_f32 (a, da), one);
            b = wrapOnce (vadd_f32 (b, db), vget_low_f32 (one));
        }
        vst1q_f32 (v.ph, a);
        vst1_f32 (v.ph + 4, b);
    }
    float reach[6];
    for (int k = 0; k < 6; ++k)
        reach[k] = reachOf<even> (v.dt[k]);
    for (int i = 0; i < n; i += 4)
    {
        auto edges = vdupq_n_u32 (0);
        auto wave = [&] (F4& p, int k) {
            p = even ? squares (p, vld1q_dup_f32 (reach + k), edges) : rectangles (p, vld1q_dup_f32 (reach + k), edges);
        };
        auto a = vld4q_f32 (phase.a[i]);
        wave (a.val[0], 0), wave (a.val[1], 1), wave (a.val[2], 2), wave (a.val[3], 3);
        vst4q_f32 (o.a[i], a);
        auto b = vld2q_f32 (phase.b[i]);
        wave (b.val[0], 4), wave (b.val[1], 5);
        vst2q_f32 (o.b[i], b);
        vst1_u32 (flags + i / 2, vreinterpret_u32_u16 (vshrn_n_u32 (edges, 16)));
    }
    for (int i = 0; i < n; i += 2)
        for (uint32_t left = flags[i / 2]; left;)
        {
            const int bit = 31 - __builtin_clz (left);
            left ^= 1u << bit;
            const int at = i + (bit >> 4), k = (bit & 15) - 10;
            if (at < n)
                o.at (at, k) = rectAt (phase.at (at, k), v.dt[k], even ? 0.5f : 0.4798f);
        }
    v.prevOsc = o.b[n - 1][1];
}
FOUNDRY_HOT (14, void, evenPlain, (Voice& v, Bank& o, int n), (v, o, n)) { bankPlain<true> (v, o, n); }
FOUNDRY_HOT (57, void, unevenPlain, (Voice& v, Bank& o, int n), (v, o, n)) { bankPlain<false> (v, o, n); }
// XMod: each oscillator's step swings with the one before it. What one gives depends on its step only inside an edge's
// window, so the six are read side by side, those near an edge put right in order, and only then stepped.
template <bool even> [[gnu::always_inline]] inline void bankSwung (Voice& v, Bank& o, int n)
{
    alignas (16) float row[12], phase[8], reach[8]; // row[3]: 5's sample before, which swings 0's; then the six
    const float xmod = v.x[0], duty = even ? 0.5f : 0.4798f;
    for (int k = 0; k < 6; ++k)
        reach[k] = reachOf<even> (v.dt[k] * (1.0f + xmod) + 0x1p-21f); // the longest step it takes from a 1
    const auto one = vdupq_n_f32 (1.0f);
    const auto da = vld1q_f32 (v.dt), ra = vld1q_f32 (reach);
    const auto db = vld1_f32 (v.dt + 4), rb = vld1_f32 (reach + 4);
    auto a = vld1q_f32 (v.ph);
    auto b = vld1_f32 (v.ph + 4);
    row[3] = v.prevOsc;
    // A phase that rounds onto its falling edge gives 2, and a longer step than `reach` allows for to the next.
    uint32_t over = row[3] > 1.0f;
    for (int i = 0; i < n; ++i)
    {
        F4 sa;
        F2 sb;
        uint32x4_t ea;
        uint32x2_t eb;
        if constexpr (even)
        {
            const auto half = vdupq_n_f32 (0.5f), quarter = vdupq_n_f32 (0.25f);
            sa = vsubq_f32 (half, a), sb = vsub_f32 (vget_low_f32 (half), b);
            ea = vcgeq_s32 (phaseBits (vabdq_f32 (vabsq_f32 (sa), quarter)), phaseBits (ra));
            eb = vcge_s32 (phaseBits (vabd_f32 (vabs_f32 (sb), vget_low_f32 (quarter))), phaseBits (rb));
        }
        else
        {
            const auto half = vdupq_n_f32 (0.5f), fall = vdupq_n_f32 (duty);
            sa = vsubq_f32 (fall, a), sb = vsub_f32 (vget_low_f32 (fall), b);
            const auto na = vminq_u32 (vreinterpretq_u32_f32 (vabsq_f32 (sa)), vreinterpretq_u32_f32 (vsubq_f32 (half, vabdq_f32 (a, half))));
            const auto nb = vmin_u32 (vreinterpret_u32_f32 (vabs_f32 (sb)),
                                      vreinterpret_u32_f32 (vsub_f32 (vget_low_f32 (half), vabd_f32 (b, vget_low_f32 (half)))));
            ea = vcgeq_u32 (vreinterpretq_u32_f32 (ra), na);
            eb = vcge_u32 (vreinterpret_u32_f32 (rb), nb);
        }
        const auto sign = vdupq_n_u32 (0x80000000u);
        auto oa = vbslq_f32 (sign, sa, one);
        auto ob = vbsl_f32 (vget_low_u32 (sign), sb, vget_low_f32 (one));
        // A byte of ones for each oscillator near an edge.
        const auto edges = vreinterpret_u32_u8 (vmovn_u16 (vcombine_u16 (vmovn_u32 (ea), vmovn_u32 (vcombine_u32 (eb, eb)))));
        uint32_t four, two;
        asm ("vmov %0, %1, %P2" : "=r"(four), "=r"(two) : "w"(edges));
        if (four | (two & 0xffffu) | over)
        {
            vst1q_f32 (row + 4, oa), vst1_f32 (row + 8, ob);
            vst1q_f32 (phase, a), vst1_f32 (phase + 4, b);
            // Bit k for oscillator k.
            uint32_t left = (((four & 0x08040201u) | (two & 0x2010u)) * 0x01010101u >> 24) | over;
            do
            {
                const int k = __builtin_ctz (left);
                const float y = row[4 + k] = rectAt (phase[k], v.dt[k] * (1.0f + xmod * row[3 + k]), duty);
                left &= left - 1;
                if (y > 1.0f)
                    left |= 2u << k;
            } while (left & 63);
            over = left >> 6;
            oa = vld1q_f32 (row + 4), ob = vld1_f32 (row + 8);
        }
        // Oscillator k's step from what k - 1 gave.
        const auto head = vld1q_dup_f32 (row + 3);
        a = wrapOnce (vaddq_f32 (a, vmulq_f32 (da, vmlaq_n_f32 (one, vextq_f32 (head, oa, 3), xmod))), one);
        b = wrapOnce (vadd_f32 (b, vmul_f32 (db, vmla_n_f32 (vget_low_f32 (one), vext_f32 (vget_high_f32 (oa), ob, 1), xmod))), vget_low_f32 (one));
        vst1_lane_f32 (row + 3, ob, 1);
        vst1q_f32 (o.a[i], oa);
        vst1_f32 (o.b[i], ob);
    }
    vst1q_f32 (v.ph, a);
    vst1_f32 (v.ph + 4, b);
    v.prevOsc = row[3];
}
FOUNDRY_HOT (13, void, evenSwung, (Voice& v, Bank& o, int n), (v, o, n)) { bankSwung<true> (v, o, n); }
FOUNDRY_HOT (53, void, unevenSwung, (Voice& v, Bank& o, int n), (v, o, n)) { bankSwung<false> (v, o, n); }
// Voice::metal, a run at a time.
FOUNDRY_HOT (31, void, metal, (Voice& v, float* to, int n), (v, to, n))
{
    Bank o;
    const bool even = v.model != m808;
    const auto bank = v.x[0] == 0.0f ? (even ? evenPlain : unevenPlain) : (even ? evenSwung : unevenSwung);
    bank (v, o, n);
    const auto ga = vld1q_f32 (v.gain);
    const auto gb = vld1_f32 (v.gain + 4);
    const float level = v.x[3], ring = v.x[1], hiss = v.x[2];
    for (int i = 0; i < n; i += 4)
    {
        const auto a = vld4q_f32 (o.a[i]);
        const auto b = vld2q_f32 (o.b[i]);
        auto m = vmulq_lane_f32 (a.val[0], vget_low_f32 (ga), 0);
        m = vmlaq_lane_f32 (m, a.val[1], vget_low_f32 (ga), 1);
        m = vmlaq_lane_f32 (m, a.val[2], vget_high_f32 (ga), 0);
        m = vmlaq_lane_f32 (m, a.val[3], vget_high_f32 (ga), 1);
        m = vmlaq_lane_f32 (m, b.val[0], gb, 0);
        m = vmlaq_lane_f32 (m, b.val[1], gb, 1);
        m = vmulq_n_f32 (m, level);
        if (ring > 0.0f)
        {
            const auto pairs = vmlaq_f32 (vmlaq_f32 (vmulq_f32 (a.val[0], a.val[1]), a.val[2], a.val[3]), b.val[0], b.val[1]);
            m = vmlaq_n_f32 (m, vsubq_f32 (vmulq_n_f32 (pairs, 1.0f / 3.0f), m), ring);
        }
        vst1q_f32 (to + i, m);
    }
    if (hiss > 0.0f)
    {
        Run nz;
        noise (v.noise, nz, n);
        for (int i = 0; i < n; i += 4)
        {
            const auto m = vld1q_f32 (to + i);
            vst1q_f32 (to + i, vmlaq_n_f32 (m, vsubq_f32 (vld1q_f32 (nz + i), m), hiss));
        }
    }
}
// The swing-type VCA's gain for an envelope: nothing under its knee.
[[gnu::always_inline]] inline F4 swing (F4 e, float knee, float gain)
{
    return vmulq_n_f32 (vmaxq_f32 (vsubq_f32 (e, vdupq_n_f32 (knee)), vdupq_n_f32 (0.0f)), gain);
}
FOUNDRY_HOT (12, bool, metal909, (Voice& v, float* out, int n, float level), (v, out, n, level))
{
    Run m, s, word;
    metal (v, m, n);
    filterHighHigh (v.f[0], v.f[3], m, s, n);
    if (v.x[4] > 0.0f)
        filterAdded (v.f[1], v.f[4], m, v.x[4], s, n);
    else
        filterLow (v.f[4], s, s, n);
    {
        const float fall = v.ec[1];
        float e = v.e[1];
        for (int i = 0; i < n; ++i)
        {
            m[i] = e;
            e *= fall;
        }
        v.e[1] = e;
    }
    // The ROM's words. Dividing by a power of two is multiplying by its inverse.
    const float quant = v.quant, inverse = 1.0f / quant;
    uint32_t bits;
    std::memcpy (&bits, &quant, sizeof bits);
    for (int i = 0; i < n; i += 4)
    {
        const auto one = vdupq_n_f32 (1.0f), unit = vdupq_n_f32 (0x1p23f);
        const auto sign = vdupq_n_u32 (0x80000000u);
        auto w = vmulq_f32 (vmulq_n_f32 (vld1q_f32 (s + i), 1.6f), vld1q_f32 (m + i));
        w = vmulq_n_f32 (vminq_f32 (vmaxq_f32 (w, vdupq_n_f32 (-1.0f)), one), quant);
        const auto bias = vbslq_f32 (sign, w, unit);
        w = vbslq_f32 (sign, w, vsubq_f32 (vaddq_f32 (w, bias), bias));
        vst1q_f32 (word + i, bits & 0x7fffffu ? divide (w, vdupq_n_f32 (quant)) : vmulq_n_f32 (w, inverse));
    }
    Svf f = v.f[2];
    const float step = v.clockInc, fall = v.ec[0], keep = v.x[9] * fall, hold = v.x[10];
    float clock = v.clock, from = v.lp[0], to = v.lp[1], e0 = v.e[0], e3 = v.e[3], held = v.held;
    for (int i = 0; i < n; ++i)
    {
        clock += step;
        if (clock >= 1.0f)
        {
            clock -= (float) (uint32_t) clock;
            from = to;
            to = word[i];
        }
        held = from + (to - from) * clock;
        const float vca = e0 + e3;
        e3 = keep * (e3 + hold * e0);
        e0 *= fall;
        float low, band;
        filterStep (f, held * vca, low, band);
        out[i] = low * level;
    }
    v.f[2].ic1 = f.ic1, v.f[2].ic2 = f.ic2;
    v.clock = clock, v.lp[0] = from, v.lp[1] = to, v.held = held, v.e[0] = e0, v.e[3] = e3;
    return e0 + e3 > silent && v.e[1] > silent;
}
// y less the sample before it, times `gain`; the last y is kept.
[[gnu::always_inline]] inline void slope (float* y, int n, float& last, float gain)
{
    auto before = vld1q_dup_f32 (&last);
    last = y[n - 1];
    for (int i = 0; i < n; i += 4)
    {
        const auto now = vld1q_f32 (y + i);
        vst1q_f32 (y + i, vmulq_n_f32 (vsubq_f32 (now, vextq_f32 (before, now, 3)), gain));
        before = now;
    }
}
FOUNDRY_HOT (52, bool, metalSwing, (Voice& v, float* out, int n, bool cymbal, float level), (v, out, n, cymbal, level))
{
    const bool is808 = v.model == m808;
    const float knee = v.x[12], gain = v.x[13], drive = v.x[7];
    Run a, b;
    Falls e;
    metal (v, out, n);
    e.run (v.e[0], v.e[1], v.e[2], v.e[3], v.ec[0], !is808 || cymbal ? v.ec[1] : 1.0f, is808 && cymbal ? v.ec[2] : 1.0f, 1.0f, n);
    if (is808 && !cymbal)
    {
        filterBand (v.f[0], out, out, n);
        for (int i = 0; i < n; i += 4)
        {
            const auto fall = vld4q_f32 (e.at[i]);
            vst1q_f32 (out + i, vmulq_f32 (swing (fall.val[0], knee, gain), tanh4 (vmulq_n_f32 (vld1q_f32 (out + i), drive))));
        }
        filterHigh (v.f[1], out, out, n);
        slope (out, n, v.prevY, v.x[8]); // the output stage's differentiator
    }
    else if (is808)
    {
        filterBandBand (v.f[0], v.f[1], out, a, b, n);
        alignas (16) float three[tick + 4][4];
        for (int i = 0; i < n; i += 4)
        {
            const auto fall = vld4q_f32 (e.at[i]);
            const auto low = tanh4 (vmulq_n_f32 (vld1q_f32 (a + i), drive)), high = tanh4 (vmulq_n_f32 (vld1q_f32 (b + i), drive));
            F4x4 in;
            in.val[0] = vmulq_f32 (swing (fall.val[0], knee, gain), low);
            in.val[1] = vmulq_f32 (swing (fall.val[1], knee, gain), high);
            in.val[2] = vmulq_f32 (fall.val[2], high);
            in.val[3] = in.val[2];
            vst4q_f32 (three[i], in);
        }
        Svf spare = v.f[4];
        Quad f (v.f[2], v.f[3], v.f[4], spare);
        const float smooth = v.lpa[0], x9 = v.x[9], x10 = v.x[10], x11 = v.x[11];
        for (int i = 0; i < n; ++i)
        {
            const auto x = vld1q_f32 (three[i]);
            F4 low, kb;
            f.run (x, low, kb);
            vst1q_f32 (three[i], vsubq_f32 (vsubq_f32 (x, kb), low));
        }
        f.keep (v.f[2], v.f[3], v.f[4], spare);
        float lp = v.lp[0];
        for (int i = 0; i < n; ++i)
        {
            const float top = three[i][2];
            lp += (top - lp) * smooth;
            out[i] = x9 * three[i][0] + x10 * three[i][1] + x11 * (top - lp);
        }
        v.lp[0] = lp;
        slope (out, n, v.prevY, v.x[8]);
    }
    else
    {
        filterBandHigh (v.f[0], v.f[1], out, a, b, n);
        const float share = cymbal ? 0.7f : 1.0f, burst = cymbal ? 0.9f : 0.6f;
        for (int i = 0; i < n; i += 4)
        {
            const auto fall = vld4q_f32 (e.at[i]);
            const auto sum = vmlaq_n_f32 (vmulq_n_f32 (vld1q_f32 (a + i), 0.8f), vld1q_f32 (b + i), 0.25f);
            const auto vca = vmlaq_n_f32 (vmulq_n_f32 (swing (fall.val[0], knee, gain), share), fall.val[1], burst);
            vst1q_f32 (a + i, vmulq_f32 (sum, vca));
        }
        filterHigh (v.f[2], a, out, n);
    }
    for (int i = 0; i < n; i += 4)
        vst1q_f32 (out + i, vmulq_n_f32 (vld1q_f32 (out + i), level));
    if (v.x[6] > 0.0f)
    {
        const float quant = v.quant;
        float word = v.holdValue;
        int left = v.holdLeft;
        for (int i = 0; i < n; ++i)
        {
            if (--left <= 0)
            {
                left = v.holdLen;
                word = roundWord (out[i] * quant, true) / quant;
            }
            out[i] = word;
        }
        v.holdValue = word, v.holdLeft = left;
    }
    return v.e[0] > higher (silent, knee) || (!is808 && v.e[1] > silent)
        || (cymbal && is808 && (v.e[1] > higher (silent, knee) || v.e[2] > silent));
}

// --- Cowbell -----------------------------------------------------------------------------------------------------------
FOUNDRY_HOT (23, bool, cowbell, (Voice& v, float* out, int n), (v, out, n))
{
    const bool even = v.model != m808;
    const float duty = even ? 0.5f : 0.4798f;
    Run fm;
    if (v.x[2] > 0.0f)
    {
        Run hiss;
        float p = v.ph[3];
        const float d = v.dt[3];
        for (int i = 0; i < n; ++i)
        {
            fm[i] = p;
            p = wrapPhase (p + d); // whole cycles: the step can pass one at the Keys voice's top
        }
        v.ph[3] = p;
        noise (v.noise, hiss, n);
        for (int i = 0; i < n; i += 4)
        {
            const auto mod = vmlaq_n_f32 (sines4 (vld1q_f32 (fm + i)), vld1q_f32 (hiss + i), v.x[3]);
            vst1q_f32 (fm + i, vmlaq_n_f32 (vdupq_n_f32 (1.0f), mod, v.x[2]));
        }
    }
    else
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (fm + i, vdupq_n_f32 (1.0f));
    alignas (16) float phase[tick + 4][4];
    {
        const auto step = vld1q_f32 (v.dt);
        const auto one = vdupq_n_f32 (1.0f);
        auto p = vld1q_f32 (v.ph);
        for (int i = 0; i < n; ++i)
        {
            vst1q_f32 (phase[i], p);
            p = vmlaq_f32 (p, step, vld1q_dup_f32 (fm + i));
            p = vsubq_f32 (p, vcvtq_f32_s32 (vcvtq_s32_f32 (p))); // exact
            // A step swung just under nothing leaves a phase under 0: a turn on.
            const auto under = vreinterpretq_u32_s32 (vshrq_n_s32 (vreinterpretq_s32_f32 (p), 31));
            p = vaddq_f32 (p, vreinterpretq_f32_u32 (vandq_u32 (under, vreinterpretq_u32_f32 (one))));
        }
        // Only the oscillators that sounded have moved.
        vst1_f32 (v.ph, vget_low_f32 (p));
        if (v.x[7] > 0.0f)
            vst1q_lane_f32 (v.ph + 2, p, 2);
    }
    const bool third = v.x[7] > 0.0f;
    const float shape = v.x[4];
    for (int i = 0; i < n; i += 4)
    {
        const auto p = vld4q_f32 (phase[i]);
        auto y = vdupq_n_f32 (0.0f);
        for (int k = 0; k < (third ? 3 : 2); ++k)
        {
            const auto at = k == 0 ? p.val[0] : k == 1 ? p.val[1] : p.val[2];
            auto edges = vdupq_n_u32 (0);
            const float reach = reachOf<false> (v.dt[k] * (v.x[2] > 0.0f ? 2.001f : 1.0f));
            const auto side = vsubq_f32 (vdupq_n_f32 (duty), at);
            const auto off = vminq_u32 (vreinterpretq_u32_f32 (vabsq_f32 (side)),
                                        vreinterpretq_u32_f32 (vsubq_f32 (vdupq_n_f32 (0.5f), vabdq_f32 (at, vdupq_n_f32 (0.5f)))));
            edges = vcgeq_u32 (vreinterpretq_u32_f32 (vdupq_n_f32 (reach)), off);
            auto w = vbslq_f32 (vdupq_n_u32 (0x80000000u), side, vdupq_n_f32 (1.0f));
            const auto packed = vreinterpret_u32_u8 (vmovn_u16 (vcombine_u16 (vmovn_u32 (edges), vmovn_u32 (edges))));
            if (uint32_t left = vget_lane_u32 (packed, 0) & 0x01010101u)
            {
                alignas (16) float four[4];
                vst1q_f32 (four, w);
                do
                {
                    const int j = __builtin_ctz (left) >> 3;
                    left &= left - 1;
                    four[j] = rectAt (phase[i + j][k], v.dt[k] * fm[i + j], duty);
                } while (left);
                w = vld1q_f32 (four);
            }
            if (shape > 0.0f)
                w = vmlaq_n_f32 (w, vsubq_f32 (sines4 (at), w), shape);
            const float share = v.x[k < 2 ? k : 7];
            y = k == 0 ? vmulq_n_f32 (w, share) : vmlaq_n_f32 (y, w, share);
        }
        vst1q_f32 (out + i, y);
    }
    filterBand (v.f[0], out, out, n);
    const float f0 = v.ec[0], f1 = v.ec[1];
    float e0 = v.e[0], e1 = v.e[1];
    for (int i = 0; i < n; ++i)
    {
        out[i] *= e0 + e1;
        e0 *= f0, e1 *= f1;
    }
    v.e[0] = e0, v.e[1] = e1;
    return e0 + e1 > silent;
}

// --- Claves ------------------------------------------------------------------------------------------------------------
FOUNDRY_HOT (24, bool, clave, (Voice& v, float* out, int n), (v, out, n))
{
    const bool two = v.model == m909;
    Run hiss;
    if (two)
    {
        Rings r (v.res[0], v.res[1]);
        for (int i = 0; i < n; ++i)
        {
            const auto y = r.ring();
            out[i] = vget_lane_f32 (y, 0) + 0.7f * vget_lane_f32 (y, 1);
        }
        r.keep (v.res[0], v.res[1]);
    }
    else
    {
        Resonator r = v.res[0];
        for (int i = 0; i < n; ++i)
            out[i] = r.ring() + 0.0f;
        v.res[0].re = r.re, v.res[0].im = r.im;
    }
    // Without it the rings may give -0. The Tone below makes that +0, whatever sign the noise would have given it.
    if (v.e[1] == 0.0f)
        skipNoise (v.noise, n);
    else
    {
        noise (v.noise, hiss, n);
        const float fall = v.ec[1];
        float e = v.e[1];
        for (int i = 0; i < n; ++i)
        {
            out[i] += e * hiss[i];
            e *= fall;
        }
        v.e[1] = e;
    }
    const float a = v.lpa[0], dark = 1.0f - v.x[0], bright = 1.0f + v.x[0];
    float lp = v.lp[0];
    for (int i = 0; i < n; ++i)
    {
        const float y = out[i];
        lp += (y - lp) * a;
        out[i] = 1.3f * (lp * dark + (y - lp) * bright);
    }
    v.lp[0] = lp;
    return v.res[0].size() + v.res[1].size() > silent || v.e[1] > silent;
}

// --- Maracas -----------------------------------------------------------------------------------------------------------
FOUNDRY_HOT (25, bool, maraca, (Voice& v, float* out, int n), (v, out, n))
{
    Run hiss, band;
    noise (v.noise, hiss, n);
    if (v.model == m909)
    {
        filterHighBand (v.f[0], v.f[1], hiss, out, band, n);
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (out + i, vmlaq_n_f32 (vmulq_n_f32 (vld1q_f32 (out + i), 0.6f), vld1q_f32 (band + i), 0.5f));
    }
    else
        filterHigh (v.f[0], hiss, out, n);
    const float a = v.lpa[0], fall = v.ec[0], step = 1.0f / (float) v.rampLen;
    float lp = v.lp[0], e = v.e[0];
    int count = v.count, i = 0;
    for (; i < n && count < v.rampLen; ++i)
    {
        lp += (out[i] - lp) * a;
        out[i] = lp * (e * (step * (float) ++count));
    }
    for (; i < n; ++i)
    {
        lp += (out[i] - lp) * a;
        out[i] = lp * e;
        e *= fall;
    }
    v.lp[0] = lp, v.e[0] = e, v.count = count;
    return e > silent;
}

// --- The shared chain ----------------------------------------------------------------------------------------------------
FOUNDRY_HOT (32, void, drive, (float* out, int n, float gain, float norm), (out, n, gain, norm))
{
    for (int i = 0; i < n; i += 4)
        vst1q_f32 (out + i, vmulq_n_f32 (tanh4 (vmulq_n_f32 (vld1q_f32 (out + i), gain)), norm));
}
template <int k> [[gnu::always_inline]] inline F4 bendChar (const Voice& v, F4 x, F4 held)
{
    if constexpr (k == 0)
    {
        auto u = vmulq_n_f32 (vaddq_f32 (vmulq_n_f32 (x, 1.0f + 5.0f * v.bendDepth), vdupq_n_f32 (1.0f)), 0.25f);
        u = vsubq_f32 (u, vcvtq_f32_s32 (vcvtq_s32_f32 (u))); // exact, then a turn on from under 0
        const auto under = vreinterpretq_u32_s32 (vshrq_n_s32 (vreinterpretq_s32_f32 (u), 31));
        u = vaddq_f32 (u, vreinterpretq_f32_u32 (vandq_u32 (under, vreinterpretq_u32_f32 (vdupq_n_f32 (1.0f)))));
        return vmlsq_n_f32 (vdupq_n_f32 (1.0f), vabdq_f32 (u, vdupq_n_f32 (0.5f)), 4.0f);
    }
    else if constexpr (k == 1)
        return vmlaq_n_f32 (x, vsubq_f32 (vmulq_n_f32 (vabsq_f32 (x), 1.5f), x), v.bendDepth);
    else if constexpr (k == 2)
    {
        // roundWord: from 2^23 steps on every float is whole already.
        const auto sign = vdupq_n_u32 (0x80000000u), unit = vreinterpretq_u32_f32 (vdupq_n_f32 (0x1p23f));
        const auto w = vmulq_n_f32 (x, v.bendQuant), bias = vbslq_f32 (sign, w, vreinterpretq_f32_u32 (unit));
        const auto whole = vcgeq_u32 (vbicq_u32 (vreinterpretq_u32_f32 (w), sign), unit);
        const auto word = vbslq_f32 (vorrq_u32 (sign, whole), w, vsubq_f32 (vaddq_f32 (w, bias), bias));
        return divide (word, vdupq_n_f32 (v.bendQuant));
    }
    else
        return held;
}
template <int k> [[gnu::noinline]] void bendPair (const Voice& v, const float* in, const float* held, float* out, int n, float frac)
{
    for (int i = 0; i < n; i += 4)
    {
        const auto x = vld1q_f32 (in + i), h = vld1q_f32 (held + i);
        const auto a = bendChar<k> (v, x, h), b = frac > 0.0f ? bendChar<k + 1> (v, x, h) : a;
        vst1q_f32 (out + i, vmlaq_n_f32 (a, vsubq_f32 (b, a), frac));
    }
}
FOUNDRY_HOT (60, void, bend, (Voice& v, float* out, int n), (v, out, n))
{
    Run held, bent;
    const int seg = std::min (2, (int) v.bendPos);
    const float frac = v.bendPos - (float) seg;
    if (seg == 2)
    {
        float count = v.bendCount, word = v.bendHeld;
        const float hold = v.bendHold;
        for (int i = 0; i < n; ++i)
        {
            count += 1.0f;
            if (count >= hold)
                count -= hold, word = out[i];
            held[i] = word;
        }
        v.bendCount = count, v.bendHeld = word;
    }
    (seg == 0 ? bendPair<0> : seg == 1 ? bendPair<1> : bendPair<2>) (v, out, held, bent, n, frac);
    DcBlock dc = v.dc;
    const float mix = v.bendMix;
    if (mix < 1.0f)
        for (int i = 0; i < n; ++i)
            out[i] += mix * (dc.run (bent[i]) - out[i]); // Bend Mix: the reformer's amount
    else
        for (int i = 0; i < n; ++i)
            out[i] = dc.run (bent[i]);
    v.dc.x1 = dc.x1, v.dc.y1 = dc.y1;
}
// Attack Time, the Gate, a choke's fade.
FOUNDRY_HOT (33, void, loudness, (Voice& v, float* out, int n, float fadeCoef), (v, out, n, fadeCoef))
{
    int from = v.fading ? 0 : n; // the sample the fade starts on
    if (v.gateLeft >= n)
        v.gateLeft -= n;
    else if (v.gateLeft >= 0)
    {
        from = std::min (from, (int) v.gateLeft);
        v.fading = true;
        v.gateLeft = -1;
    }
    int i = 0;
    float fade = v.fade;
    for (; i < n && v.attackInc > 0.0f; ++i)
    {
        float g = v.attackPos = lower (1.0f, v.attackPos + v.attackInc);
        if (g >= 1.0f)
            v.attackInc = 0.0f;
        if (i >= from)
            g *= fade *= fadeCoef;
        out[i] *= g;
    }
    for (i = std::max (i, from); i < n; ++i)
        out[i] *= fade *= fadeCoef;
    v.fade = fade;
}
[[gnu::always_inline]] inline void chain (Voice& v, float* out, int n, const Shared& sh)
{
    if (v.bendOn)
        bend (v, out, n);
    if (v.driveGain > 0.0f)
        drive (out, n, v.driveGain, v.driveNorm);
    if (v.filterMode)
        (v.filterMode == 1 ? filterLow : v.filterMode == 2 ? filterHigh : filterBand) (v.flt, out, out, n);
    if (v.attackInc > 0.0f || v.gateLeft >= 0 || v.fading)
        loudness (v, out, n, v.fadeRate (sh));
    if (v.inverse) // Phase: Inverse
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (out + i, vreinterpretq_f32_u32 (veorq_u32 (vreinterpretq_u32_f32 (vld1q_f32 (out + i)), vdupq_n_u32 (0x80000000u))));
}
[[gnu::always_inline]] inline bool source (Voice& v, float* out, int n)
{
    switch (v.type)
    {
        case Type::kick: return v.model == m909 ? kick909 (v, out, n) : kickRing (v, out, n);
        case Type::rim: return rim (v, out, n);
        case Type::snare: return v.model == m909 ? snare909 (v, out, n) : snareRing (v, out, n);
        case Type::clap: return clap (v, out, n);
        case Type::tom: return v.model == m909 ? tom909 (v, out, n) : tomRing (v, out, n);
        case Type::hat:
        case Type::cymbal:
        {
            const bool cymbal = v.type == Type::cymbal;
            const float level = cymbal ? cymGain[v.model] : hatGain[v.model];
            return v.model == m909 ? metal909 (v, out, n, level) : metalSwing (v, out, n, cymbal, level);
        }
        case Type::cowbell: return cowbell (v, out, n);
        case Type::clave: return clave (v, out, n);
        default: return maraca (v, out, n);
    }
}

// Voice::render for these loops: 4 to 16 samples.
constexpr int least = 4; // a shorter run costs less in the plain loops
FOUNDRY_PLACE (34) inline void render (Voice& v, float* out, int n, const Shared& sh, bool tickEnd)
{
    bool alive = false;
    if (v.draining || !v.file.circuit)
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (out + i, vdupq_n_f32 (0.0f));
    else
        alive = source (v, out, n);
    if (v.file.layered && !v.draining)
    {
        const bool playing = v.file.render (out, n, v.p, v.lfoPitch, sh.wave, true, tickEnd);
        if (tickEnd && !alive)
            v.file.circuit = false;
        alive = playing || (alive && v.file.circuitHeard());
    }
    const bool wasFading = v.fading;
    const int64_t gateAt = v.gateLeft;
    chain (v, out, n, sh);
    if (v.declick != 0.0f)
    {
        const float fadeCoef = v.fadeRate (sh), step = v.declickCoef;
        const int from = wasFading ? 0 : gateAt >= 0 && gateAt < n ? (int) gateAt : n;
        float d = v.declick;
        for (int i = 0; i < n; ++i)
        {
            d *= step;
            if (i >= from)
                d *= fadeCoef;
            out[i] += d;
        }
        v.declick = tickEnd && std::fabs (d) < 1e-7f ? 0.0f : d;
    }
    v.lastOut = out[n - 1];
    if (tickEnd && (!alive || (v.fading && v.fade < 1e-4f)))
    {
        if (v.needsDrain())
        {
#ifdef FOUNDRY_SP16
            v.file.stop();
#endif
            v.draining = true;
            return;
        }
        v.active = v.fading = v.draining = false;
        v.clearState();
        v.declick = v.lastOut = 0.0f;
    }
}
} // namespace foundry::fast
#endif
