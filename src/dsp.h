// Foundry's building blocks: fast math, the resonator the 808-style voices ring with, filters, band-limited squares
// and noise. No allocation, no locks; everything here runs a sample at a time.
#pragma once

#include <cmath>
#include <cstdint>
#include <cstring>

#if defined(FOUNDRY_SP16) && defined(__arm__) && defined(__ARM_NEON)
#define FOUNDRY_NEON 1
#include <arm_neon.h>
#endif

#ifdef FOUNDRY_NEON
// The SP-16's audio code, in the order it has in the file: a 909 kit's loops, what every kit runs, then the 808's and
// the 606's. Whatever one kit runs lies together and so fits the processor's 32 KB instruction cache.
#define FOUNDRY_PLACE(order) [[gnu::section (".text.sorted.foundry." #order)]]
// A loop of theirs, called by name and never inlined. A run is a tick at most, and GCC, not knowing it, would unroll
// them to prefetch what the cache already holds: twice the code for nothing. It inlines no ordinary function into one
// with options of its own, hence the body apart.
#define FOUNDRY_HOT_MEMBER(order, result, name, parameters, arguments) \
    [[gnu::noinline, gnu::optimize ("no-prefetch-loop-arrays")]] FOUNDRY_PLACE (order) result name parameters { return name##Body arguments; } \
    [[gnu::always_inline]] inline result name##Body parameters
#define FOUNDRY_HOT(order, result, name, parameters, arguments) \
    [[gnu::always_inline]] inline result name##Body parameters; \
    [[gnu::noinline, gnu::optimize ("no-prefetch-loop-arrays")]] FOUNDRY_PLACE (order) inline result name parameters { return name##Body arguments; } \
    [[gnu::always_inline]] inline result name##Body parameters
#else
#define FOUNDRY_PLACE(order)
#endif

namespace foundry
{
constexpr float pi = 3.14159265358979f;

#ifdef FOUNDRY_NEON
// ARMv7 NEON always rounds to nearest and flushes subnormals. Follow the
// host's FPSCR, including when it changes between audio callbacks.
inline bool neonAudioMode()
{
    unsigned fpscr;
    asm volatile ("vmrs %0, fpscr" : "=r" (fpscr));
    constexpr unsigned flush = 1u << 24, rounding = 3u << 22;
    return (fpscr & (flush | rounding)) == flush;
}
// Ordered, finite voice parameters and envelope levels on the audio path.
inline float lower (float a, float b) { return a < b ? a : b; }
inline float higher (float a, float b) { return a > b ? a : b; }
// Avoid two soft-float libm calls per clamp on the unit. Test the low
// bound first so an unordered input still selects lo.
inline float clampf (float x, float lo, float hi) { return x >= lo ? (x > hi ? hi : x) : lo; }
#else
inline float lower (float a, float b) { return std::fmin (a, b); }
inline float higher (float a, float b) { return std::fmax (a, b); }
// Two branch-free instructions (fmaxnm, fminnm); a NaN comes out as `lo`.
inline float clampf (float x, float lo, float hi) { return std::fmin (std::fmax (x, lo), hi); }
#endif

// Round the DAC word or compressor exponent with the host's rounding direction, preserving
// signed zero. At 2^23 the spacing of consecutive floats is exactly one.
inline float roundWord (float x, [[maybe_unused]] bool nearestFlush)
{
#ifdef FOUNDRY_NEON
    if (!nearestFlush)
        return std::rint (x);
    constexpr float unit = 0x1p23f;
    if (std::fabs (x) >= unit)
        return x;
    const float bias = std::copysign (unit, x);
    return std::copysign ((x + bias) - bias, x);
#else
    return std::rint (x);
#endif
}

// 2^x to about 3e-6 relative: the integer part by rounding, the rest a polynomial over [-0.5, 0.5]. For pitch and
// cutoff, whose octaves stay within +-30; decays use exp (they sit so near 1 that this error would show).
[[gnu::always_inline]] inline float exp2Fast (float x, bool nearestFlush = false)
{
    const float xi = roundWord (x, nearestFlush), f = x - xi;
    const float p = 1.0f + f * (0.69314718f + f * (0.24022651f + f * (0.05550411f + f * (0.00961813f + f * 0.00133336f))));
    const int32_t bits = ((int32_t) xi + 127) << 23;
    float scale;
    std::memcpy (&scale, &bits, sizeof (scale));
    return p * scale;
}

// log2 to about 0.01 (a compressor's detector needs no more): the exponent's bits and a parabola for the mantissa.
inline float log2Fast (float x)
{
    int32_t bits;
    std::memcpy (&bits, &x, sizeof (bits));
    const float e = (float) ((bits >> 23) - 127);
    bits = (bits & 0x7fffff) | 0x3f800000;
    float m;
    std::memcpy (&m, &bits, sizeof (m));
    m -= 1.0f;
    return e + m * (1.3465f - 0.3465f * m);
}

// Normalising tanh(g*x) by tanh(g) approaches dry audio as g tends
// to zero. Join that limit to the original curve at 1% travel.
inline float driveScale (float amount, float range)
{
    if (amount <= 1e-6f)
        return 0.0f;
    return amount < 0.01f ? (100.0f + range) * amount : 1.0f + range * amount;
}

// tanh, rational, exact at 0 and +-3 where it reaches +-1 and holds: bounded, smooth, cheap.
[[gnu::always_inline]] inline float tanhFast (float x)
{
    x = clampf (x, -3.0f, 3.0f);
    const float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

// sin(2 pi x) for any x, to about 4e-6: one period folded to a quarter, then a minimax polynomial.
constexpr float sinC1 = 0.99999660f, sinC3 = -0.16664824f, sinC5 = 0.00830629f, sinC7 = -0.00018363f;
inline float sin2pi (float x)
{
    x -= std::rint (x); // [-0.5, 0.5]
    const float up = 0.5f - x, down = -0.5f - x;
    x = x > 0.25f ? up : (x < -0.25f ? down : x);
    const float t = 2.0f * pi * x, t2 = t * t;
    return t * (sinC1 + t2 * (sinC3 + t2 * (sinC5 + t2 * sinC7)));
}
inline float cos2pi (float x) { return sin2pi (x + 0.25f); }
#ifdef FOUNDRY_NEON
// The same where the audio thread rounds to nearest: the turns come off without a call into the maths library.
inline float sin2piNearest (float x)
{
    x -= roundWord (x, true);
    const float up = 0.5f - x, down = -0.5f - x;
    x = x > 0.25f ? up : (x < -0.25f ? down : x);
    const float t = 2.0f * pi * x, t2 = t * t;
    return t * (sinC1 + t2 * (sinC3 + t2 * (sinC5 + t2 * sinC7)));
}
#endif

// tan(x) for x in [0, 1.26] (a corner up to 0.4 of the rate): Pade (3,2), under 1 % off at the top.
inline float tanPade (float x)
{
    const float x2 = x * x;
    return x * (15.0f - x2) / (15.0f - 6.0f * x2);
}

// The multiplier a sample that falls 60 dB in `seconds`.
inline float decayCoef (float seconds, float rate) { return std::exp (-6.9077553f / (std::fmax (seconds, 1e-4f) * rate)); }
// A one-pole low pass's coefficient for a corner at `hz`.
inline float onePoleCoef (float hz, float rate) { return 1.0f - std::exp (-2.0f * pi * std::fmin (hz, 0.45f * rate) / rate); }

// All these oscillators advance by a nonnegative, bounded step, even
// when high MIDI notes carry the phase through several turns.
inline float wrapPhase (float p)
{
#ifdef FOUNDRY_NEON
    return p - (float) (uint32_t) p;
#else
    return p - std::floor (p);
#endif
}

#ifdef FOUNDRY_NEON
// GCC 11 expands floating-point vector comparisons into one scalar
// branch per lane. For finite phases tested against positive thresholds,
// signed integer order gives the same result, including either zero.
inline int32x2_t phaseBits (float32x2_t p) { return vreinterpret_s32_f32 (p); }
inline int32x4_t phaseBits (float32x4_t p) { return vreinterpretq_s32_f32 (p); }

// sin2pi for two wrapped phases. With nearest rounding the middle
// half folds to 0.5 - p, including above the half-cycle boundary.
inline float32x2_t phaseSines (float32x2_t p)
{
    auto x = vbsl_f32 (vcgt_s32 (phaseBits (p), phaseBits (vdup_n_f32 (0.25f))), vsub_f32 (vdup_n_f32 (0.5f), p), p);
    x = vbsl_f32 (vcge_s32 (phaseBits (p), phaseBits (vdup_n_f32 (0.75f))), vsub_f32 (p, vdup_n_f32 (1.0f)), x);
    const auto t = vmul_n_f32 (x, 2.0f * pi);
    const auto t2 = vmul_f32 (t, t);
    auto y = vmla_n_f32 (vdup_n_f32 (sinC5), t2, sinC7);
    y = vmla_f32 (vdup_n_f32 (sinC3), t2, y);
    y = vmla_f32 (vdup_n_f32 (sinC1), t2, y);
    return vmul_f32 (t, y);
}
#endif

// Modulation can reverse a snare or bell oscillator. Correct truncation
// towards zero before the subtraction, keeping floor's single rounding.
inline float wrapModulatedPhase (float p)
{
#ifdef FOUNDRY_NEON
    const float cycles = (float) (int32_t) p;
    return p - (cycles > p ? cycles - 1.0f : cycles);
#else
    return p - std::floor (p);
#endif
}

// --- Noise -------------------------------------------------------------------------------------------------------
struct Noise
{
    uint32_t s = 0x9e3779b9u;
    float next()
    {
        s ^= s << 13;
        s ^= s >> 17;
        s ^= s << 5;
        return (float) (int32_t) s * (1.0f / 2147483648.0f);
    }
};

// A hash to [0, 1): the random choices that must come out the same for the same place in a song.
inline float hash01 (uint64_t x)
{
    x ^= x >> 33;
    x *= 0xff51afd7ed558ccdull;
    x ^= x >> 33;
    x *= 0xc4ceb9fe1a85ec53ull;
    x ^= x >> 33;
    return (float) (x >> 40) * (1.0f / 16777216.0f);
}

// --- State-variable filter ---------------------------------------------------------------------------------------
// Trapezoidal (zero-delay) form: low, band and high pass from one state. `g` is tan(pi f / rate), `k` 1/Q.
struct Svf
{
    float ic1 = 0.0f, ic2 = 0.0f;
    float a1 = 1.0f, a2 = 0.0f, a3 = 0.0f, k = 1.4142f;

    // Preserve runtime rounding of the fixed-frequency filter coefficients.
#ifdef FOUNDRY_NEON
    // The clamp without the maths library. Its product stays at run time, as the thread rounds.
    [[gnu::noipa]] FOUNDRY_PLACE (48) static float gOf (float hz, float rate)
    {
        hz = clampf (hz, 10.0f, 0.4f * rate);
        asm ("" : "+w"(hz));
        return tanPade (pi * hz / rate);
    }
#else
    static float gOf (float hz, float rate)
    {
        return tanPade (pi * std::fmin (std::fmax (hz, 10.0f), 0.4f * rate) / rate);
    }
#endif
    void set (float g, float k_)
    {
        k = k_;
        a1 = 1.0f / (1.0f + g * (g + k));
        a2 = g * a1;
        a3 = g * a2;
    }
    void setHz (float hz, float k_, float rate) { set (gOf (hz, rate), k_); }
    // One sample: v1 the band pass, v2 the low pass; high = x - k band - low.
    void run (float x, float& low, float& band)
    {
        integrate (x - ic2, low, band);
    }
    float lpProduct (float sample, float gain)
    {
        // The MPC's DAC filter consumes the product before rounding it.
        // Keep this fused even when the compiler stops inlining its call.
        float low, band;
        integrate (std::fma (sample, gain, -ic2), low, band);
        return low;
    }
    [[gnu::always_inline]] void integrate (float v3, float& low, float& band)
    {
        const float v1 = a1 * ic1 + a2 * v3;
        const float v2 = ic2 + a2 * ic1 + a3 * v3;
        ic1 = 2.0f * v1 - ic1;
        ic2 = 2.0f * v2 - ic2;
        low = v2, band = v1;
    }
    float lp (float x) { float l, b; run (x, l, b); return l; }
    float hp (float x) { float l, b; run (x, l, b); return x - k * b - l; }
    float bp (float x) { float l, b; run (x, l, b); return b * k; } // unity at its centre
    void clear() { ic1 = ic2 = 0.0f; }
};

// --- The resonator -----------------------------------------------------------------------------------------------
// A decaying rotation of one complex state: an impulse in rings as r^n sin(n w), its size the impulse's whatever the
// pitch, so a pitch sweep keeps its level (a filter's coefficients would not). A second hit adds to the ring as a
// bridged-T's second trigger does. c, s are r cos w and r sin w.
struct Resonator
{
    float re = 0.0f, im = 0.0f, c = 1.0f, s = 0.0f, r = 0.0f;

    void tune (float cycles, float r_) { r = r_; tune (cycles); }
    [[gnu::noinline]] void tune (float cycles)
    {
        const float u = cos2pi (cycles), v = sin2pi (cycles);
        if (r > 0.999998f)
        {
            // A very long ring can decay more slowly than the error of the
            // sine approximation. One inverse-square-root step near unity
            // restores the radius without altering the oscillator's angle.
            const double scale = r * (1.5 - 0.5 * ((double) u * u + (double) v * v));
            c = (float) (scale * u);
            s = (float) (scale * v);
        }
        else
            c = r * u, s = r * v;
    }
#ifdef FOUNDRY_NEON
    [[gnu::noinline]] FOUNDRY_PLACE (47) void tuneNearest (float cycles)
    {
        const float u = sin2piNearest (cycles + 0.25f), v = sin2piNearest (cycles);
        if (r > 0.999998f)
        {
            const double scale = r * (1.5 - 0.5 * ((double) u * u + (double) v * v));
            c = (float) (scale * u);
            s = (float) (scale * v);
        }
        else
            c = r * u, s = r * v;
    }
#endif
    // The same for a low pitch (under about 1 kHz at 48 kHz: an angle under 0.13 a sample), by Taylor series to 1e-8:
    // a third of tune's cost, for the voices retuned every sample (the kick's glide and sigh, the toms' diodes).
#ifdef FOUNDRY_NEON
    [[gnu::always_inline]]
#endif
    void tuneLow (float cycles)
    {
        if (cycles > 0.05f)
        {
            tune (cycles);
            return;
        }
        const float w = 2.0f * pi * cycles, w2 = w * w;
        // A fourth-order cosine can overpower a slow decay at high pitch.
        const float c4 = cycles > 0.03f ? 1.0f / 24.0f - w2 * (1.0f / 720.0f) : 1.0f / 24.0f;
        c = r * (1.0f - w2 * (0.5f - w2 * c4));
        s = r * w * (1.0f - w2 * (1.0f / 6.0f) * (1.0f - w2 * (1.0f / 20.0f)));
    }
    void strike (float x) { re += x; }
    float run()
    {
        const float nr = c * re - s * im;
        im = s * re + c * im;
        re = nr;
        return im;
    }
    // The band pass's answer, as a bridged-T gives it: the cosine phase, at its peak the moment it is struck (the
    // attack's snap), then rotated on.
    float ring()
    {
        const float y = re;
        const float nr = c * re - s * im;
        im = s * re + c * im;
        re = nr;
        return y;
    }
    float size() const { return std::fabs (re) + std::fabs (im); }
    void clear() { re = im = 0.0f; }
};

// --- Band-limited square -----------------------------------------------------------------------------------------
// Polynomial BLEP at both edges: cheap, and clean enough for the metal oscillators (a few hundred hertz into
// band-pass filters a few octaves up).
[[gnu::always_inline]] inline float blep (float t, float dt)
{
    if (t < dt)
    {
        t /= dt;
        return t + t - t * t - 1.0f;
    }
    if (t > 1.0f - dt)
    {
        t = (t - 1.0f) / dt;
        return t * t + t + t + 1.0f;
    }
    return 0.0f;
}
[[gnu::always_inline]] inline float squareAt (float phase, float dt)
{
    float half = phase + 0.5f;
    half -= half >= 1.0f ? 1.0f : 0.0f;
    return (phase < 0.5f ? 1.0f : -1.0f) + blep (phase, dt) - blep (half, dt);
}
// A rectangle high for `duty` of its cycle: the 808's Schmitt-trigger oscillators run at 47.98 % (Werner), which
// adds the even harmonics that fill the cowbell's and the metal's spectra between the odd ones.
[[gnu::always_inline]] inline float rectAt (float phase, float dt, float duty)
{
    float fall = phase + 1.0f - duty;
    fall -= fall >= 1.0f ? 1.0f : 0.0f;
    return (phase < duty ? 1.0f : -1.0f) + blep (phase, dt) - blep (fall, dt);
}

// The same, four oscillators at a time (the NEON unit's width): lane by lane the very operations above, so the
// very results. Both edges' polynomials are worked out and the right one picked.
using f4 = float __attribute__ ((vector_size (16)));
[[gnu::always_inline]] inline f4 blep4 (f4 t, f4 dt)
{
    const f4 one = { 1.0f, 1.0f, 1.0f, 1.0f }, none = {};
    const f4 a = t / dt, b = (t - 1.0f) / dt;
    f4 aa = a * a;
    // Round the product on its own, as in the scalar blep.
#if defined(__i386__) || defined(__x86_64__) || defined(_M_X64)
    __asm__ ("" : "+x"(aa));
#elif defined(__arm__) && !defined(__ARM_NEON)
    // Only the unit build without NEON, the reference for `make sp16-neon-parity`, has no
    // register for four lanes: hold each one on its own.
    for (int i = 0; i < 4; ++i)
    {
        float lane = aa[i];
        asm ("" : "+t"(lane));
        aa[i] = lane;
    }
#else
    asm ("" : "+w"(aa));
#endif
    const f4 rise = a + a - aa - 1.0f, fall = b * b + b + b + 1.0f;
    return t < dt ? rise : (t > one - dt ? fall : none);
}
[[gnu::always_inline]] inline f4 rectAt4 (f4 phase, f4 dt, float duty)
{
    const f4 one = { 1.0f, 1.0f, 1.0f, 1.0f }, none = {}, high = one, low = -one;
    f4 fall = phase + 1.0f - duty;
    fall -= fall >= 1.0f ? one : none;
    return (phase < duty ? high : low) + blep4 (phase, dt) - blep4 (fall, dt);
}

// A one-pole high pass at a few hertz: what the rectifying bends add as DC comes out.
struct DcBlock
{
    float x1 = 0.0f, y1 = 0.0f, a = 0.9985f; // a: its pole, about 11.5 Hz (0.9985 at 48 kHz)
    float run (float x)
    {
        const float y = x - x1 + a * y1;
        x1 = x, y1 = y;
        return y;
    }
    void clear() { x1 = y1 = 0.0f; }
};
} // namespace foundry
