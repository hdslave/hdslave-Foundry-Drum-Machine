// Foundry's engine: the sixteen voices, what a note does (which voice, its chance, its bar cycle, flam, sub-steps,
// nudge, humanize, the voices linked to it), choke groups, the side chain, the mix, the send effects and the master
// chain (bus compressor, analog-style filter and drive, volume, clip).
//
// Time is counted in samples from the first one rendered. The knobs that move between hits are worked out every
// `tick` (16) samples counted from there, and hits land on their sample, so the output is the same whatever the
// host's block sizes.
#pragma once

#include "fx.h"
#include "params.h"
#include "voice.h"

#include <algorithm>
#ifdef FOUNDRY_WAVES
#include <atomic>
#endif
#include <cmath>
#include <cstdint>
#include <cstring>

namespace foundry
{
// Keep the originating note with each strike, including delayed and linked layers.
// A choke for an old note must not cut the same drum's newer strike.
struct NoteAddress
{
    int32_t id = -1;
    int16_t channel = -1, key = -1;
    bool matches (NoteAddress target) const
    {
        return (target.id < 0 || id == target.id) && (target.channel < 0 || channel == target.channel)
            && (target.key < 0 || key == target.key);
    }
};

struct Hit
{
    int64_t due;
    float velocity, accent, transpose;
    uint32_t note; // the note it came from (its linked layers' hits share it)
    NoteAddress source {};
};

struct Engine
{
    // Even at 1000 BPM a 1/64 roll has at most 31 overlapping groups
    // (88 ms of nudge/humanize + 7/8 of a half beat), plus 40 flam hits.
    static constexpr int queueSize = 320;
#ifdef FOUNDRY_WAVES
    // Every drum has its own attack voice. Retriggers share a pool of decay voices.
    static constexpr int renderVoiceCount = 2 * voiceCount;
    static constexpr uint32_t tailMask = UINT32_MAX << voiceCount;
#else
    static constexpr int renderVoiceCount = voiceCount;
#endif

    void* meterContext = nullptr;
    void (*meterStrike) (void*, int, float, uint64_t) = nullptr; // voice, strength, the hit's time in samples
    Voice voices[renderVoiceCount];
    float m[M::count] {};
    // The kit values (and rate/tempo) the master coefficients were last worked out for, exactly: a kit write that
    // changes nothing for a subgroup leaves its coefficients as they are.
    float appliedM[M::count] {};
    double appliedRate = 0.0, appliedBpm = 0.0;
    bool masterValid = false;
#ifdef FOUNDRY_NEON
    bool reverbAudioMode = false, delayAudioMode = false, kitAudioMode = false;
    const float* revLevelRamp = nullptr;
    const float* dlyLevelRamp = nullptr;
#endif
    Shared sh;
    double rate = 48000.0;
    int64_t now = 0;

#if defined(FOUNDRY_NEON) || defined(FOUNDRY_MPC)
    // Offset successive queue heads by one cache line to avoid a four-set
    // collision when simultaneous notes read all sixteen heads.
    alignas (32) Hit queue[voiceCount][queueSize + 1];
#else
    Hit queue[voiceCount][queueSize];
#endif
#if defined(FOUNDRY_NEON) || defined(FOUNDRY_MPC)
    // One bit per layer. Parameter edits are infrequent compared to
    // scanning the Link control of every voice on every note.
    static_assert (voiceCount <= 16);
    uint16_t layers[voiceCount] {};
    // Parameters used on every strike stay together. Plain hits still
    // enter the queue for same-sample selection, layering and choking.
    unsigned plainHits = 0;
    uint8_t chokeGroup[voiceCount] {};
#endif
    unsigned activeMask = 0; // includes choked voices until render finishes draining them
    int queued[voiceCount] {};
    int64_t nextDue = INT64_MAX;
    uint32_t stoppedHits[voiceCount] {};
    NoteAddress origin, sounding[renderVoiceCount];
#ifdef FOUNDRY_WAVES
    uint32_t soundingStrike[voiceCount] {};
    int64_t tailStarted[voiceCount] {};
#endif
    void hostNote (NoteAddress address, float velocity)
    {
        origin = address;
        note (address.key, velocity);
        origin = {};
    }
    void hostChoke (NoteAddress target)
    {
#ifdef FOUNDRY_WAVES
        const float limit = decayCoef (0.013f, (float) rate);
#endif
        auto matches = [&] (NoteAddress source) {
#if !defined(FOUNDRY_SP16) && !defined(FOUNDRY_DESKTOP)
            // The MPC sends bank aliases for a pad cut. An explicit note ID
            // still means the original strike, even after a bank change.
            if (target.id == -1 && target.key >= 0 && source.key >= 0 && !m[M::keyMap] && !m[M::keysVoice]
                && padSlot (target.key) == padSlot (source.key))
                source.key = target.key;
#endif
            return source.matches (target);
        };
        for (int v = 0; v < voiceCount; ++v)
        {
            if (matches (sounding[v]))
            {
                voices[v].choke();
#ifdef FOUNDRY_SP16
                voices[v].hostFadeLimit = limit;
#elif defined(FOUNDRY_MPC)
                // Bound a sample's panic fade just like its overlap tails.
                // Keep the original choke time for a circuit playing alone.
                if (voices[v].file.own) voices[v].hostFadeLimit = limit;
#endif
            }
            int keep = 0;
            for (int j = 0; j < queued[v]; ++j)
                if (!matches (queue[v][j].source)) queue[v][keep++] = queue[v][j];
            queued[v] = keep;
        }
#ifdef FOUNDRY_WAVES
        for (unsigned mask = activeMask & tailMask; mask; mask &= mask - 1)
        {
            const int v = firstVoice (mask);
            if (matches (sounding[v]))
            {
                voices[v].choke();
                voices[v].hostFadeLimit = limit;
            }
        }
#endif
        findNextDue();
    }
    uint32_t notes = 0; // notes played, numbering their hits

    // The host's transport: the song's place is anchored to a sample and counted on from it, so it does not wobble
    // with the host's rounding; a jump, a tempo change or Play anchors it again.
    bool playing = false;
    double anchorBeats = 0.0, bpm = 120.0, barBeats = 4.0, playBar = 0.0;
    int64_t anchorSample = 0;

    Reverb reverb;
    Delay delay;
    float duckEnv = 0.0f, duckTick = 0.9f;
    float compEnv = 0.0f, compAtk = 0.1f, compRel = 0.001f, compThr = 0.0f, compSlope = 0.0f, compMakeup = 0.0f, compMix = 1.0f;
    bool compOn = false, compKeyed = false;
    bool filterDirty = false, pendingFilter = false;
    bool tickIdle = false; // nothing sounds this tick: decided at its start (a hit in it wakes it)
    int scVoice = -1; // the side-chain source, -1 none
    Svf afx[2];
    int afxMode = 0;
    Svf previousFilter[2];
    int previousMode = 0, switchLeft = 0, switchLength = 1;
    float switchScale = 1.0f;
    float afxDrive = 0.0f, afxNorm = 1.0f, volume = 1.0f;
    float gain = 1.0f, gainStep = 0.0f;
    int gainFrames = 0;
    int clip = 1;
    int8_t gmVoice[128];

    // Aligned for the vector unit: the mixing loops then need no lead-in, whatever the voices' size.
    alignas (16) float buf[tick] {};
    alignas (16) float mixL[tick] {}, mixR[tick] {}, revIn[tick] {}, dlyIn[tick] {}, key[tick] {};

    Engine()
    {
        for (int v = 0; v < voiceCount; ++v)
            voices[v].init (v);
        std::memset (gmVoice, -1, sizeof (gmVoice));
        for (int v = voiceCount - 1; v >= 0; --v)
            for (int8_t k : voiceSpecs[v].gm)
            {
                if (k < 0)
                    break; // the list's end: the places after it are zeros, which are not key 0
                gmVoice[k] = (int8_t) v;
            }
        for (uint32_t i = 0; i < table().count; ++i)
            set (table().rows[i].id, table().rows[i].def);
    }

