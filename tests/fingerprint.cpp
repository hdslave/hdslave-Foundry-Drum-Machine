// The sound's fingerprint: renders fixed scenarios through the CLAP entry, as a host plays them, and prints a 64-bit
// hash of every output sample's bits (the mix and the SC Key port) for each. tests/fingerprint.txt holds the hashes
// the current sound gives, and `make test` fails if one changes: work meant to keep the sound (a speed-up, a
// clean-up) must leave them all as they are. A change meant to change the sound updates the file with
// `make fingerprint-update`.
//   fingerprint PLUGIN.clap [EXPECTED.txt | --audio | --sp16-neon | --sp16-patches [EXPECTED.txt]]
// Hashes hold for this toolchain and these flags (Melodee's build image, -O3 -mcpu=cortex-a55 -ffp-contract=fast):
// another compiler may round differently.
#include <clap/clap.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#include <cstdlib>
#include <functional>
#include <map>
#include <random>
#include <string>
#include <vector>

namespace
{
const clap_plugin_factory* factory = nullptr;
const clap_host host { CLAP_VERSION, nullptr, "fingerprint", "", "", "1", [] (const clap_host*, const char*) -> const void* { return nullptr; },
                       [] (const clap_host*) {}, [] (const clap_host*) {}, [] (const clap_host*) {} };

struct Event
{
    uint64_t frame;
    enum { param, noteOn, choke, position, midi } kind;
    std::string name; // the parameter's
    double value;     // its value, or the note's key
    double velocity = 0.8;
    int32_t id = -1;
};

struct Scenario
{
    std::string name;
    std::string preset;                                 // a factory preset loaded first ("" none)
    std::vector<std::pair<std::string, double>> values; // then these
    std::vector<Event> events;
    double rate = 48000.0, seconds = 6.0, bpm = 120.0;
    uint32_t block = 128;
    // The transport for the block starting at frame `at`: {playing, beats}. Default: playing from the top.
    std::function<std::pair<bool, double> (uint64_t, double, double)> transport;
};

uint64_t fnv (uint64_t h, const void* data, size_t n)
{
    const auto* p = static_cast<const uint8_t*> (data);
    for (size_t i = 0; i < n; ++i)
        h = (h ^ p[i]) * 0x100000001b3ull;
    return h;
}

#include "fingerprint_scenarios.h"
#if defined(__arm__)
#include "sp16_patches.h"
#endif

uint64_t render (const Scenario& s, std::vector<float>* mix = nullptr, bool reset = false)
{
    const auto* d = factory->get_plugin_descriptor (factory, 0);
    const clap_plugin* plugin = factory->create_plugin (factory, &host, d->id);
    plugin->init (plugin);
    const auto* params = static_cast<const clap_plugin_params*> (plugin->get_extension (plugin, CLAP_EXT_PARAMS));
    std::map<std::string, clap_id> ids;
    for (uint32_t i = 0; i < params->count (plugin); ++i)
    {
        clap_param_info info {};
        params->get_info (plugin, i, &info);
        ids[info.name] = info.id;
    }
    if (! s.preset.empty())
    {
        const auto* presets = static_cast<const clap_plugin_preset_load*> (plugin->get_extension (plugin, CLAP_EXT_PRESET_LOAD));
        if (presets == nullptr || ! presets->from_location (plugin, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, s.preset.c_str()))
        {
            std::fprintf (stderr, "no preset %s\n", s.preset.c_str());
            std::abort();
        }
    }
    if (!plugin->activate (plugin, s.rate, 1, 4096) || !plugin->start_processing (plugin)) std::abort();

    struct In
    {
        std::vector<clap_event_param_value> params;
        std::vector<clap_event_note> notes;
        std::vector<clap_event_transport> positions;
        std::vector<clap_event_midi> messages;
        std::vector<const clap_event_header*> order;
        clap_input_events events { this, [] (const clap_input_events* e) { return (uint32_t) static_cast<const In*> (e->ctx)->order.size(); },
                                   [] (const clap_input_events* e, uint32_t i) { return static_cast<const In*> (e->ctx)->order[i]; } };
    };
    clap_output_events out { nullptr, [] (const clap_output_events*, const clap_event_header*) { return true; } };
    auto value = [&] (uint32_t time, const std::string& name, double v) {
        clap_event_param_value e {};
        e.header = { sizeof (e), time, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_PARAM_VALUE, 0 };
        e.param_id = ids.count (name) ? ids[name] : CLAP_INVALID_ID;
        if (!ids.count (name))
        {
            std::fprintf (stderr, "no parameter %s\n", name.c_str());
            std::abort();
        }
        e.note_id = e.port_index = e.channel = e.key = -1;
        e.value = v;
        return e;
    };

    const uint64_t frames = (uint64_t) (s.seconds * s.rate);
    // Leave a guard after each channel, including a short last block.
    std::vector<float> left (s.block + 3), right (s.block + 3), keyL (s.block + 3), keyR (s.block + 3);
    // Dense automation can have several events per frame. Walk the timeline
    // once, preserving source order at a tie and the type order below.
    std::vector<const Event*> timeline;
    timeline.reserve (s.events.size());
    for (const auto& e : s.events) timeline.push_back (&e);
    std::stable_sort (timeline.begin(), timeline.end(), [] (const Event* a, const Event* b) { return a->frame < b->frame; });
    auto next = timeline.begin();
    uint64_t hash = 0xcbf29ce484222325ull;
    for (uint64_t at = 0; at < frames; at += s.block)
    {
        const uint32_t n = (uint32_t) std::min<uint64_t> (s.block, frames - at);
        In in;
        if (at == 0)
            for (auto& [name, v] : s.values)
                in.params.push_back (value (0, name, v));
        while (next != timeline.end() && (*next)->frame < at + n)
        {
            const Event& e = **next++;
            const uint32_t t = (uint32_t) (e.frame - at);
            if (e.kind == Event::param)
                in.params.push_back (value (t, e.name, e.value));
            else if (e.kind == Event::position)
            {
                clap_event_transport pos {};
                pos.header = { sizeof pos, t, 0, CLAP_EVENT_TRANSPORT, 0 };
                pos.flags = CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_IS_PLAYING;
                pos.song_pos_beats = (clap_beattime) (e.value * CLAP_BEATTIME_FACTOR);
                in.positions.push_back (pos);
            }
            else if (e.kind == Event::midi)
            {
                clap_event_midi m {};
                m.header = { sizeof m, t, 0, CLAP_EVENT_MIDI, 0 };
                m.data[0] = (uint8_t) e.id;
                m.data[1] = (uint8_t) e.value;
                m.data[2] = (uint8_t) e.velocity;
                in.messages.push_back (m);
            }
            else
            {
                clap_event_note note {};
                note.header = { sizeof (note), t, CLAP_CORE_EVENT_SPACE_ID, (uint16_t) (e.kind == Event::noteOn ? CLAP_EVENT_NOTE_ON : CLAP_EVENT_NOTE_CHOKE), 0 };
                note.note_id = e.id, note.port_index = 0, note.channel = 0, note.key = (int16_t) e.value, note.velocity = e.velocity;
                in.notes.push_back (note);
            }
        }
        for (auto& p : in.params)
            in.order.push_back (&p.header);
        for (auto& p : in.positions) in.order.push_back (&p.header);
        for (auto& p : in.messages) in.order.push_back (&p.header);
        for (auto& p : in.notes)
            in.order.push_back (&p.header);
        std::stable_sort (in.order.begin(), in.order.end(), [] (const clap_event_header* a, const clap_event_header* b) { return a->time < b->time; });

        const auto [playing, beats] = s.transport ? s.transport (at, s.bpm, s.rate) : std::make_pair (true, (double) at * s.bpm / 60.0 / s.rate);
        clap_event_transport t {};
        t.header = { sizeof (t), 0, CLAP_CORE_EVENT_SPACE_ID, CLAP_EVENT_TRANSPORT, 0 };
        t.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_HAS_TIME_SIGNATURE | (playing ? CLAP_TRANSPORT_IS_PLAYING : 0);
        t.tempo = s.bpm;
        t.song_pos_beats = (clap_beattime) std::llround (beats * (double) CLAP_BEATTIME_FACTOR);
        t.tsig_num = 4, t.tsig_denom = 4;
        float* outs[2] = { left.data(), right.data() };
        float* keys[2] = { keyL.data(), keyR.data() };
        clap_audio_buffer buffers[2] {};
        buffers[0].data32 = outs, buffers[0].channel_count = 2;
        buffers[1].data32 = keys, buffers[1].channel_count = 2;
        clap_process p {};
        p.steady_time = (int64_t) at;
        p.frames_count = n;
        p.transport = &t;
        p.audio_outputs = buffers;
        p.audio_outputs_count = 2;
        p.in_events = &in.events;
        p.out_events = &out;
        constexpr float guard = 12345.0f;
        for (auto* channel : { outs[0], outs[1], keys[0], keys[1] })
            std::fill_n (channel + n, 3, guard);
        if (!at && reset)
        {
            if (plugin->process (plugin, &p) == CLAP_PROCESS_ERROR) std::abort();
            plugin->reset (plugin);
        }
        if (plugin->process (plugin, &p) == CLAP_PROCESS_ERROR) std::abort();
        for (auto* channel : { outs[0], outs[1], keys[0], keys[1] })
            for (unsigned i = n; i < n + 3; ++i)
                if (channel[i] != guard)
                {
                    std::fprintf (stderr, "Write past %u frames in %s at block starting %llu\n",
                                  n, s.name.c_str(), (unsigned long long) at);
                    std::abort();
                }
        // The hash stores the mono SC Key once. Both port channels must carry it.
        if (std::memcmp (keyL.data(), keyR.data(), n * sizeof (float)))
        {
            std::fprintf (stderr, "SC Key channels differ in %s at block starting %llu\n",
                          s.name.c_str(), (unsigned long long) at);
            std::abort();
        }
        for (uint32_t i = 0; i < n; ++i) // frame by frame: the hash does not depend on the block size
        {
            const float frame[3] = { left[i], right[i], keyL[i] };
            for (float v : frame) if (!std::isfinite (v)) std::abort();
            if (mix)
            {
                mix->push_back (left[i]);
                mix->push_back (right[i]);
            }
            hash = fnv (hash, frame, sizeof (frame));
        }
    }
    plugin->stop_processing (plugin);
    plugin->deactivate (plugin);
    plugin->destroy (plugin);
    return hash;
}
#include "audio_checks.h"

#if defined(__arm__)
// ARMv7 golden renders with DriftOS's audio FPSCR and independent ungrouped retriggers.
// Strike the same voices repeatedly, then change individual cache inputs.
// The cuts exercise both SIMD widths, the unaligned tails and one-frame calls.
int sp16NeonChecks()
{
    Scenario s {};
    s.rate = 44100.0;
    s.seconds = 0.35;
    s.values = { { "SD Model", 1 }, { "SD Freq Mod", 1 }, { "LT Model", 1 }, { "LT Detune", 0.65 },
                 { "LT LFO Target", 2 }, { "LT LFO Depth", 0.9 }, { "LT Reverb", 0.7 }, { "CH Reverb", 0.4 },
                 { "CH Flt Type", 1 }, { "CH Cutoff", 0.3 }, { "CH Flt Env", 0.65 }, { "Reverb Mod", 0 } };
    for (unsigned i = 0; i < 12; ++i)
    {
        const uint64_t at = 811 * i;
        auto change = [&] (const char* name, double value) { s.events.push_back ({ at, Event::param, name, value }); };
        if (i == 2) change ("CH Detune", 0.95);
        if (i == 3) change ("CH Decay", 0.9);
        if (i == 4) change ("CH Flt Decay", 0.05);
        if (i == 5) change ("CH Model", 2);
        if (i == 6) change ("CH XMod", 1);
        if (i == 7) change ("CH Model", 1);
        if (i == 8) change ("CH Model", 0);
        if (i == 9) change ("CH XMod", 0);
        if (i == 10) change ("Kit Decay", 0.6);
        change ("LT Pan", i % 2 ? 0.65 : -0.45);
        change ("Reverb Mod", i < 4 ? 0.0 : 0.9);
        for (int voice : { 2, 4, 7 })
            s.events.push_back ({ at, Event::noteOn, "", (double) padKey (voice), 1.0 });
    }
    // Interleave redundant writes with audible changes and a strike.
    for (unsigned i = 0; i < 64; ++i)
        s.events.push_back ({ 9984 + i, Event::param, "Kit Decay", 0.6 });
    s.events.push_back ({ 9991, Event::param, "Keys Voice", 5 });
    s.events.push_back ({ 9992, Event::param, "LT Tune", 24 });
    s.events.push_back ({ 9993, Event::noteOn, "", 127, 1.0 });

    int failures = 0;
    for (unsigned block : { 1, 2, 3, 4, 7, 15, 37, 64, 128 })
    {
        s.block = block;
        const uint64_t hash = render (s);
        if (hash != 0x8bf23b40f785366full)
        {
            std::fprintf (stderr, "SP-16 NEON: block %u produced %016llx\n", block, (unsigned long long) hash);
            ++failures;
        }
    }
    std::printf ("SP-16 NEON: 9 block sizes, %d changed\n", failures);
    const int beforeEdits = failures;

    // Reuse the hit setup, edit each range of circuit slots, and move
    // the mix between strikes. Include both an active and a parked LFO.
    Scenario edits {};
    edits.rate = 44100.0;
    edits.seconds = 0.4;
    edits.values = { { "LT Color", 0.8 }, { "LT LFO Target", 2 }, { "LT LFO Depth", 0 }, { "CY Model", 0 },
                     { "RS Model", 1 }, { "CH Model", 0 } };
    for (unsigned i = 0; i < 18; ++i)
    {
        const uint64_t at = 733 * i;
        auto change = [&] (const char* name, double value) { edits.events.push_back ({ at, Event::param, name, value }); };
        if (i == 2) change ("LT Color Tone", 0.05);
        if (i == 3) change ("LT Tone", -0.85);
        if (i == 3) change ("RS O3 Decay", 0.95);
        if (i == 4) change ("CH Detune", 0.9);
        if (i == 5) change ("CP Tail Tone", 0.1);
        if (i == 5) change ("CB Unison", 7);
        if (i == 6) change ("SD Snappy Decay", 0.05);
        if (i == 7) change ("BD Tone", 0.95);
        if (i == 7) change ("MA Attack", 0.85);
        if (i == 8) change ("LT LFO Depth", 0.7);
        if (i == 9) change ("CH Model", 1);
        if (i == 10) change ("CH Duck", 0.7);
        if (i == 10) change ("CH Tune", -7);
        if (i == 11) change ("Kit Decay", 0.65);
        if (i == 12) change ("LT Flt Type", 1);
        if (i == 12) change ("CH Tune", 12);
        if (i == 13) change ("LT LFO Depth", 0);
        if (i == 14) change ("LT Flt Type", 0);
        if (i == 15) change ("Kit Decay", -0.3);
        if (i == 16) change ("CL Tone", -0.9);
        for (int voice : { 0, 1, 2, 3, 4, 7, 9, 10, 11, 12, 13, 15 })
            edits.events.push_back ({ at, Event::noteOn, "", (double) padKey (voice), i % 2 ? 0.55 : 0.95 });
        edits.events.push_back ({ at + 135, Event::param, "LT Pan", i % 2 ? -0.7 : 0.15 });
        edits.events.push_back ({ at + 193, Event::param, "BD Level", i % 2 ? -12.0 : -3.0 });
    }
    for (unsigned block : { 7, 37, 64 })
    {
        edits.block = block;
        const uint64_t hash = render (edits);
        if (hash != 0x48aa4a9e5b075028ull)
        {
            std::fprintf (stderr, "SP-16 edits: block %u produced %016llx\n", block, (unsigned long long) hash);
            ++failures;
        }
    }
    std::printf ("SP-16 edits: 3 block sizes, %d changed\n", failures - beforeEdits);

    // At 44.1 kHz a 0.25 ms nudge places the kick on frame 11.
    // The new tuning at frame 8 must be audible there, but the one at
    // frame 12 waits for the next strike. Sample pan at the 16-frame tick.
    Scenario timing {};
    timing.rate = 44100.0;
    timing.seconds = 0.12;
    timing.values = { { "BD Nudge", 0.25 }, { "CH Model", 1 }, { "RD Model", 1 },
                      { "CH Detune", 0.15 }, { "RD Detune", 0.8 } };
    auto note = [&] (uint64_t at, int voice) {
        timing.events.push_back ({ at, Event::noteOn, "", (double) padKey (voice), 0.85 });
    };
    auto edit = [&] (uint64_t at, const char* name, double value) {
        timing.events.push_back ({ at, Event::param, name, value });
    };
    note (0, 0);
    edit (4, "BD Level", -5);
    edit (8, "BD Tune", 11);
    edit (12, "BD Tune", -7);
    edit (15, "BD Pan", -0.85);
    edit (17, "BD Pan", 0.75);
    edit (33, "SD Tune", 9);
    note (36, 2);
    edit (37, "SD Tune", -5);
    edit (40, "Volume", -8);
    note (47, 7);
    note (47, 10);
    for (unsigned i = 0; i < 96; ++i)
        edit (192 + i, "SD Pan", (int (i % 19) - 9) * 0.1);
    edit (729, "CH Detune", 0.8);
    edit (731, "CH Decay", 0.9);
    note (732, 7);
    note (732, 10);
    note (971, 0);
    edit (977, "BD Tone", 0.8);
    edit (985, "BD Tone", 0.2);
    const int beforeTiming = failures;
    for (unsigned block : { 1, 7, 16, 37, 64, 128 })
    {
        timing.block = block;
        const uint64_t hash = render (timing);
        if (hash != 0x964e7af27f6f16c7ull)
        {
            std::fprintf (stderr, "SP-16 timing: block %u produced %016llx\n", block, (unsigned long long) hash);
            ++failures;
        }
    }
    std::printf ("SP-16 timing: 6 block sizes, %d changed\n", failures - beforeTiming);

    // The first block is replayed after
    // reset. Reassign layers between hits, including a self-link, and
    // wake a choked layer while its old tail is still fading.
    Scenario layers {};
    layers.rate = 44100.0;
    layers.seconds = 0.42;
    layers.values = { { "CH Link", 1 }, { "LT Link", 1 }, { "LT Model", 1 },
                      { "CH Model", 1 }, { "CH XMod", 1 }, { "CH Tune", 24 },
                      { "CH Nudge", 0.65 }, { "LT Pan", -0.75 } };
    auto layerHit = [&] (unsigned frame, int voice, int id) {
        layers.events.push_back ({ frame, Event::noteOn, "", (double) padKey (voice), 0.9, id });
    };
    auto layerEdit = [&] (unsigned frame, const char* name, double value) {
        layers.events.push_back ({ frame, Event::param, name, value });
    };
    layerHit (0, 0, 1);
    layerHit (193, 0, 2);
    layerEdit (220, "CH Link", 3);
    layerEdit (221, "LT Link", 5);
    layerHit (233, 0, 3);
    layerHit (267, 2, 4);
    layers.events.push_back ({ 309, Event::choke, "", (double) padKey (2), 0, 4 });
    layerEdit (319, "LT Link", 3);
    layerEdit (320, "LT Pan", 0.45);
    layerHit (321, 2, 5);
    layerEdit (329, "LT Detune", 0.83);
    layerHit (330, 2, 6);
    layerEdit (480, "CH XMod", 0);
    layerEdit (481, "CH Model", 2);
    layerHit (485, 2, 7);
    layerEdit (619, "CH Link", 0);
    layerEdit (620, "LT Link", 0);
    layerHit (631, 2, 8);
    layers.events.push_back ({ 709, Event::choke, "", -1.0, 0, -1 });
    layerEdit (9000, "LT Link", 1);
    layerHit (9001, 0, 9);
    const int beforeLayers = failures;
    for (unsigned block : { 1, 7, 16, 37, 64, 128 })
    {
        layers.block = block;
        const uint64_t hash = render (layers, nullptr, true);
        if (hash != 0x48dd80cdb2b10dd1ull)
        {
            std::fprintf (stderr, "SP-16 layers: block %u produced %016llx\n", block, (unsigned long long) hash);
            ++failures;
        }
    }
    std::printf ("SP-16 layers: 6 block sizes, %d changed\n", failures - beforeLayers);

    // Leave and re-enter the plain hit path,
    // including a stopped probability draw, live choke edits and duck ramps.
    Scenario hits {};
    hits.rate = 44100;
    hits.seconds = .35;
    hits.preset = "techno-909";
    hits.transport = [] (uint64_t, double, double) { return std::make_pair (false, 0.0); };
    auto strike = [&] (unsigned t, int v) {
        hits.events.push_back ({ t, Event::noteOn, "", (double) padKey (v), .84 });
    };
    auto hitEdit = [&] (unsigned t, const char* name, double x) {
        hits.events.push_back ({ t, Event::param, name, x });
    };
    strike (0, 0); strike (0, 8);
    hitEdit (110, "CH Choke", 0); strike (111, 7);
    hitEdit (192, "CH Choke", 1); strike (193, 7);
    hitEdit (240, "BD Prob", 0); strike (241, 0);
    hitEdit (300, "BD Prob", 1); hitEdit (301, "BD Nudge", 1.5); strike (302, 0);
    hitEdit (345, "BD Nudge", 0); strike (346, 0);
    hitEdit (400, "BD Flam", 3); strike (401, 0);
    hitEdit (420, "BD Flam", 0); hitEdit (421, "CH Pan", .67); strike (422, 7);
    hitEdit (640, "CH Duck", 0); strike (656, 7);
    hitEdit (704, "CH LFO Target", 3); hitEdit (705, "CH LFO Depth", .7);
    hitEdit (706, "CH Flt Type", 1); strike (707, 7);
    hitEdit (805, "BD Prob", .53);
    for (unsigned i = 0; i < 12; ++i)
        strike (810 + 731 * i, 0);
    const int beforeHits = failures;
    for (unsigned block : { 1, 2, 7, 16, 37, 64, 128 })
    {
        hits.block = block;
        const uint64_t hash = render (hits);
        if (hash != 0x5b5b8864831fa94dull)
        {
            std::fprintf (stderr, "SP-16 scheduling: block %u produced %016llx\n", block, (unsigned long long) hash);
            ++failures;
        }
    }
    std::printf ("SP-16 scheduling: 7 block sizes, %d changed\n", failures - beforeHits);

    // Two full strikes 12 samples apart
    // after 128 silent blocks. Include the return after the pre-delay.
    Scenario cold {};
    cold.rate = 44100;
    cold.seconds = (193 * 64 + 0.125) / cold.rate;
    cold.preset = "techno-909";
    cold.values = { { "OH Choke", 0 } };
    for (unsigned at : { 8192u, 8204u })
        for (int key = 36; key < 52; ++key)
            cold.events.push_back ({ at, Event::noteOn, "", (double) key, 1.0 });

    const int beforeCold = failures;
    auto checkCold = [&] (const char* name, uint64_t expected) {
        for (unsigned block : { 1, 7, 37, 64, 128 })
        {
            cold.block = block;
            const uint64_t hash = render (cold, nullptr, block == 37);
            if (hash != expected)
            {
                std::fprintf (stderr, "SP-16 %s: block %u produced %016llx\n", name, block, (unsigned long long) hash);
                ++failures;
            }
        }
    };
    checkCold ("cold hit", 0x2bf16ef4ff98bbdaull);

    // Change a circuit before its first hit, let the smallest rings wrap
    // and then shorten the pre-delay while it still holds the attack.
    cold.values.push_back ({ "Reverb Pre-Delay", 200 });
    cold.events.push_back ({ 8189, Event::param, "CH Model", 0 });
    cold.events.push_back ({ 8191, Event::param, "CH Decay", .82 });
    cold.events.push_back ({ 8257, Event::param, "Reverb Mod", 1 });
    cold.events.push_back ({ 9893, Event::param, "Reverb Pre-Delay", 38 });
    cold.events.push_back ({ 9911, Event::param, "Reverb Pre-Delay", 0 });
    checkCold ("cold edits", 0xb40e0e7d09d00119ull);
    std::printf ("SP-16 cold hits: 5 block sizes, %d changed\n", failures - beforeCold);

    // A moving kit control is heard by the next strike, including one queued
    // by a nudge. Keep the pitch LFO and filter envelope moving between hits.
    Scenario motion {};
    motion.rate = 44100;
    motion.seconds = 0.08;
    motion.preset = "techno-909";
    motion.values = { { "SD Duck", 0 }, { "SD Flt Type", 1 }, { "SD Cutoff", .3 }, { "SD Flt Env", .7 }, { "SD Flt Decay", .2 },
                      { "SD LFO Target", 1 }, { "SD LFO Depth", .8 }, { "SD LFO Rate", 7 }, { "BD Nudge", 1 } };
    for (unsigned i = 0; i < 192; ++i)
    {
        motion.events.push_back ({ i, Event::param, "Kit Tune", double (i % 12) - 6 });
        motion.events.push_back ({ i, Event::param, "Kit Decay", (i % 19) / 10. - .9 });
        if (i == 7 || i == 42 || i == 109)
            motion.events.push_back ({ i, Event::param, "Volume", i == 42 ? 4. : -6. });
        if (i == 0 || i == 17 || i == 66 || i == 127)
            for (int drum : { 0, 2, 7, 9 })
                motion.events.push_back ({ i, Event::noteOn, "", double (padKey (drum)), .9 });
    }
    motion.events.push_back ({ 257, Event::param, "SD Cutoff", .5 });
    motion.events.push_back ({ 381, Event::param, "SD Duck", .2 });
    motion.events.push_back ({ 513, Event::param, "SD Flt Type", 2 });
    motion.events.push_back ({ 620, Event::param, "SD Duck", 0 });
    motion.events.push_back ({ 1101, Event::param, "SD Flt Type", 0 });
    const int beforeMotion = failures;
    for (unsigned block : { 1, 3, 5, 7, 11, 15, 16, 37, 64, 128 })
    {
        motion.block = block;
        const uint64_t hash = render (motion);
        if (hash != 0x10c8f78df4708b05ull)
        {
            std::fprintf (stderr, "SP-16 kit motion: block %u produced %016llx\n", block, (unsigned long long) hash);
            ++failures;
        }
    }
    std::printf ("SP-16 kit motion: 10 block sizes, %d changed\n", failures - beforeMotion);
    return failures;
}
#endif
} // namespace