    void prepare (double sampleRate, uint32_t)
    {
        switchLeft = 0;
        rate = sampleRate;
        switchLength = std::max (1, (int) (0.002 * rate));
        switchScale = 1.0f / (float) switchLength;
#ifdef FOUNDRY_NEON
        // Invalidate rate-dependent coefficients before the next strike.
        sh.dcPole = sh.declick = 0.0f;
        sh.envDecay = -1.0f;
#endif
        sh.rate = (float) rate;
        sh.invRate = (float) (1.0 / rate);
#ifdef FOUNDRY_WAVES
        sh.wave.set ((float) rate);
#endif
        reverb.prepare ((float) rate);
        delay.prepare ((float) rate);
        masterValid = false; // the rate and the lines' lengths are new: every coefficient is worked out again
        applyMaster();
#ifdef FOUNDRY_NEON
        for (auto& v : voices) v.cachedModel = -1;
#endif
        reset();
#ifdef FOUNDRY_NEON
        // Activation runs outside process(), possibly on a different thread.
        // Seed only the nearest/flush path, then restore the full host FPSCR.
        unsigned saved;
        asm volatile ("vmrs %0, fpscr" : "=r" (saved) :: "memory");
        asm volatile ("vmsr fpscr, %0" :: "r" ((saved & ~(3u << 22)) | (1u << 24)) : "memory");
        prepareCircuits();
        asm volatile ("vmsr fpscr, %0" :: "r" (saved) : "memory");
#endif
    }

#ifdef FOUNDRY_NEON
    [[gnu::noinline]] void prepareCircuits()
    {
        Shared setup = sh;
        setup.neon = true;
        setup.lfoBeats = 0.0;
        for (int v = 0; v < voiceCount; ++v)
        {
            auto& voice = voices[v];
            Voice seed = voice;
            seed.trigger (1.0f, 0.0f, 0.0f, setup);
            voice.copyCircuit (seed);
            voice.levelGain = seed.levelGain;
            voice.levelDb = seed.levelDb;
            voice.preparedLevel = true;
        }
    }
#endif

    void reset()
    {
        now = anchorSample = 0;
        anchorBeats = playBar = 0.0;
        playing = tickIdle = false;
        notes = 0;
        activeMask = 0; // Link settings survive reset with the other parameters.
        origin = {};
        sh.duck = 0.0f;
        gain = volume;
        gainFrames = switchLeft = 0;
        if (pendingFilter || filterDirty)
            changeFilter();
        for (int i = 0; i < voiceCount; ++i)
        {
            Voice fresh;
            fresh.init (i);
            std::copy_n (voices[i].p, V::count, fresh.p);
#ifdef FOUNDRY_NEON
            // A reset can run on the audio thread. Keep matching coefficients
            // without preparing the voices again or retaining their tails.
            if (voices[i].cachedModel >= 0)
                fresh.copyCircuit (voices[i]);
#endif
            voices[i] = fresh;
            sounding[i] = {};
            stoppedHits[i] = 0;
        }
#ifdef FOUNDRY_WAVES
        // The tails go silent with `activeMask`. One that still names its file would hold up the drum's next one.
        for (int i = voiceCount; i < renderVoiceCount; ++i)
            voices[i].file.stop();
#endif
        std::fill (queued, queued + voiceCount, 0);
        nextDue = INT64_MAX;
        reverb.clear();
        delay.clear();
        duckEnv = 0.0f;
        compEnv = 0.0f;
        afx[0].clear(), afx[1].clear();
    }

    // --- Parameters -----------------------------------------------------------------------------------------------
#ifdef FOUNDRY_NEON
    static constexpr uint64_t controlParamMask =
        (1ull << V::level) | (1ull << V::pan) | (1ull << V::reverb) | (1ull << V::delay) | (1ull << V::duck)
        | (((1ull << (V::fltEnv - V::bendType + 1)) - 1ull) << V::bendType)
        | (((1ull << (V::muteDecay - V::lfoTarget + 1)) - 1ull) << V::lfoTarget);
    static bool controlParam (const Voice& voice, uint32_t off)
    {
        return ((controlParamMask >> off) & 1ull) != 0 || (voice.type == Type::maraca && off == V::slot0 + 1);
    }
#endif
    void set (uint32_t id, float value)
    {
        if (id < M::count)
        {
#ifdef FOUNDRY_NEON
            if (masterValid && !std::memcmp (&m[id], &value, sizeof value))
                return;
            // A return fader only scales the wet signal. Reuse the coefficients
            // if the last setup ran in the same audio mode. Activation, tempo
            // changes and other effect edits still use the full setup.
            if (((id == M::revLevel && reverbAudioMode) || (id == M::dlyLevel && delayAudioMode))
                && masterValid && m[id] != value && neonAudioMode())
            {
                (id == M::revLevel ? reverb.level : delay.level) = value;
                appliedM[id] = m[id] = value;
                return;
            }
            // Kit Tune and Kit Decay are read at strikes. The choke and duck
            // coefficients are unchanged if they were set in this mode.
            if ((id == M::kitTune || id == M::kitDecay) && kitAudioMode && masterValid
                && m[id] != value && neonAudioMode())
            {
                appliedM[id] = m[id] = value;
                sh.kitTune = m[M::kitTune];
                if (id == M::kitDecay)
                    sh.kitDecay = std::exp2 (1.5f * value);
                return;
            }
#endif
            m[id] = value;
            applyMaster();
            return;
        }
        if (id < voiceIdBase || id >= idLimit)
            return;
        const uint32_t v = (id - voiceIdBase) / voiceIdStride, off = (id - voiceIdBase) % voiceIdStride;
        if (off < V::count)
        {
#ifdef FOUNDRY_NEON
            // Slots 0–7 and 8–10 are separate ranges in the saved format.
            if (((off >= V::slot0 && off < V::bendType) || (off >= V::slot8 && off < V::slot8 + 3))
                && std::memcmp (&voices[v].p[off], &value, sizeof value))
                voices[v].cachedModel = -1;
#endif
#if defined(FOUNDRY_NEON) || defined(FOUNDRY_MPC)
            if (off == V::choke)
                chokeGroup[v] = (uint8_t) value;
            if (off == V::link)
            {
                const int old = (int) voices[v].p[off] - 1, target = (int) value - 1;
                if ((unsigned) old < voiceCount)
                    layers[old] &= ~(1u << v);
                if ((unsigned) target < voiceCount && (unsigned) target != v)
                    layers[target] |= 1u << v;
            }
#endif
#ifdef FOUNDRY_NEON
            if (controlParam (voices[v], off))
            {
                voices[v].controlMode = Voice::ctrlFull;
                voices[v].steadyControl = false;
            }
            voices[v].p[off] = value;
#else
            voices[v].steadyControl = false;
            voices[v].p[off] = value;
#endif
#ifdef FOUNDRY_WAVES
            if (activeMask & tailMask)
                updateTailParam (v, off, value);
#endif
#if defined(FOUNDRY_NEON) || defined(FOUNDRY_MPC)
            if (off >= V::prob && off <= V::nudge)
            {
                const float* p = voices[v].p;
                if (p[V::prob] == 1.0f && p[V::cycle] == 0.0f && p[V::nudge] == 0.0f
                    && p[V::flam] == 0.0f && p[V::subStep] == 0.0f)
                    plainHits |= 1u << v;
                else
                    plainHits &= ~(1u << v);
            }
#endif
        }
    }

    void changeFilter()
    {
        const float f = m[M::afxFilter];
        const int mode = std::fabs (f) < 0.01f ? 0 : (f < 0.0f ? 1 : 2);
        Svf next;
        if (mode)
        {
            const float hz = f < 0.0f ? afxLowPassHz (f) : afxHighPassHz (f);
            next.setHz (hz, 2.0f - 1.9f * m[M::afxReso], (float) rate);
        }
        auto matches = [&] (int path, const Svf& state) {
            return mode == path && (!mode || (state.a1 == next.a1 && state.a2 == next.a2
                                               && state.a3 == next.a3 && state.k == next.k));
        };
        filterDirty = pendingFilter = false;
        if (matches (afxMode, afx[0]))
            return;
        if (switchLeft && matches (previousMode, previousFilter[0]))
        {
            std::swap (previousMode, afxMode);
            for (int ch = 0; ch < 2; ++ch)
                std::swap (afx[ch], previousFilter[ch]);
            switchLeft = switchLength - switchLeft;
            return;
        }
        if (switchLeft && switchLeft < switchLength)
        {
            // Both paths are audible. Keep their histories intact until
            // the fade finishes, then take the latest knob position.
            pendingFilter = true;
            return;
        }
        if (!switchLeft)
        {
            switchLeft = (now && !tickIdle) ? switchLength : 0;
            previousMode = afxMode;
            std::copy_n (afx, 2, previousFilter);
        }
        afxMode = mode;
        for (int ch = 0; ch < 2; ++ch)
        {
            afx[ch] = next;
            // Retuning the same path keeps the resonance already ringing.
            if (mode == previousMode)
            {
                afx[ch].ic1 = previousFilter[ch].ic1;
                afx[ch].ic2 = previousFilter[ch].ic2;
            }
        }
    }

    // The kit's controls into the effects and what the voices share. Each subgroup is worked out only when one of
    // its own inputs (or the rate) actually changed, to the float: the coefficients are pure functions of them.
    void applyMaster()
    {
        const float r = (float) rate;
        const bool rateMoved = ! masterValid || rate != appliedRate;
        auto moved = [&] (uint32_t id) { return rateMoved || m[id] != appliedM[id]; };
        if (moved (M::kitTune) || moved (M::kitDecay) || moved (M::chokeTime) || moved (M::scRelease))
        {
#ifdef FOUNDRY_NEON
            kitAudioMode = neonAudioMode();
#endif
            sh.kitTune = m[M::kitTune];
            sh.kitDecay = std::exp2 (1.5f * m[M::kitDecay]);
            sh.chokeCoef = decayCoef (chokeMs (m[M::chokeTime]) * 0.001f, r);
            duckTick = std::exp (-(float) tick / (releaseMs (m[M::scRelease]) * 0.001f * r)); // back to 1/e of the dip in Release
        }
        if (moved (M::revLevel) || moved (M::revTime) || moved (M::revPreDelay) || moved (M::revTone) || moved (M::revLowCut)
            || moved (M::revMod))
        {
#ifdef FOUNDRY_NEON
            reverbAudioMode = neonAudioMode();
#endif
            reverb.set (revSeconds (m[M::revTime]), m[M::revTone], m[M::revPreDelay], lowCutHz (m[M::revLowCut]), m[M::revMod], m[M::revLevel]);
        }
        setDelay();
        if (moved (M::comp) || moved (M::compAttack) || moved (M::compRelease) || moved (M::compMix) || moved (M::compKey)
            || moved (M::scSource))
        {
            const float amount = m[M::comp];
            compOn = amount > 0.0f;
            compThr = -30.0f * amount;
            const float ratio = 1.0f + 7.0f * amount;
            compSlope = 1.0f - 1.0f / ratio;
            scVoice = (int) m[M::scSource] - 1;
            compKeyed = m[M::compKey] >= 0.5f && scVoice >= 0;
            compMakeup = compKeyed ? 0.0f : -compThr * compSlope * 0.6f; // keyed, it only ducks
            compAtk = 1.0f - std::exp (-1.0f / (compAttackMs (m[M::compAttack]) * 0.001f * r));
            compRel = 1.0f - std::exp (-1.0f / (releaseMs (m[M::compRelease]) * 0.001f * r));
            compMix = m[M::compMix];
        }
        // Apply only the final cutoff and resonance at a sample boundary.
        // Intermediate writes must not retune the outgoing filter.
        if (moved (M::afxFilter) || moved (M::afxReso))
            filterDirty = true;
        if (moved (M::afxDrive))
        {
            afxDrive = driveScale (m[M::afxDrive], 4.0f);
            afxNorm = afxDrive > 0.0f ? 1.0f / tanhFast (afxDrive) : 1.0f;
        }
        if (moved (M::volume))
        {
            volume = dbGain (m[M::volume]);
            if (now == 0 || tickIdle)
            {
                gain = volume;
                gainFrames = 0;
            }
            else
            {
                // A two-millisecond ramp, including when crossing the mute detent.
                gainFrames = std::max (1, (int) (0.002 * rate));
                gainStep = (volume - gain) / (float) gainFrames;
            }
        }
        clip = (int) m[M::clip];
        for (uint32_t i = 0; i < M::count; ++i)
            appliedM[i] = m[i];
        appliedRate = rate;
        masterValid = true;
    }
    void setDelay()
    {
        if (masterValid && bpm == appliedBpm && rate == appliedRate && m[M::dlyTime] == appliedM[M::dlyTime]
            && m[M::dlyFeedback] == appliedM[M::dlyFeedback] && m[M::dlyTone] == appliedM[M::dlyTone]
            && m[M::dlyMode] == appliedM[M::dlyMode] && m[M::dlyLevel] == appliedM[M::dlyLevel]
            && m[M::dlyToRev] == appliedM[M::dlyToRev])
            return;
        const double seconds = dlyTimeBeats[(int) m[M::dlyTime]] * 60.0 / bpm;
#ifdef FOUNDRY_NEON
        delayAudioMode = neonAudioMode();
#endif
        delay.set (seconds, m[M::dlyFeedback], m[M::dlyTone], (int) m[M::dlyMode], m[M::dlyLevel], m[M::dlyToRev]);
        appliedBpm = bpm;
    }

    // --- The transport ----------------------------------------------------------------------------------------------
    double beatsPerSample() const { return bpm / (60.0 * rate); }
    double beatsAt (int64_t sample) const { return anchorBeats + (double) (sample - anchorSample) * beatsPerSample(); }

    // At a block's start: playing or not, the song's place there (NaN: the host gives none), tempo, beats a bar.
    void transport (bool play, double beats, double tempo, double bar)
    {
        if (std::isfinite (tempo) && tempo > 0.0)
            tempo = std::min (std::max (tempo, 1.0), 1000.0); // a sane range only: the clock math divides and rounds by it
        else
            tempo = 0.0; // no usable tempo: keep the last one
        if (tempo > 0.0 && tempo != bpm)
        {
            if (playing)
                anchorBeats = beatsAt (now), anchorSample = now;
            bpm = tempo;
            setDelay();
        }
        barBeats = bar > 0.0 ? bar : 4.0;
        if (play)
        {
            const bool placed = beats == beats;
            const double expected = playing ? beatsAt (now) : (placed ? beats : 0.0);
            const double target = placed ? beats : expected;
            if (! playing || std::fabs (target - expected) > 0.5 * beatsPerSample())
            {
                anchorBeats = target, anchorSample = now;
                if (! playing)
                    playBar = barOf (target);
            }
        }
        playing = play;
    }

    // --- Notes --------------------------------------------------------------------------------------------------
    // The voice a key plays and how far it is transposed (the Keys voice), -1 none.
    // Key Map Pads: keys 36-51 are pads A01-A16. With no Keys voice every other key plays a pad too, as its bank's
    // pad: the pad's slot is (key - 36) mod 16, so banks B-D (52-99, the MPC's - / + in the Drums layout) and the
    // keys below play the same sixteen voices, at the same sound. With a Keys voice the keys outside 36-51 play it
    // chromatically from 60, as before. Key Map GM keeps its own keys.
    int voiceOf (int key, float& transpose) const { return voiceOf (key, transpose, m[M::keyMap] >= 0.5f, (int) m[M::keysVoice]); }
    // The same for a Key Map and Keys voice given (the pads' lights read them off the audio thread).
    int voiceOf (int key, float& transpose, bool gm, int keys) const
    {
        transpose = 0.0f;
        int v = gm ? gmVoice[key & 127] : (key >= 36 && key < 36 + voiceCount ? (int) padVoice[key - 36] : -1);
        if (v >= 0)
            return v;
#ifndef FOUNDRY_DESKTOP
        if (!gm && keys <= 0)
            return (int) padVoice[padSlot (key)];
#endif
        if (keys <= 0 || (gm && key < 84))
            return -1;
        transpose = (float) (key - (gm ? 96 : 60));
        return keys - 1;
    }