int main (int argc, char** argv)
{
    if (argc < 2)
    {
        std::printf ("usage: fingerprint PLUGIN.clap [EXPECTED.txt | --audio | --sp16-neon]\n");
        return 2;
    }
#if defined(_WIN32)
    HMODULE lib = LoadLibraryA (argv[1]);
    const auto* entry = lib ? reinterpret_cast<const clap_plugin_entry*> (GetProcAddress (lib, "clap_entry")) : nullptr;
#else
    void* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    const auto* entry = lib ? static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry")) : nullptr;
#endif
    if (entry == nullptr || ! entry->init (argv[1]))
    {
        std::printf ("cannot load %s\n", argv[1]);
        return 1;
    }
    factory = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    const bool audio = argc == 3 && std::strcmp (argv[2], "--audio") == 0;
#if defined(__arm__)
    const bool neon = argc == 3 && std::strcmp (argv[2], "--sp16-neon") == 0;
#else
    constexpr bool neon = false;
#endif
    if (audio || neon)
    {
#if defined(__arm__)
        // Match DriftOS's audio-thread flush-to-zero setting. Without this
        // the tom's click envelope can stay subnormal for the entire test.
        unsigned fpscr;
        asm volatile (".fpu neon\nvmrs %0, fpscr" : "=r"(fpscr));
        asm volatile ("vmsr fpscr, %0" :: "r"((fpscr & ~(3u << 22)) | (1u << 24)));
        const int failures = neon ? sp16NeonChecks() : audioChecks();
        asm volatile ("vmsr fpscr, %0" :: "r"(fpscr));
#else
        const int failures = audioChecks();
#endif
        entry->deinit();
        return failures ? 1 : 0;
    }
    std::map<std::string, std::string> expected;
#if defined(__arm__)
    const bool patches = argc > 2 && std::strcmp (argv[2], "--sp16-patches") == 0;
#else
    constexpr bool patches = false;
#endif
    const char* const expectedFile = argc > 2 + patches ? argv[2 + patches] : nullptr;
    if (expectedFile)
    {
        FILE* f = std::fopen (expectedFile, "r");
        char name[128], hash[32];
        while (f && std::fscanf (f, "%127s %31s", name, hash) == 2)
            expected[name] = hash;
        if (f)
            std::fclose (f);
    }
#if defined(__arm__)
    auto all = patches ? randomPatches() : scenarios();
    // FOUNDRY_SP16_FPSCR=driftos renders with DriftOS's audio FPSCR (flush-to-zero, round to
    // nearest), which turns the NEON paths on. `make sp16-neon-parity` compares the hashes with
    // a build without NEON. Host automation that repeats a value at every frame is added, on a
    // settled voice, a ducked voice (mix-only controls) and a drive-only voice.
    const char* fpscrMode = std::getenv ("FOUNDRY_SP16_FPSCR");
    const bool driftos = patches || (fpscrMode && !std::strcmp (fpscrMode, "driftos"));
    unsigned savedFpscr = 0;
    if (driftos)
    {
        asm volatile (".fpu neon\nvmrs %0, fpscr" : "=r"(savedFpscr));
        asm volatile ("vmsr fpscr, %0" :: "r"((savedFpscr & ~(3u << 22)) | (1u << 24)));
    }
    if (driftos && !patches)
    {
        // Exercise the wrapped phases at high pitch and across model changes,
        // with both effects running while their levels move independently.
        Scenario sweep {};
        sweep.rate = 44100.0;
        sweep.seconds = 0.45;
        sweep.preset = "techno-909";
        sweep.values = { { "OH Choke", 0 }, { "CH Tune", 24 }, { "CH Detune", 1 },
                         { "CH Reverb", 1 }, { "CH Delay", 1 }, { "Delay Time", 0 },
                         { "Reverb Pre-Delay", 0 }, { "Reverb Mod", 1 } };
        for (unsigned i = 0; i < 12; ++i)
        {
            const unsigned at = 1331 * i;
            sweep.events.push_back ({ at, Event::param, "CH Model", double (i % 3) });
            sweep.events.push_back ({ at, Event::param, "CH XMod", double (i % 2) });
            sweep.events.push_back ({ at, Event::param, "Reverb Mod", double (i % 2) });
            for (int voice : { 4, 5, 6, 7, 8, 9, 10 })
                sweep.events.push_back ({ at, Event::noteOn, "", double (padKey (voice)), 0.9 });
            for (unsigned j = 0; j < 64; ++j)
            {
                sweep.events.push_back ({ at + j, Event::param, "Reverb Level", j / 63.0 });
                sweep.events.push_back ({ at + j, Event::param, "Delay Level", 1.0 - j / 63.0 });
            }
        }
        for (unsigned block : { 1, 7, 37, 64 })
        {
            sweep.name = "phase-" + std::to_string (block);
            sweep.block = block;
            all.push_back (sweep);
        }
        for (unsigned block : { 1, 7, 16, 37, 128 })
        {
            Scenario r {};
            r.name = "repeats-" + std::to_string (block);
            r.rate = 44100.0;
            r.seconds = 0.6;
            r.block = block;
            r.values = { { "BD Level", -3 }, { "CH Pan", 0.3 }, { "CH Duck", 0.6 }, { "SD Drive", 0.7 } };
            for (uint64_t at = 0; at < 26460; at += 4410)
                for (int voice : { 0, 2, 7 }) // BD, SD, CH
                    r.events.push_back ({ at, Event::noteOn, "", (double) padKey (voice), 1.0 });
            for (uint64_t at = 1; at < 26460; ++at)
                for (const auto& v : r.values)
                    r.events.push_back ({ at, Event::param, v.first, v.second });
            all.push_back (r);
        }
    }
#else
    const auto all = scenarios();
#endif
    int changed = 0, count = 0;
    std::string blockHash;
    for (const auto& s : all)
    {
        char hash[32];
        std::snprintf (hash, sizeof (hash), "%016llx", (unsigned long long) render (s));
        // The block-size scenarios are one render cut three ways: they must agree.
        if (s.name.rfind ("block-", 0) == 0)
        {
            if (blockHash.empty())
                blockHash = hash;
            else if (blockHash != hash)
            {
                std::fprintf (stderr, "fingerprint: %s differs from the other block sizes\n", s.name.c_str());
                ++changed;
            }
        }
        std::printf ("%s %s\n", s.name.c_str(), hash);
        ++count;
        if (expectedFile && expected[s.name] != hash)
        {
            std::fprintf (stderr, "fingerprint: %s is %s, expected %s\n", s.name.c_str(), hash, expected[s.name].empty() ? "(none)" : expected[s.name].c_str());
            ++changed;
        }
    }
#if defined(__arm__)
    if (driftos)
        asm volatile ("vmsr fpscr, %0" :: "r"(savedFpscr));
#endif
    entry->deinit();
    if (expectedFile)
        std::fprintf (stderr, "fingerprint: %d scenarios, %d changed\n", count, changed);
    return changed == 0 ? 0 : 1;
}