    void note (int key, float velocity)
    {
        float transpose = 0.0f;
        const int v = voiceOf (key, transpose);
        if (v < 0)
            return;
        playVoice (v, velocity, transpose);
    }

    // The note's voice and the voices linked to it. Humanize's numbers (how late, how much softer) are the note's,
    // drawn as its voice's, so its layers land together; each layer keeps its own Prob and Cycle.
    // audition: the page's Push, which plays the voice and its linked layers whatever their Prob and Cycle.
    void playVoice (int v, float velocity, float transpose, bool audition = false)
    {
        const uint32_t note = ++notes;
        float late = 0.0f, softer = 0.0f;
        if (m[M::humanize] != 0.0f)
        {
            const double beats = beatsAt (now);
            late = chance (v, beats, 1);
            softer = chance (v, beats, 2);
        }
        hitVoice (v, velocity, transpose, note, late, softer, audition);
#if defined(FOUNDRY_NEON) || defined(FOUNDRY_MPC)
        // Take the lowest bit first to preserve layer and mix order.
        for (unsigned mask = layers[v]; mask; mask &= mask - 1)
            hitVoice (__builtin_ctz (mask), velocity, transpose, note, late, softer, audition);
#else
        for (int u = 0; u < voiceCount; ++u)
            if (u != v && (int) voices[u].p[V::link] == v + 1)
                hitVoice (u, velocity, transpose, note, late, softer, audition);
#endif
    }

    // The bar a place in the song is in, counted from its top. A note a hair before a bar line (a host that puts
    // notes on the nearest frame) is in the new bar: half a sample of slack.
    double barOf (double beats) const { return std::floor ((beats + 0.5 * beatsPerSample()) / barBeats); }

    // The voice's random numbers: from the song's place when playing (the same hits when the same part plays
    // again), from a count of its hits when stopped.
    float chance (int v, double beats, int k) const
    {
        if (playing)
            return hash01 ((uint64_t) std::llround (beats * 960.0) * 64u + (uint64_t) v * 4u + (uint64_t) k + 0x5eedull);
        return hash01 ((uint64_t) stoppedHits[v] * 64u + (uint64_t) v * 4u + (uint64_t) k + 0xc0ffeeull);
    }

    void hitVoice (int v, float velocity, float transpose, uint32_t note, float late, float softer, bool audition = false)
    {
#if defined(FOUNDRY_NEON) || defined(FOUNDRY_MPC)
        // The linear, unhumanized path still counts stopped notes so
        // later probability and timing draws keep the same sequence.
        if ((plainHits & (1u << v)) && m[M::humanize] == 0.0f && m[M::velCurve] == 1.0f)
        {
            if (!playing)
                ++stoppedHits[v];
            const float accent = velocity * 127.0f >= m[M::accentVel] - 0.5f ? m[M::accent] : 0.0f;
            push (v, { now, clampf (velocity, 0.0f, 1.0f), accent, transpose, note });
            return;
        }
#endif
        schedule (v, velocity, transpose, note, late, softer, audition);
    }

    [[gnu::noinline]] void schedule (int v, float velocity, float transpose, uint32_t note, float late, float softer, bool audition)
    {
        const Voice& voice = voices[v];
        const bool probability = !audition && voice.p[V::prob] < 1.0f;
        const float r = probability ? chance (v, beatsAt (now), 0) : 0.0f;
        if (! playing)
            ++stoppedHits[v];
        if (probability && r >= voice.p[V::prob])
            return;
        const int cycle = (int) voice.p[V::cycle];
        if (! audition && playing && cycle != 0)
        {
            const double bar = barOf (beatsAt (now));
            const int nth = cycleOf[cycle][0], every = cycleOf[cycle][1];
            if (every == 0)
            {
                if (bar != playBar)
                    return;
            }
            else
            {
                int64_t at = (int64_t) bar % every;
                at += at < 0 ? every : 0;
                if (at + 1 != nth)
                    return;
            }
        }
        const float human = m[M::humanize];
        const float exponent = velCurveExponent[(int) m[M::velCurve]];
        float vel = clampf (velocity, 0.0f, 1.0f);
#ifdef FOUNDRY_NEON
        if (exponent != 1.0f)
#endif
            vel = std::pow (vel, exponent);
        const float accent = velocity * 127.0f >= m[M::accentVel] - 0.5f ? m[M::accent] : 0.0f;
        vel *= 1.0f - 0.25f * human * softer;
        // A plain hit is still queued for choke groups and layering.
        if (voice.p[V::nudge] == 0.0f && human == 0.0f && voice.p[V::flam] == 0.0f && voice.p[V::subStep] == 0.0f)
        {
            push (v, { now, vel, accent, transpose, note });
            return;
        }
        const double ms = voice.p[V::nudge] + 8.0 * human * late;
        const double start = ms * 0.001 * rate;
        const int subs = subStepCounts[(int) voice.p[V::subStep]];
        const double spacing = stepBeats[(int) m[M::step]] * 60.0 / bpm * rate / subs;
        const double flam = voice.p[V::flam] * 0.001 * rate;
        for (int k = 0; k < subs; ++k)
        {
            const double t = start + spacing * k;
            if (k == 0 && flam > 0.0)
            {
                push (v, { now + std::llround (t), vel * 0.45f, 0.0f, transpose, note });
                push (v, { now + std::llround (t + flam), vel, accent, transpose, note });
            }
            else
                push (v, { now + std::llround (t), vel, accent, transpose, note });
        }
    }

#ifdef FOUNDRY_NEON
    [[gnu::noinline]]
#endif
    void push (int v, const Hit& h)
    {
        int n = queued[v];
        if (n == queueSize)
            return;
        int at = n;
        while (at > 0 && queue[v][at - 1].due > h.due)
            queue[v][at] = queue[v][at - 1], --at;
        queue[v][at] = h;
        queue[v][at].source = origin;
        queued[v] = n + 1;
        nextDue = std::min (nextDue, h.due);
    }
    void findNextDue()
    {
        nextDue = INT64_MAX;
        for (int v = 0; v < voiceCount; ++v)
            if (queued[v] > 0)
                nextDue = std::min (nextDue, queue[v][0].due);
    }
#ifdef FOUNDRY_NEON
    int64_t nextDueAfterNow() const
    {
        if (nextDue > now)
            return nextDue;
        int64_t next = INT64_MAX;
        for (int v = 0; v < voiceCount; ++v)
            for (int i = 0; i < queued[v]; ++i)
                if (queue[v][i].due > now)
                {
                    next = std::min (next, queue[v][i].due);
                    break;
                }
        return next;
    }
#endif

    // How hard a hit strikes its voice: the level trigger() gives it, the accent in.
    float strength (int v, const Hit& h) const
    {
        const float vs = voices[v].p[V::velSens];
        return (1.0f - vs + vs * h.velocity) * (1.0f + h.accent * voices[v].p[V::accent]);
    }
    // Of voice v's first n hits (those due now), the one that plays: the strongest, the later on a tie; of `note`'s
    // hits only, unless `any`. -1: none.
    int strongest (int v, int n, bool any, uint32_t note) const
    {
        int best = -1;
        float most = 0.0f;
        for (int i = 0; i < n; ++i)
        {
            if (! any && queue[v][i].note != note)
                continue;
            const float s = strength (v, queue[v][i]);
            if (best < 0 || s >= most)
                best = i, most = s;
        }
        return best;
    }

    int groupOf (int v) const
    {
#if defined(FOUNDRY_NEON) || defined(FOUNDRY_MPC)
        return chokeGroup[v];
#else
        return (int) voices[v].p[V::choke];
#endif
    }

#ifdef FOUNDRY_WAVES
    [[gnu::noinline]] void updateTailParam (unsigned drum, unsigned offset, float value)
    {
        for (unsigned mask = activeMask & tailMask; mask; mask &= mask - 1)
        {
            auto& tail = voices[firstVoice (mask)];
            if ((unsigned) tail.index != drum)
                continue;
            tail.p[offset] = value;
#ifdef FOUNDRY_NEON
            if (controlParam (tail, offset))
            {
                tail.steadyControl = false;
                tail.controlMode = Voice::ctrlFull;
            }
#else
            tail.steadyControl = false;
#endif
        }
    }

    [[gnu::noinline]] void keepTail (int v)
    {
        const unsigned free = ~activeMask & tailMask;
        int slot = free ? firstVoice (free) : -1;
        if (slot < 0)
        {
            // A full pool can replace a tail of this drum. Other drums keep their decay.
            for (int i = voiceCount; i < renderVoiceCount; ++i)
                if (voices[i].index == v && (slot < 0 || tailStarted[i - voiceCount] < tailStarted[slot - voiceCount]))
                    slot = i;
            if (slot < 0)
                return;
        }
        const float displaced = free ? 0.0f : voices[slot].lastOut;
        auto& voice = voices[v];
        voices[slot] = voice;
        sounding[slot] = sounding[v];
        tailStarted[slot - voiceCount] = now;
        activeMask |= 1u << slot;
        voice.clearState();
        voice.active = false;
        voice.lastOut = 0.0f;
        voice.declick = displaced;
        if (displaced != 0.0f)
            voice.declickCoef = sh.declickStep();
    }

    void chokeTails (int v, int group, uint32_t firing)
    {
        for (unsigned mask = activeMask & tailMask; mask; mask &= mask - 1)
        {
            auto& tail = voices[firstVoice (mask)];
            if ((tail.index == v || ! ((firing >> tail.index) & 1u)) && groupOf (tail.index) == group)
                tail.choke();
        }
    }
#endif

    // `firing`: the voices hit on this sample, which this hit does not choke.
    void fire (int v, const Hit& h, uint32_t firing)
    {
        Voice& voice = voices[v];
        const int group = groupOf (v);
        if (group != 0)
        {
            for (int u = 0; u < voiceCount; ++u)
                if (u != v && ! ((firing >> u) & 1u) && groupOf (u) == group)
                    voices[u].choke();
#ifdef FOUNDRY_WAVES
            if (activeMask & tailMask)
                chokeTails (v, group, firing);
#endif
        }
#ifdef FOUNDRY_WAVES
        // A flam or roll belonging to one trigger keeps its original articulation.
        else if (voice.active && !voice.fading && !voice.draining && soundingStrike[v] != h.note
#ifdef FOUNDRY_MPC
                 && m[M::overlap] != 0.0f
#endif
                )
            keepTail (v);
        soundingStrike[v] = h.note;
#endif
        sounding[v] = h.source;
#ifdef FOUNDRY_WAVES
        voice.trigger (h.velocity, h.accent, h.transpose, sh, waves[v]);
#else
        voice.trigger (h.velocity, h.accent, h.transpose, sh);
#endif
        if (meterStrike) meterStrike (meterContext, v, h.velocity, (uint64_t) now);
        tickIdle = false;
        if (v == scVoice)
            duckEnv = 1.0f;
    }
    // The hits due on this sample (the host gives every note of a block its first frame, so notes close together on
    // one pad land on one sample). A voice hit more than once plays its strongest hit, once: an accent and a ghost
    // together keep the accent. Voices of a choke group hit by separate notes: the lowest plays (the closed hat
    // before the open one, as on the 808 and 909) and the others' hits go. Voices hit together never choke each
    // other, so a note's linked layers all sound.
    void fireDue()
    {
        sh.lfoBeats = lfoBeats(); // all queued strikes here land on the same sample
        int due[voiceCount], pick[voiceCount];
        for (int v = 0; v < voiceCount; ++v)
        {
            int n = 0;
            while (n < queued[v] && queue[v][n].due <= now)
                ++n;
            due[v] = n;
            pick[v] = n == 1 ? 0 : strongest (v, n, true, 0);
        }
        uint32_t firing = 0;
        for (int v = 0; v < voiceCount; ++v)
        {
            if (pick[v] < 0)
                continue;
            const int group = groupOf (v);
            int lowest = v;
            if (group != 0)
                for (int u = 0; u < v && lowest == v; ++u)
                    if (pick[u] >= 0 && groupOf (u) == group)
                        lowest = u;
            if (lowest != v)
                pick[v] = strongest (v, due[v], false, queue[lowest][pick[lowest]].note);
            if (pick[v] >= 0)
                firing |= 1u << v;
        }
        activeMask |= firing;
        for (int v = 0; v < voiceCount; ++v)
        {
            if (pick[v] >= 0)
                fire (v, queue[v][pick[v]], firing);
            const int n = due[v];
            if (n > 0)
            {
                for (int i = n; i < queued[v]; ++i)
                    queue[v][i - n] = queue[v][i];
                queued[v] -= n;
            }
        }
        findNextDue();
    }

    double lfoBeats() const { return playing ? beatsAt (now) : (double) now * beatsPerSample(); }

    static int firstVoice (unsigned mask)
    {
#if defined(_MSC_VER) && !defined(__clang__)
        int index = 0;
        while (!(mask & 1u))
            mask >>= 1, ++index;
        return index;
#else
        return __builtin_ctz (mask);
#endif
    }

    void controlTick()
    {
        duckEnv *= duckTick;
        sh.duck = duckEnv;
        // A quiet tick has no active voices. fire() wakes it even
        // when a note lands partway through the tick.
        if (tickIdle)
            return;
        sh.lfoBeats = lfoBeats();
        for (unsigned mask = activeMask; mask; mask &= mask - 1)
        {
            Voice& v = voices[firstVoice (mask)];
#ifdef FOUNDRY_NEON
            if (!sh.neon || !v.steadyControl)
#else
            if (!v.steadyControl || v.filterMode)
#endif
                v.control (sh, false);
        }
    }

#ifdef FOUNDRY_WAVES
    // --- The drums' own files ---------------------------------------------------------------------------------------
    // The main thread reads a file and publishes it in `pending`. The audio thread installs it between blocks and puts
    // the one it replaces in `retired` once no voice reads it, for the main thread to free. Each side only exchanges
    // pointers: nothing here waits, allocates or frees.
    const Wave* waves[voiceCount] {};
    const Wave* leaving[voiceCount] {}; // replaced, and perhaps still fading out in a voice
    std::atomic<const Wave*> pending[voiceCount] {}, retired[voiceCount] {};
    unsigned arriving = 0; // drums whose `pending` has not been looked at since the last hand-over
    unsigned loaded = 0;   // drums with a file, or with an old one on its way out
    bool handingOver = false;

    static bool plays (const Voice& voice, const Wave* wave) { return voice.file.wave == wave; }
    // Returns whether a file went back to the main thread.
    [[gnu::noinline]] bool takeWaves()
    {
        bool returned = false;
        handingOver = false;
        for (int d = 0; d < voiceCount; ++d)
        {
            if (const Wave* old = leaving[d]; old && !retired[d].load (std::memory_order_acquire)
                && std::none_of (voices, voices + renderVoiceCount, [old] (const Voice& v) { return plays (v, old); }))
            {
                retired[d].store (old, std::memory_order_release);
                leaving[d] = nullptr;
                returned = true;
            }
            if (((arriving >> d) & 1u) && !leaving[d])
            {
                arriving &= ~(1u << d);
                if (pending[d].load (std::memory_order_relaxed))
                {
                    const Wave* next = pending[d].exchange (nullptr, std::memory_order_acq_rel);
                    leaving[d] = waves[d];
                    waves[d] = next == &noWave ? nullptr : next;
                    // The old file stops as an outside cut does, within 20 ms.
                    const float limit = decayCoef (0.013f, (float) rate);
                    for (auto& voice : voices)
                        if (leaving[d] && plays (voice, leaving[d]))
                            voice.choke(), voice.hostFadeLimit = limit;
                }
            }
            handingOver |= leaving[d] != nullptr;
            const unsigned bit = 1u << d;
            loaded = waves[d] || leaving[d] ? loaded | bit : loaded & ~bit;
        }
        handingOver |= arriving != 0;
        return returned;
    }
    // A file may hold more silence than a host waits for before it lets a quiet plug-in sleep.
    bool playingWave() const
    {
        if (loaded)
            for (unsigned mask = activeMask; mask; mask &= mask - 1)
                if (voices[firstVoice (mask)].file.wave)
                    return true;
        return false;
    }

#endif
    // --- Rendering ------------------------------------------------------------------------------------------------
    // The mix into left / right; the side-chain source voice alone into keyL / keyR (either may be null).
    void render (float* left, float* right, uint32_t frames, float* keyL = nullptr, float* keyR = nullptr)
    {
        if (filterDirty)
            changeFilter();
        uint32_t done = 0;
        while (done < frames)
        {
            const int phase = (int) (now % tick);
            if (phase == 0)
                controlTick();
            if (nextDue <= now)
                fireDue();
            if (phase == 0 && !tickIdle)
                tickIdle = quietNow();
            int64_t n = std::min<int64_t> (frames - done, tick - phase);
            if (nextDue > now)
                n = std::min<int64_t> (n, nextDue - now);
#ifdef FOUNDRY_NEON
            if (sh.neon && n >= fast::least && !tickIdle)
                chunkFast (left + done, right ? right + done : nullptr, (int) n, phase);
            else
#endif
            chunk (left + done, right ? right + done : nullptr, (int) n, phase);
#ifdef FOUNDRY_NEON
            // The two side-chain channels carry the same mono signal.
            if (n == tick && keyL && keyR)
            {
                for (int i = 0; i < tick; i += 4)
                {
                    const auto x = vld1q_f32 (key + i);
                    vst1q_f32 (keyL + done + i, x);
                    vst1q_f32 (keyR + done + i, x);
                }
            }
            else
#endif
            {
                if (keyL)
                    std::memcpy (keyL + done, key, sizeof (float) * (size_t) n);
                if (keyR)
                    std::memcpy (keyR + done, key, sizeof (float) * (size_t) n);
            }
            now += n;
            done += (uint32_t) n;
        }
    }

#ifdef FOUNDRY_NEON
    // Keep one copy for all four buses.
    [[gnu::noinline]] static void mixBus (float* to, const float* src, int n, const float* ramp, float a, float b)
    {
        for (int i = 0; i < n; ++i)
            to[i] += src[i] * (a == b ? a : a + (b - a) * ramp[i]);
    }

    // chunk() for the vector unit: four samples or more, while the audio thread rounds and flushes as that unit does
    // (Shared::neon). The same samples to the last bit; chunk() keeps the shorter runs between a host's events.
    FOUNDRY_HOT_MEMBER (35, void, chunkFast, (float* left, float* right, int n, int phase), (left, right, n, phase))
    {
        // A vector from the middle of a tick may reach past its end.
        static constexpr float ramp[tick + 3] = { 1 / 16.f, 2 / 16.f, 3 / 16.f, 4 / 16.f, 5 / 16.f, 6 / 16.f, 7 / 16.f, 8 / 16.f,
                                                  9 / 16.f, 10 / 16.f, 11 / 16.f, 12 / 16.f, 13 / 16.f, 14 / 16.f, 15 / 16.f, 1.f };
        const auto none = vdupq_n_f32 (0.0f);
        for (int i = 0; i < n; i += 4)
        {
            vst1q_f32 (mixL + i, none);
            vst1q_f32 (mixR + i, none);
            vst1q_f32 (revIn + i, none);
            vst1q_f32 (dlyIn + i, none);
            vst1q_f32 (key + i, none);
        }
        for (unsigned mask = activeMask; mask; mask &= mask - 1)
        {
            const int index = firstVoice (mask);
            Voice& v = voices[index];
            fast::render (v, buf, n, sh, phase + n == tick);
            if (!v.active)
                activeMask &= ~(1u << index);
            mixVoice (v, n, ramp + phase);
            if (v.index == scVoice)
                for (int i = 0; i < n; i += 4)
                {
                    const auto x = vld1q_f32 (buf + i);
                    vst1q_f32 (key + i, index < voiceCount ? x : vaddq_f32 (vld1q_f32 (key + i), x));
                }
        }
#ifdef FOUNDRY_NEON
        delay.process (dlyIn, mixL, mixR, revIn, n, dlyLevelRamp);
        reverb.process (revIn, mixL, mixR, n, revLevelRamp);
#else
        delay.process (dlyIn, mixL, mixR, revIn, n);
        reverb.process (revIn, mixL, mixR, n);
#endif
        master (left, right, n);
    }
    // One voice into one of them.
    FOUNDRY_HOT_MEMBER (63, void, mixOne, (const Voice& v, int bus, int n, const float* ramp), (v, bus, n, ramp))
    {
        float* const to = bus == 0 ? mixL : bus == 1 ? mixR : bus == 2 ? revIn : dlyIn;
        const auto a = vld1q_dup_f32 (v.g0 + bus), rise = vsubq_f32 (vld1q_dup_f32 (v.g1 + bus), a);
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (to + i, vmlaq_f32 (vld1q_f32 (to + i), vld1q_f32 (buf + i), vmlaq_f32 (a, rise, vld1q_f32 (ramp + i))));
    }
    // One voice into the four buses, each gain ramped across the tick or held. A bus it sends nothing to is left alone,
    // to the sign of a zero in it.
    FOUNDRY_HOT_MEMBER (36, void, mixVoice, (const Voice& v, int n, const float* ramp), (v, n, ramp))
    {
        const auto from = vld1q_f32 (v.g0), to = vld1q_f32 (v.g1);
        // A byte for each gain: whether it is more than a zero at either end of the tick, then whether it moves.
        const auto a0 = vreinterpretq_u32_f32 (from), a1 = vreinterpretq_u32_f32 (to), differ = veorq_u32 (a0, a1);
        const auto heard = vtstq_u32 (vshlq_n_u32 (vorrq_u32 (a0, a1), 1), vdupq_n_u32 (0xff000000u)), moves = vtstq_u32 (differ, differ);
        const uint64_t flags = vget_lane_u64 (vreinterpret_u64_u8 (vmovn_u16 (vcombine_u16 (vmovn_u32 (heard), vmovn_u32 (moves)))), 0);
        const uint32_t used = (uint32_t) flags & 0x01010101u;
        const bool moving = flags >> 32, sides = (used & 0x0101u) == 0x0101u, sends = used >= 0x01010000u;
        if (!sides || (!sends && used > 0x0101u))
        {
            const uint32_t rest = sides ? used & 0x01010000u : used;
            for (int bus = 0; bus < 4; ++bus)
                if (rest >> 8 * bus & 1u)
                    mixOne (v, bus, n, ramp);
            if (!sides)
                return;
        }
        const auto rise = vsubq_f32 (to, from);
        const auto a = vget_low_f32 (from), b = vget_high_f32 (from), da = vget_low_f32 (rise), db = vget_high_f32 (rise);
        auto add = [] (float* bus, float32x4_t x, float32x4_t gain) { vst1q_f32 (bus, vmlaq_f32 (vld1q_f32 (bus), x, gain)); };
        if (moving)
            for (int i = 0; i < n; i += 4)
            {
                const auto x = vld1q_f32 (buf + i), at = vld1q_f32 (ramp + i);
                add (mixL + i, x, vmlaq_lane_f32 (vdupq_lane_f32 (a, 0), at, da, 0));
                add (mixR + i, x, vmlaq_lane_f32 (vdupq_lane_f32 (a, 1), at, da, 1));
                if (sends)
                {
                    add (revIn + i, x, vmlaq_lane_f32 (vdupq_lane_f32 (b, 0), at, db, 0));
                    add (dlyIn + i, x, vmlaq_lane_f32 (vdupq_lane_f32 (b, 1), at, db, 1));
                }
            }
        else
            for (int i = 0; i < n; i += 4)
            {
                const auto x = vld1q_f32 (buf + i);
                vst1q_f32 (mixL + i, vmlaq_lane_f32 (vld1q_f32 (mixL + i), x, a, 0));
                vst1q_f32 (mixR + i, vmlaq_lane_f32 (vld1q_f32 (mixR + i), x, a, 1));
                if (sends)
                {
                    vst1q_f32 (revIn + i, vmlaq_lane_f32 (vld1q_f32 (revIn + i), x, b, 0));
                    vst1q_f32 (dlyIn + i, vmlaq_lane_f32 (vld1q_f32 (dlyIn + i), x, b, 1));
                }
            }
    }
    // The master section, a stage at a time.
    FOUNDRY_HOT_MEMBER (37, void, master, (float* left, float* right, int n), (left, right, n))
    {
        if (compOn)
            compress (n);
        else
            compEnv = 0.0f;
        if (switchLeft)
            crossFilter (n);
        else if (afxMode)
            (afxMode == 1 ? fast::filterPairLow : fast::filterPairHigh) (afx[0], afx[1], mixL, mixR, n);
        if (afxDrive > 0.0f)
        {
            fast::drive (mixL, n, afxDrive, afxNorm);
            fast::drive (mixR, n, afxDrive, afxNorm);
        }
        alignas (16) float level[tick];
        const bool gliding = gainFrames > 0;
        // The final vector may extend past n. Pad that vector without
        // advancing the gain ramp beyond the samples the host requested.
        if (gliding && (n & 3))
            vst1q_f32 (level + (n & ~3), vdupq_n_f32 (0.0f));
        for (int i = 0; gliding && i < n; ++i)
        {
            if (gainFrames > 0)
                gain = --gainFrames ? gain + gainStep : volume;
            level[i] = gain;
        }
        auto finish = [&] (float* mix, float* out) {
            for (int i = 0; i < n; i += 4)
            {
                auto x = vld1q_f32 (mix + i);
                x = gliding ? vmulq_f32 (x, vld1q_f32 (level + i)) : vmulq_n_f32 (x, gain);
                if (clip == 1)
                {
                    // Unity up to 0.7: the knee only where something is over it.
                    const auto size = vabsq_f32 (x);
                    const auto over = vcgtq_s32 (phaseBits (size), phaseBits (vdupq_n_f32 (0.7f)));
                    const auto any = vreinterpret_u32_u16 (vmovn_u32 (over));
                    const auto either = vpmax_u32 (any, any);
                    if (vget_lane_u32 (either, 0))
                    {
                        const auto knee = vmulq_n_f32 (vsubq_f32 (size, vdupq_n_f32 (0.7f)), 1.0f / 0.3f);
                        const auto y = vmlaq_n_f32 (vdupq_n_f32 (0.7f), fast::tanh4 (knee), 0.3f);
                        x = vbslq_f32 (over, vbslq_f32 (vdupq_n_u32 (0x80000000u), x, y), x);
                    }
                }
                else if (clip == 2)
                    x = vminq_f32 (vmaxq_f32 (x, vdupq_n_f32 (-0.98f)), vdupq_n_f32 (0.98f));
                if (i + 4 <= n)
                    vst1q_f32 (out + i, x);
                else
                {
                    vst1q_f32 (mix + i, x);
                    for (int j = i; j < n; ++j)
                        out[j] = mix[j];
                }
            }
        };
        finish (mixL, left);
        if (right)
            finish (mixR, right);
    }
    // The compressor: its follower a sample at a time, the gain it asks for four at a time.
    FOUNDRY_HOT_MEMBER (38, void, compress, (int n), (n))
    {
        alignas (16) float size[tick];
        for (int i = 0; i < n; i += 4)
            vst1q_f32 (size + i, compKeyed ? vabsq_f32 (vld1q_f32 (key + i))
                                           : vmaxq_f32 (vabsq_f32 (vld1q_f32 (mixL + i)), vabsq_f32 (vld1q_f32 (mixR + i))));
        float env = compEnv;
        const float up = compAtk, down = compRel;
        for (int i = 0; i < n; ++i)
        {
            const float rise = size[i] - env;
            env += rise * (size[i] > env ? up : down);
            size[i] = env;
        }
        compEnv = env;
        for (int i = 0; i < n; i += 4)
        {
            // log2Fast, the gain, exp2Fast.
            const auto one = vdupq_n_f32 (1.0f);
            const auto bits = vreinterpretq_u32_f32 (vaddq_f32 (vld1q_f32 (size + i), vdupq_n_f32 (1e-9f)));
            const auto e = vcvtq_f32_s32 (vsubq_s32 (vreinterpretq_s32_u32 (vshrq_n_u32 (bits, 23)), vdupq_n_s32 (127)));
            const auto m = vsubq_f32 (vreinterpretq_f32_u32 (vorrq_u32 (vandq_u32 (bits, vdupq_n_u32 (0x7fffff)), vdupq_n_u32 (0x3f800000))), one);
            const auto db = vmulq_n_f32 (vmlaq_f32 (e, m, vmlsq_n_f32 (vdupq_n_f32 (1.3465f), m, 0.3465f)), 6.0206f);
            const auto reduce = vmulq_n_f32 (vmaxq_f32 (vsubq_f32 (db, vdupq_n_f32 (compThr)), vdupq_n_f32 (0.0f)), compSlope);
            const auto x = vmulq_n_f32 (vsubq_f32 (vdupq_n_f32 (compMakeup), reduce), 0.16609640f);
            const auto bias = vbslq_f32 (vdupq_n_u32 (0x80000000u), x, vdupq_n_f32 (0x1p23f));
            const auto whole = vsubq_f32 (vaddq_f32 (x, bias), bias), f = vsubq_f32 (x, whole);
            auto p = vmlaq_n_f32 (vdupq_n_f32 (0.00961813f), f, 0.00133336f);
            p = vmlaq_f32 (vdupq_n_f32 (0.05550411f), f, p);
            p = vmlaq_f32 (vdupq_n_f32 (0.24022651f), f, p);
            p = vmlaq_f32 (vdupq_n_f32 (0.69314718f), f, p);
            p = vmlaq_f32 (one, f, p);
            const auto g = vmulq_f32 (p, vreinterpretq_f32_s32 (vshlq_n_s32 (vaddq_s32 (vcvtq_s32_f32 (whole), vdupq_n_s32 (127)), 23)));
            const auto k = vsubq_f32 (vmlaq_n_f32 (one, g, compMix), vdupq_n_f32 (compMix));
            vst1q_f32 (mixL + i, vmulq_f32 (vld1q_f32 (mixL + i), k));
            vst1q_f32 (mixR + i, vmulq_f32 (vld1q_f32 (mixR + i), k));
        }
    }
    // The filter on its way from one setting to another: both paths, a sample at a time.
    [[gnu::noinline]] void crossFilter (int n)
    {
        auto filter = [] (Svf& svf, int mode, float x) {
            if (mode == 0) return x;
            float low, band;
            svf.run (x, low, band);
            return mode == 1 ? low : x - svf.k * band - low;
        };
        for (int i = 0; i < n; ++i)
        {
            float l = mixL[i], r = mixR[i];
            if (switchLeft)
            {
                const float oldL = filter (previousFilter[0], previousMode, l);
                const float oldR = filter (previousFilter[1], previousMode, r);
                const float blend = (float) --switchLeft * switchScale;
                l = filter (afx[0], afxMode, l);
                r = filter (afx[1], afxMode, r);
                l += blend * (oldL - l);
                r += blend * (oldR - r);
                if (!switchLeft && pendingFilter)
                    changeFilter();
            }
            else
            {
                l = filter (afx[0], afxMode, l);
                r = filter (afx[1], afxMode, r);
            }
            mixL[i] = l, mixR[i] = r;
        }
    }
#endif

    FOUNDRY_PLACE (72) void chunk (float* left, float* right, int n, int phase)
    {
        static constexpr float ramp[tick] = { 1 / 16.f, 2 / 16.f, 3 / 16.f, 4 / 16.f, 5 / 16.f, 6 / 16.f, 7 / 16.f, 8 / 16.f,
                                              9 / 16.f, 10 / 16.f, 11 / 16.f, 12 / 16.f, 13 / 16.f, 14 / 16.f, 15 / 16.f, 1.f };
        if (tickIdle)
        {
#ifdef FOUNDRY_NEON
            if (n == tick)
            {
                const auto z = vdupq_n_f32 (0.0f);
                for (int i = 0; i < tick; i += 4)
                    vst1q_f32 (key + i, z);
            }
            else
#endif
                std::memset (key, 0, sizeof (float) * (size_t) n);
            gain = volume;
            gainFrames = 0;
            std::memset (left, 0, sizeof (float) * (size_t) n);
            if (right)
                std::memset (right, 0, sizeof (float) * (size_t) n);
            return;
        }
#ifdef FOUNDRY_NEON
        if (n == tick)
        {
            static_assert (tick % 4 == 0);
            const auto z = vdupq_n_f32 (0.0f);
            for (int i = 0; i < tick; i += 4)
            {
                vst1q_f32 (mixL + i, z);
                vst1q_f32 (mixR + i, z);
                vst1q_f32 (revIn + i, z);
                vst1q_f32 (dlyIn + i, z);
                vst1q_f32 (key + i, z);
            }
        }
        else
#endif
            for (int i = 0; i < n; ++i)
                mixL[i] = mixR[i] = revIn[i] = dlyIn[i] = key[i] = 0.0f;
#ifdef FOUNDRY_NEON
        const bool single = n == 1 && sh.neon;
        auto frame = vdupq_n_f32 (0.0f);
#endif
        const bool tickEnd = phase + n == tick;
        for (unsigned mask = activeMask; mask; mask &= mask - 1)
        {
            const int index = firstVoice (mask);
            Voice& v = voices[index];
            v.render (buf, n, sh, tickEnd);
            if (!v.active)
                activeMask &= ~(1u << index);
            // Each gain ramped across the tick, held, or nothing at all (most voices' sends): the same sums, the
            // work only where there is some.
            auto add = [&] (float* to, float a, float b) {
#ifdef FOUNDRY_NEON
                if (a == b && a == 0.0f)
                    return;
                mixBus (to, buf, n, ramp + phase, a, b);
#else
#ifdef FOUNDRY_MPC
                // The common full control period starts at phase zero. Give
                // the compiler a fixed span for the four stereo/send buses.
                if (n == tick)
                {
                    if (a != b)
                        for (int i = 0; i < tick; ++i)
                            to[i] += buf[i] * (a + (b - a) * ramp[i]);
                    else if (a != 0.0f)
                        for (int i = 0; i < tick; ++i)
                            to[i] += buf[i] * a;
                    return;
                }
#endif
                if (a == b)
                {
                    if (a != 0.0f)
                        for (int i = 0; i < n; ++i)
                            to[i] += buf[i] * a;
                    return;
                }
                for (int i = 0; i < n; ++i)
                    to[i] += buf[i] * (a + (b - a) * ramp[phase + i]);
#endif
            };
#ifdef FOUNDRY_NEON
            // A one-frame slice has no adjacent samples. Use the four
            // lanes for independent buses, retaining voice order.
            if (single)
            {
                const auto a = vld1q_f32 (v.g0), b = vld1q_f32 (v.g1);
                const auto gain = vmlaq_n_f32 (a, vsubq_f32 (b, a), ramp[phase]);
                frame = vmlaq_n_f32 (frame, gain, buf[0]);
            }
            else
#endif
            {
                {
                    add (mixL, v.g0[0], v.g1[0]);
                    add (mixR, v.g0[1], v.g1[1]);
                }
                add (revIn, v.g0[2], v.g1[2]);
                add (dlyIn, v.g0[3], v.g1[3]);
            }

            if (v.index == scVoice)
                for (int i = 0; i < n; ++i)
#ifdef FOUNDRY_WAVES
                    key[i] = index < voiceCount ? buf[i] : key[i] + buf[i];
#else
                    key[i] = buf[i];
#endif
        }
#ifdef FOUNDRY_NEON
        if (single)
        {
            mixL[0] = vgetq_lane_f32 (frame, 0);
            mixR[0] = vgetq_lane_f32 (frame, 1);
            revIn[0] = vgetq_lane_f32 (frame, 2);
            dlyIn[0] = vgetq_lane_f32 (frame, 3);
        }
#endif
#ifdef FOUNDRY_NEON
        delay.process (dlyIn, mixL, mixR, revIn, n, dlyLevelRamp);
        reverb.process (revIn, mixL, mixR, n, revLevelRamp);
#else
        delay.process (dlyIn, mixL, mixR, revIn, n);
        reverb.process (revIn, mixL, mixR, n);
#endif
#if defined(FOUNDRY_NEON) || defined(FOUNDRY_MPC)
        // With only soft clipping left, test the chain once per span.
        if (!compOn && !switchLeft && !afxMode && !afxDrive && !gainFrames && clip == 1)
        {
            compEnv = 0.0f;
            for (int i = 0; i < n; ++i)
            {
                left[i] = softClip (mixL[i] * gain);
                if (right)
                    right[i] = softClip (mixR[i] * gain);
            }
            return;
        }
#endif
        auto filter = [] (Svf& svf, int mode, float x) {
            if (mode == 0) return x;
            float low, band;
            svf.run (x, low, band);
            return mode == 1 ? low : x - svf.k * band - low;
        };
        for (int i = 0; i < n; ++i)
        {
            float l = mixL[i], r = mixR[i];
            if (compOn)
            {
                const float peak = compKeyed ? std::fabs (key[i]) : std::max (std::fabs (l), std::fabs (r));
                compEnv += (peak - compEnv) * (peak > compEnv ? compAtk : compRel);
                const float db = 6.0206f * log2Fast (compEnv + 1e-9f);
                const float over = db - compThr;
                const float reduce = over > 0.0f ? over * compSlope : 0.0f;
                const float g = exp2Fast ((compMakeup - reduce) * 0.16609640f, sh.neon);
                const float k = compMix * g + 1.0f - compMix;
                l *= k, r *= k;
            }
            else
                compEnv = 0.0f;
            if (switchLeft)
            {
                const float oldL = filter (previousFilter[0], previousMode, l);
                const float oldR = filter (previousFilter[1], previousMode, r);
                const float blend = (float) --switchLeft * switchScale;
                l = filter (afx[0], afxMode, l);
                r = filter (afx[1], afxMode, r);
                l += blend * (oldL - l);
                r += blend * (oldR - r);
                if (!switchLeft && pendingFilter)
                    changeFilter();
            }
            else if (afxMode)
            {
                l = filter (afx[0], afxMode, l);
                r = filter (afx[1], afxMode, r);
            }
            if (afxDrive > 0.0f)
                l = tanhFast (l * afxDrive) * afxNorm, r = tanhFast (r * afxDrive) * afxNorm;
            if (gainFrames > 0)
                gain = --gainFrames ? gain + gainStep : volume;
            l *= gain, r *= gain;
            if (clip == 1)
                l = softClip (l), r = softClip (r);
            else if (clip == 2)
                l = clampf (l, -0.98f, 0.98f), r = clampf (r, -0.98f, 0.98f);
            left[i] = l;
            if (right)
                right[i] = r;
        }
    }
    // Unity up to 0.7, then a tanh knee to 1.
    static float softClip (float x)
    {
        const float a = std::fabs (x);
        if (a <= 0.7f)
            return x;
        const float y = 0.7f + 0.3f * tanhFast ((a - 0.7f) * (1.0f / 0.3f));
        return x < 0.0f ? -y : y;
    }

    // At a tick's start: nothing will sound in it unless a hit comes. Then the master chain's last traces are
    // cleared, so skipping the tick and rendering it would come out the same.
    bool quietNow()
    {
        if (activeMask)
            return false;
        if (switchLeft || !reverb.asleep || !delay.asleep || compEnv > 1e-9f)
            return false;
        for (const auto& f : afx)
            if (std::fabs (f.ic1) + std::fabs (f.ic2) > 1e-9f)
                return false;
        compEnv = 0.0f;
        afx[0].clear(), afx[1].clear();
        return true;
    }

    bool idle() const
    {
        if (activeMask)
            return false;
        return nextDue == INT64_MAX && reverb.asleep && delay.asleep;
    }
};
} // namespace foundry
