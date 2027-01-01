// Foundry: a sixteen-voice drum machine in the style of the 808, 909 and 606 as a CLAP plug-in, made for the Akai
// MPC Sample running Melodee. This file is the CLAP side: the factory, ports, parameters, state, presets, note names
// and the process call, which cuts the block at each event so every change lands on its frame. The sound is in
// voice.h, fx.h and engine.h.
#include "engine.h"
#include "mpc_host.h"
#include "params.h"
#include "presets.h"
#include "screen.h"
#ifdef FOUNDRY_MPC
#include "sp16_waves.h"
#include "mpc_preview.h"
#endif
#ifdef FOUNDRY_SP16
#include "ui/sp16_panel.h"
#include <sixteen/step-focus.h>
#endif

#include <clap/clap.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstring>
#include <new>
#include <limits>
#ifdef FOUNDRY_WAVES
#include <memory>
#include <utility>
#endif

namespace foundry
{
namespace
{
const char* const features[] = { CLAP_PLUGIN_FEATURE_INSTRUMENT, CLAP_PLUGIN_FEATURE_DRUM_MACHINE, CLAP_PLUGIN_FEATURE_DRUM,
                                 CLAP_PLUGIN_FEATURE_STEREO, nullptr };

const clap_plugin_descriptor descriptor {
    CLAP_VERSION, "com.hdslave.foundry", "hdslave Foundry", "hdslave", "", "", "", FOUNDRY_VERSION,
    "Sixteen analog-style drum voices, each switchable between three circuit styles, with per-voice shaping, "
    "reverb, delay, side chain, bus compression and an analog-style filter",
    features,
};

#ifndef FOUNDRY_SP16
// The kit's pads as Melodee reads them from a drum plug-in's library: with this, a plug-in track on Foundry plays
// its pads as a kit (pads A01-A16 are notes 36-51, in padVoice's order) and names them. Kept in the binary by
// voicesJson() below; host.cpp checks it against the note names.
[[gnu::used]] const char drumMapJson[] =
    "{\"pad_layout\":\"drums\",\"name\":\"hdslave Foundry\",\"levels\":{"
    "\"bd\":{\"name\":\"Bass Drum\",\"note\":36},\"sd\":{\"name\":\"Snare Drum\",\"note\":37},"
    "\"cp\":{\"name\":\"Hand Clap\",\"note\":38},\"ch\":{\"name\":\"Closed Hat\",\"note\":39},"
    "\"b2\":{\"name\":\"Bass Drum 2\",\"note\":40},\"rs\":{\"name\":\"Rim Shot\",\"note\":41},"
    "\"cy\":{\"name\":\"Crash\",\"note\":42},\"oh\":{\"name\":\"Open Hat\",\"note\":43},"
    "\"lt\":{\"name\":\"Low Tom\",\"note\":44},\"mt\":{\"name\":\"Mid Tom\",\"note\":45},"
    "\"ht\":{\"name\":\"High Tom\",\"note\":46},\"cb\":{\"name\":\"Cowbell\",\"note\":47},"
    "\"rd\":{\"name\":\"Ride\",\"note\":48},\"cl\":{\"name\":\"Claves\",\"note\":49},"
    "\"ma\":{\"name\":\"Maracas\",\"note\":50},\"cg\":{\"name\":\"Conga\",\"note\":51}}}";
const char* voicesJson()
{
    const char* volatile json = drumMapJson;
    return json;
}
#endif

struct Plugin
{
    clap_plugin clap {};
    const clap_host* host = nullptr;
    // Every parameter's value. The audio thread writes it from events; the main thread reads it, and writes it when
    // a state is loaded. The engine notices those at the next block.
    std::atomic<float> values[paramCount];
    std::atomic<bool> mainChanged { false };
    float applied[paramCount] {};
    Engine engine;
    bool active = false;
#ifdef FOUNDRY_SP16
    const sixteen_host_screen_t* display = nullptr;
    const sixteen_host_sample_menu_t* menu = nullptr;
    const clap_host_remote_controls* remote = nullptr;
    const clap_host_timer_support* timers = nullptr;
    const clap_host_params* hostParams = nullptr;
    const clap_host_state* hostState = nullptr;
    sp16::Editor editor;
    // Last key map requested by the panel. Owned by this editor on the main thread.
    struct StepMap
    {
        int pad = -1, keys = 0;
        bool gm = false;
        uint64_t bits[2] {};
    } stepMap;
    sp16::Edits edits;
    sp16::WaveFiles files;
    std::atomic<bool> visible { false };
#else
    const melodee_screen_host_t* hostScreen = nullptr;
    Screen screen;
#ifdef FOUNDRY_MPC
    sp16::WaveFiles files;
    WavePreview preview;
    sp16::WaveFiles::Slot trial; // decoded on the main thread, reusable for the highlighted file
    enum Browse { none, open, select, back, close, listen, confirm, clear } browse = none;
    char lastName[wavefile::pathSize] {};
    int wheel = 0;
    bool confirming = false;
    const char* fileError = nullptr;
#endif
    PadLights lights;
    // The tail (tailGet): the song's tempo as the engine has it, and what the host was last told. tailMoved: something it
    // is worked out from may have moved.
    const clap_host_tail* hostTail = nullptr;
    std::atomic<double> tempo { 120.0 };
    std::atomic<uint32_t> toldTail { 0 };
    bool tailMoved = true;
#endif
    HitMeter meter;
    Auditions auditions;
#ifndef FOUNDRY_SP16
    std::atomic<unsigned> loadGeneration { 0 };
#endif
    std::atomic<unsigned>& generation()
    {
#ifdef FOUNDRY_SP16
        return edits.generation;
#else
        return loadGeneration;
#endif
    }
    bool blockChanged = false;
    std::atomic<bool> paintPending { false };

    void askPaint (uint32_t flags = 0)
    {
#ifdef FOUNDRY_SP16
        (void) flags;
        if (display && visible.load (std::memory_order_acquire)
            && !paintPending.exchange (true, std::memory_order_acq_rel))
            display->request_redraw (host);
#else
        if (hostScreen && hostScreen->redraw && (!paintPending.exchange (true, std::memory_order_acq_rel) || flags))
            hostScreen->redraw (host, flags);
#endif
    }
};

Plugin& of (const clap_plugin* p) { return *static_cast<Plugin*> (p->plugin_data); }

#ifdef FOUNDRY_WAVES
#include "wave_lifecycle.h"
#endif
#ifdef FOUNDRY_MPC
#include "mpc_waves.h"
#endif
#ifdef FOUNDRY_SP16
#include "sp16_clap.h"
#endif

#ifndef FOUNDRY_SP16
// The pads' lights, while every bank plays the sixteen drums (Key Map Pads, no Keys voice): each in its drum's family
// colour, the drum the page shows brightest. With Key Map GM or a Keys voice a bank has keys of its own, and the bank
// is told only when the page is drawn, so the host's own lights stand there.
uint32_t familyColour (Type t)
{
    switch (t)
    {
        case Type::kick: return 0xff3010;
        case Type::snare: case Type::clap: case Type::rim: return 0xffa000;
        case Type::tom: return 0xa030ff;
        case Type::hat: return 0x00c0ff;
        case Type::cymbal: return 0x2050ff;
        default: return 0x20ff40; // cowbell, claves, maracas
    }
}
void lightPads (Plugin& p)
{
    if (! p.lights.table) return;
    const auto value = [&] (clap_id id) { return p.values[paramIndex (id)].load (std::memory_order_relaxed); };
    if (value (M::keyMap) >= 0.5f || value (M::keysVoice) >= 0.5f) return p.lights.leave (p.host);
    uint32_t colours[16];
    for (int k = 0; k < 16; ++k)
    {
        float transpose;
        const int v = p.engine.voiceOf (36 + k, transpose, false, 0);
        colours[k] = v < 0 ? 0 : PadLights::dim (familyColour (voiceSpecs[v].type), v == p.screen.voice() ? 100 : 30);
    }
    p.lights.show (p.host, colours);
}
#endif
// A value came in on any thread: one that moves the pads' drums has their lights told again from the main thread.
void askLights (Plugin& p, clap_id id)
{
#ifndef FOUNDRY_SP16
    if (id == M::keyMap || id == M::keysVoice) p.lights.ask (p.host);
#else
    (void) p, (void) id;
#endif
}

// Parameters --------------------------------------------------------------------------------------------------

uint32_t paramsCount (const clap_plugin*) { return table().count; }

bool paramsInfo (const clap_plugin*, uint32_t index, clap_param_info* info)
{
    if (index >= table().count)
        return false;
    const auto& p = table().rows[index];
    *info = {};
    info->id = p.id;
    info->flags = CLAP_PARAM_IS_AUTOMATABLE | (p.kind != Kind::continuous ? (uint32_t) CLAP_PARAM_IS_STEPPED : 0u)
                | (p.kind == Kind::choice ? (uint32_t) CLAP_PARAM_IS_ENUM : 0u);
    std::snprintf (info->name, sizeof (info->name), "%s", p.name);
    std::snprintf (info->module, sizeof (info->module), "%s", p.module);
    info->min_value = p.min;
    info->max_value = p.max;
    info->default_value = p.def;
    return true;
}

bool paramsValue (const clap_plugin* plugin, clap_id id, double* value)
{
    const int index = paramIndex (id);
    if (index < 0)
        return false;
    *value = of (plugin).values[index].load (std::memory_order_relaxed);
    return true;
}

bool paramsToText (const clap_plugin*, clap_id id, double value, char* text, uint32_t size)
{
    const int index = paramIndex (id);
    if (index < 0 || size == 0)
        return false;
    formatParam (table().rows[index], (float) value, text, size);
    return true;
}

bool paramsFromText (const clap_plugin*, clap_id id, const char* text, double* value)
{
    const int index = paramIndex (id);
    if (index < 0)
        return false;
    float v = 0.0f;
    if (! parseParam (table().rows[index], text, v))
        return false;
    *value = v;
    return true;
}

void updateTransport (Plugin& p, const clap_event_transport* t)
{
    if (t)
    {
        const bool playing = (t->flags & CLAP_TRANSPORT_IS_PLAYING) != 0;
        const bool placed = (t->flags & CLAP_TRANSPORT_HAS_BEATS_TIMELINE) != 0;
        const double bpm = (t->flags & CLAP_TRANSPORT_HAS_TEMPO) && std::isfinite (t->tempo) && t->tempo > 0.0
                               ? std::min (std::max (t->tempo, 1.0), 1000.0) : 120.0;
        const double beats = placed ? (double) t->song_pos_beats / (double) CLAP_BEATTIME_FACTOR : std::numeric_limits<double>::quiet_NaN();
        double bar = 4.0;
        if ((t->flags & CLAP_TRANSPORT_HAS_TIME_SIGNATURE) && t->tsig_num > 0 && t->tsig_denom > 0)
            bar = 4.0 * t->tsig_num / t->tsig_denom;
        p.engine.transport (playing, beats, bpm, bar);
#ifndef FOUNDRY_SP16
        if (bpm != p.tempo.load (std::memory_order_relaxed))
            p.tempo.store (bpm, std::memory_order_relaxed), p.tailMoved = true;
#endif
    }
    else
        p.engine.transport (false, std::numeric_limits<double>::quiet_NaN(), 0.0, 4.0);
}

// One event: parameter values go to the engine at once; notes play (or choke) their voice.
void handle (Plugin& p, const clap_event_header* e)
{
    if (e->space_id != CLAP_CORE_EVENT_SPACE_ID)
        return;
    switch (e->type)
    {
        case CLAP_EVENT_PARAM_VALUE:
        {
            if (e->size < sizeof (clap_event_param_value)) break;
            const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
            const int index = paramIndex (v->param_id);
            if (index < 0)
                break;
            const auto& info = table().rows[index];
            const float value = clampParam (info, (float) v->value);
            p.values[index].store (value, std::memory_order_relaxed);
            if (!std::memcmp (&value, &p.applied[index], sizeof value))
                break; // exact repeat: the engine already runs these bits (clampParam never yields NaN)
            p.blockChanged |= p.applied[index] != value;
            p.applied[index] = value;
            p.engine.set (info.id, value);
#ifndef FOUNDRY_SP16
            // Only sends and the return settings read by tailGet affect its answer.
            const auto off = (info.id - voiceIdBase) % voiceIdStride;
            p.tailMoved |= info.id >= voiceIdBase ? off == V::delay || off == V::reverb
                : (info.id >= M::revLevel && info.id <= M::revPreDelay)
                    || (info.id >= M::dlyLevel && info.id <= M::dlyToRev);
#endif
            askLights (p, info.id);
            break;
        }
        case CLAP_EVENT_TRANSPORT:
            if (e->size >= sizeof (clap_event_transport))
                updateTransport (p, reinterpret_cast<const clap_event_transport*> (e));
            break;
        case CLAP_EVENT_NOTE_ON:
        {
            if (e->size < sizeof (clap_event_note)) break;
            const auto* n = reinterpret_cast<const clap_event_note*> (e);
            // A CLAP note with velocity zero is an attack. Raw MIDI uses it for note-off.
            if (n->port_index == 0 && n->velocity >= 0.0 && n->velocity <= 1.0 && n->key >= 0 && n->key < 128)
                p.engine.hostNote ({ n->note_id, n->channel, n->key }, (float) n->velocity);
            break;
        }
        case CLAP_EVENT_NOTE_CHOKE:
        {
            if (e->size < sizeof (clap_event_note)) break;
            const auto* n = reinterpret_cast<const clap_event_note*> (e);
            if ((n->port_index == -1 || n->port_index == 0) && n->key >= -1 && n->key < 128
                && n->channel >= -1 && n->channel < 16 && n->note_id >= -1)
            {
                if (n->note_id == -1 && n->channel == -1 && n->key == -1) p.auditions.discard();
                p.engine.hostChoke ({ n->note_id, n->channel, n->key });
            }
            break;
        }
        case CLAP_EVENT_MIDI:
        {
            if (e->size < sizeof (clap_event_midi)) break;
            const auto* m = reinterpret_cast<const clap_event_midi*> (e);
            if (m->port_index != 0 || (m->data[1] | m->data[2]) >= 128) break;
            const auto ch = int16_t (m->data[0] & 15);
            if ((m->data[0] & 0xf0) == 0x90 && m->data[2] > 0)
                p.engine.hostNote ({ -1, ch, int16_t (m->data[1]) }, m->data[2] / 127.0f);
            else if ((m->data[0] & 0xf0) == 0xb0 && m->data[2] == 0)
            {
#if defined(FOUNDRY_SP16) || defined(FOUNDRY_DESKTOP)
                // All Sound Off cuts this channel. All Notes Off releases one-shots naturally.
                if (m->data[1] == 120) p.engine.hostChoke ({ -1, ch, -1 });
#else
                // Melodee uses both messages for a kit-wide panic.
                if (m->data[1] == 120 || m->data[1] == 123)
                {
                    p.auditions.discard();
                    p.preview.reset();
                    p.engine.hostChoke ({});
                }
#endif
            }
            break;
        }
        default: break;
    }
}

void paramsFlush (const clap_plugin* plugin, const clap_input_events* in, const clap_output_events* out)
{
    auto& p = of (plugin);
#ifdef FOUNDRY_SP16
    p.edits.send (p.host, in, out, p.values);
#else
    (void) out;
#endif
    const uint32_t count = in ? in->size (in) : 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        const auto* e = in->get (in, i);
        // Outside process the engine is not running: only values are kept.
        if (e->space_id == CLAP_CORE_EVENT_SPACE_ID && e->type == CLAP_EVENT_PARAM_VALUE && e->size >= sizeof (clap_event_param_value))
        {
            const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
            const int index = paramIndex (v->param_id);
            if (index >= 0)
            {
                p.values[index].store (clampParam (table().rows[index], (float) v->value), std::memory_order_relaxed);
                p.mainChanged.store (true, std::memory_order_release);
                p.askPaint();
                askLights (p, table().rows[index].id);
            }
        }
    }
}

const clap_plugin_params paramsExtension { paramsCount, paramsInfo, paramsValue, paramsToText, paramsFromText, paramsFlush };

// State: "FNDY", a version, the number of values, then (id, value) pairs; unknown ids are skipped, missing ones keep
// their defaults, so a state saved by another version still loads.
#ifdef FOUNDRY_WAVES
// Behind the pairs, where other editions and older versions stop reading, the drums' files when there are any: "WAVE",
// a version, their number, then for each its voice, a zero, the length of its path and the path below the shared
// folder. Only the path is kept, so a file that is missing now is found again when it is back.
constexpr char wavesTag[4] = { 'W', 'A', 'V', 'E' };
constexpr uint32_t wavesVersion = 1;
#endif
constexpr char stateTag[4] = { 'F', 'N', 'D', 'Y' };
constexpr uint32_t stateVersion = 1;

bool writeAll (const clap_ostream* s, const void* data, uint64_t size)
{
    const auto* at = static_cast<const uint8_t*> (data);
    while (size > 0)
    {
        const int64_t n = s->write (s, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= (uint64_t) n;
    }
    return true;
}

bool readAll (const clap_istream* s, void* data, uint64_t size)
{
    auto* at = static_cast<uint8_t*> (data);
    while (size > 0)
    {
        const int64_t n = s->read (s, at, size);
        if (n <= 0)
            return false;
        at += n;
        size -= (uint64_t) n;
    }
    return true;
}

// Every value at once, from the main thread (a state or a preset loaded).
#ifdef FOUNDRY_WAVES
// `paths`: the drums' files, null for none. They are read first, so the engine takes them in one block with the values.
void setAll (Plugin& p, const float* values, const sp16::Paths* paths = nullptr)
{
#ifdef FOUNDRY_SP16
    finishEdit (p, false);
#else
    closeBrowser (p);
    *p.lastName = *p.files.where = 0; // a new kit has its own starting point
    p.screen.dirty = true;
#endif
    const auto waves = readWaves (p, paths);
#else
void setAll (Plugin& p, const float* values)
{
#endif
    p.generation().fetch_add (1, std::memory_order_acq_rel);
    for (uint32_t i = 0; i < paramCount; ++i)
        p.values[i].store (values[i], std::memory_order_relaxed);
#ifdef FOUNDRY_WAVES
    publishWaves (p, waves);
#endif
    p.generation().fetch_add (1, std::memory_order_release);
    p.mainChanged.store (true, std::memory_order_release);
    p.askPaint();
#ifndef FOUNDRY_SP16
    lightPads (p);
#endif
    if (! p.active) // not processing: the engine takes them now; otherwise at the next block
        for (uint32_t i = 0; i < paramCount; ++i)
            p.applied[i] = values[i], p.engine.set (table().rows[i].id, values[i]);
}

#ifdef FOUNDRY_WAVES
bool saveWaves (const Plugin& p, const clap_ostream* stream)
{
    uint32_t header[2] = { wavesVersion, 0 };
    for (const auto& slot : p.files.slots)
        header[1] += *slot.path != 0;
    if (header[1] == 0)
        return true;
    if (! writeAll (stream, wavesTag, 4) || ! writeAll (stream, header, sizeof (header)))
        return false;
    for (int v = 0; v < voiceCount; ++v)
        if (const char* path = p.files.slots[v].path; *path)
        {
            const struct { uint8_t voice, zero; uint16_t length; } entry { (uint8_t) v, 0, (uint16_t) std::strlen (path) };
            if (! writeAll (stream, &entry, sizeof (entry)) || ! writeAll (stream, path, entry.length))
                return false;
        }
    return true;
}
// False: the section is cut off, or names something a state may not.
bool loadWaves (const clap_istream* stream, sp16::Paths& paths)
{
    char tag[4] = {};
    uint32_t header[2] = {};
    // Legacy kits end exactly after the parameters. A partial tag is a failed read.
    const int64_t got = stream->read (stream, tag, sizeof tag);
    if (got == 0) return true;
    if (got < 0 || got > 4 || !readAll (stream, tag + got, 4 - got)) return false;
    if (std::memcmp (tag, wavesTag, 4) != 0) return true; // a later extension
    if (! readAll (stream, header, sizeof (header)))
        return false;
    if (header[0] != wavesVersion)
        return true;
    if (header[1] > (uint32_t) voiceCount)
        return false;
    for (uint32_t i = 0; i < header[1]; ++i)
    {
        struct { uint8_t voice, zero; uint16_t length; } entry {};
        if (! readAll (stream, &entry, sizeof (entry)) || entry.voice >= voiceCount || entry.length >= wavefile::pathSize
            || *paths.of[entry.voice] || ! readAll (stream, paths.of[entry.voice], entry.length)
            || ! wavefile::storedPath (paths.of[entry.voice], entry.length))
            return false;
    }
    return true;
}
#endif

bool stateSave (const clap_plugin* plugin, const clap_ostream* stream)
{
    auto& p = of (plugin);
    uint32_t saved = paramCount;
#ifdef FOUNDRY_MPC
    // With the appended controls at their defaults an older kit saves byte for byte.
    const auto first = (uint32_t) paramIndex (M::overlap);
    while (saved > first && p.values[saved - 1].load (std::memory_order_relaxed) == table().rows[saved - 1].def)
        --saved;
#endif
    const uint32_t header[2] = { stateVersion, saved };
    if (! writeAll (stream, stateTag, 4) || ! writeAll (stream, header, sizeof (header)))
        return false;
    for (uint32_t i = 0; i < saved; ++i)
    {
        const struct { uint32_t id; float value; } pair { table().rows[i].id, p.values[i].load (std::memory_order_relaxed) };
        if (! writeAll (stream, &pair, sizeof (pair)))
            return false;
    }
#ifdef FOUNDRY_WAVES
    return saveWaves (p, stream);
#else
    return true;
#endif
}

bool stateLoad (const clap_plugin* plugin, const clap_istream* stream)
{
    auto& p = of (plugin);
    char tag[4] = {};
    uint32_t header[2] = {};
    if (! readAll (stream, tag, 4) || std::memcmp (tag, stateTag, 4) != 0 || ! readAll (stream, header, sizeof (header))
        || header[0] == 0 || header[1] > 8192)
        return false;
    float loaded[paramCount]; // main thread only
    for (uint32_t i = 0; i < paramCount; ++i)
        loaded[i] = table().rows[i].def;
    for (uint32_t i = 0; i < header[1]; ++i)
    {
        struct { uint32_t id; float value; } pair {};
        if (! readAll (stream, &pair, sizeof (pair)))
            return false;
        const int index = paramIndex (pair.id);
        if (index >= 0)
            loaded[index] = clampParam (table().rows[index], pair.value);
    }
#ifdef FOUNDRY_WAVES
    const std::unique_ptr<sp16::Paths> paths (new (std::nothrow) sp16::Paths()); // 16 KiB, too much for a stack
    if (! paths || ! loadWaves (stream, *paths))
        return false;
    setAll (p, loaded, paths.get());
#else
    setAll (p, loaded);
#endif
#ifdef FOUNDRY_SP16
    if (p.hostParams && p.hostParams->rescan) p.hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES);
#endif
    return true;
}

const clap_plugin_state stateExtension { stateSave, stateLoad };

// Presets (presets.h): inside the plug-in, listed by the preset-discovery factory below and loaded by their key.
// A preset sets every value, as a state does; then the host is told the values moved.
bool presetFromLocation (const clap_plugin* plugin, uint32_t kind, const char*, const char* key)
{
    auto& p = of (plugin);
    const Preset* preset = kind == CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN ? findPreset (key) : nullptr;
    const auto* hostPresets = static_cast<const clap_host_preset_load*> (p.host->get_extension (p.host, CLAP_EXT_PRESET_LOAD));
    if (preset == nullptr)
    {
        if (hostPresets != nullptr && hostPresets->on_error != nullptr)
            hostPresets->on_error (p.host, kind, nullptr, key, 0, "no such preset");
        return false;
    }
    float values[paramCount]; // main thread only
    presetValuesOf (*preset, values);
    setAll (p, values); // a factory kit is a whole kit: on SP-16 it takes the drums' files away too
    if (const auto* hostParams = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS)))
        if (hostParams->rescan != nullptr)
            hostParams->rescan (p.host, CLAP_PARAM_RESCAN_VALUES);
    if (hostPresets != nullptr && hostPresets->loaded != nullptr)
        hostPresets->loaded (p.host, kind, nullptr, key);
    return true;
}

const clap_plugin_preset_load presetExtension { presetFromLocation };

// Ports: no audio in; the mix out (main), and the side-chain key out: the SC Source voice alone (the kick unless set
// otherwise), before its Level, for a host's compressor side-chain input. One note input (CLAP notes or MIDI).
uint32_t audioCount (const clap_plugin*, bool input) { return input ? 0 : 2; }
bool audioGet (const clap_plugin*, uint32_t index, bool input, clap_audio_port_info* info)
{
    if (input || index > 1)
        return false;
    *info = {};
    info->id = index;
    std::snprintf (info->name, sizeof (info->name), "%s", index == 0 ? "Out" : "SC Key");
    info->flags = index == 0 ? (uint32_t) CLAP_AUDIO_PORT_IS_MAIN : 0u;
    info->channel_count = 2;
    info->port_type = CLAP_PORT_STEREO;
    info->in_place_pair = CLAP_INVALID_ID;
    return true;
}
const clap_plugin_audio_ports audioExtension { audioCount, audioGet };

uint32_t noteCount (const clap_plugin*, bool input) { return input ? 1 : 0; }
bool noteGet (const clap_plugin*, uint32_t index, bool input, clap_note_port_info* info)
{
    if (! input || index != 0)
        return false;
    *info = {};
    info->id = 0;
    info->supported_dialects = CLAP_NOTE_DIALECT_CLAP | CLAP_NOTE_DIALECT_MIDI;
    info->preferred_dialect = CLAP_NOTE_DIALECT_CLAP;
    std::snprintf (info->name, sizeof (info->name), "Notes");
    return true;
}
const clap_plugin_note_ports noteExtension { noteCount, noteGet };

// Note names: the pads' (Key Map: Pads).
uint32_t noteNameCount (const clap_plugin*) { return voiceCount; }
bool noteNameGet (const clap_plugin*, uint32_t index, clap_note_name* name)
{
    if (index >= (uint32_t) voiceCount)
        return false;
    *name = {};
    std::snprintf (name->name, sizeof (name->name), "%s", voiceSpecs[padVoice[index]].name);
    name->port = -1;
    name->key = (int16_t) (36 + index); // pad `index`
    name->channel = -1;
    return true;
}
const clap_plugin_note_name noteNameExtension { noteNameCount, noteNameGet };

#ifndef FOUNDRY_SP16
// Tail: how long the delay and the reverb ring after the last hit, 0 while nothing is sent to them. A host that renders
// until the sound is over (hdslaveOS's Ring print) waits this long in silence, where the next repeat may still come.
// Endless only where Tape's repeats never die.
uint32_t tailGet (const clap_plugin* plugin)
{
    auto& p = of (plugin);
    const auto value = [&p] (clap_id id) { return p.values[paramIndex (id)].load (std::memory_order_relaxed); };
    bool toDelay = false, toReverb = false;
    for (int v = 0; v < voiceCount; ++v)
    {
        toDelay |= value (voiceId (v, V::delay)) > 0.0f;
        toReverb |= value (voiceId (v, V::reverb)) > 0.0f;
    }
    const bool reverb = value (M::revLevel) > 0.0f, through = toDelay && reverb && value (M::dlyToRev) > 0.0f;
    double seconds = 0.0;
    if (toDelay && (value (M::dlyLevel) > 0.0f || through))
        seconds = Delay::tailSeconds (dlyTimeBeats[(int) value (M::dlyTime)] * 60.0 / p.tempo.load (std::memory_order_relaxed),
                                      value (M::dlyFeedback), value (M::dlyTone), (int) value (M::dlyMode), p.engine.rate);
    if (reverb && (toReverb || through))
    {
        const double ring = Reverb::tailSeconds (revSeconds (value (M::revTime)), value (M::revPreDelay));
        seconds = through ? seconds + ring : std::max (seconds, ring); // the repeats run into it, or the two ring side by side
    }
    const double samples = seconds * p.engine.rate;
    const auto told = std::isinf (samples) ? (uint32_t) INT32_MAX : (uint32_t) std::min (samples, (double) INT32_MAX - 1.0);
    p.toldTail.store (told, std::memory_order_relaxed);
    return told;
}
const clap_plugin_tail tailExtension { tailGet };

// [audio thread] The host reads the tail again when it is another than it last read.
[[gnu::noinline, gnu::cold]] void tellTail (Plugin& p)
{
    p.tailMoved = false;
    const uint32_t before = p.toldTail.load (std::memory_order_relaxed);
    if (tailGet (&p.clap) != before && p.hostTail != nullptr && p.hostTail->changed != nullptr)
        p.hostTail->changed (p.host);
}
#endif

// The plug-in -------------------------------------------------------------------------------------------------

bool pluginInit (const clap_plugin* plugin)
{
    auto& p = of (plugin);
#ifndef FOUNDRY_SP16
    (void) voicesJson();
#endif
#ifdef FOUNDRY_SP16
    initEditor (p);
#else
    p.hostScreen = static_cast<const melodee_screen_host_t*> (screenHostOf (p.host));
    p.hostTail = static_cast<const clap_host_tail*> (p.host->get_extension (p.host, CLAP_EXT_TAIL));
    p.lights.find (p.host);
    if (p.hostScreen && p.hostScreen->redraw)
#endif
    {
        p.engine.meterContext = &p;
        p.engine.meterStrike = [] (void* ctx, int voice, float strength, uint64_t sample) {
            auto& owner = *static_cast<Plugin*> (ctx);
#ifdef FOUNDRY_SP16
            if (!owner.visible.load (std::memory_order_acquire)) return;
#endif
            owner.meter.strike (voice, strength, (uint64_t) ((double) sample * 1000.0 / owner.engine.rate));
            owner.blockChanged = true;
        };
    }
#ifndef FOUNDRY_SP16
    else p.hostScreen = nullptr;
#endif
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const auto& row = table().rows[i];
        p.values[i].store (row.def, std::memory_order_relaxed);
        p.applied[i] = row.def;
        p.engine.set (row.id, row.def);
    }
#ifndef FOUNDRY_SP16
    lightPads (p);
#endif
    return true;
}

void pluginDestroy (const clap_plugin* plugin)
{
    auto* p = &of (plugin);
#ifdef FOUNDRY_MPC
    closeBrowser (*p);
#endif
#ifdef FOUNDRY_WAVES
    settleWaves (*p);
    for (const Wave* wave : p->engine.waves)
        wavefile::release (wave);
#endif
    p->~Plugin();
    ::operator delete (p, std::align_val_t (64));
}

bool pluginActivate (const clap_plugin* plugin, double rate, uint32_t, uint32_t maxFrames)
{
    if (!std::isfinite (rate) || rate < 8000.0 || rate > 768000.0)
        return false;
    auto& p = of (plugin);
    p.engine.prepare (rate, maxFrames);
#ifdef FOUNDRY_WAVES
    activateWaves (p, rate);
#endif
    p.meter.clear();
#ifndef FOUNDRY_SP16
    p.tailMoved = true;
#endif
    p.active = true;
    return true;
}

#ifdef FOUNDRY_WAVES
void pluginDeactivate (const clap_plugin* plugin)
{
    of (plugin).active = false;
#ifdef FOUNDRY_MPC
    closeBrowser (of (plugin));
    of (plugin).preview.reset();
#endif
    settleWaves (of (plugin));
}
#else
void pluginDeactivate (const clap_plugin* plugin) { of (plugin).active = false; }
#endif
bool pluginStart (const clap_plugin*) { return true; }
#ifdef FOUNDRY_SP16
// DriftOS stops a quiet plug-in and restarts it for the next tap. A tap made while it
// decides to stop must still play. Taps older than 500 ms are dropped when taken.
void pluginStop (const clap_plugin*) {}
#else
void pluginStop (const clap_plugin* plugin)
{
    of (plugin).auditions.discard();
#ifdef FOUNDRY_MPC
    of (plugin).preview.reset();
#endif
}
#endif
void pluginReset (const clap_plugin* plugin)
{
    of (plugin).auditions.discard();
#ifdef FOUNDRY_MPC
    of (plugin).preview.reset();
#endif
    of (plugin).engine.reset();
    of (plugin).meter.clear();
}

// Denormals: flush them to zero for the block (the filters and resonators decay into them), as the FPU had it after.
struct FlushDenormals
{
#if defined(__aarch64__)
    uint64_t saved;
    FlushDenormals() { asm volatile ("mrs %0, fpcr" : "=r"(saved)); asm volatile ("msr fpcr, %0" ::"r"(saved | (1ull << 24))); }
    ~FlushDenormals() { asm volatile ("msr fpcr, %0" ::"r"(saved)); }
#elif defined(__SSE__)
    unsigned saved;
    FlushDenormals() { saved = __builtin_ia32_stmxcsr(); __builtin_ia32_ldmxcsr (saved | 0x8040); }
    ~FlushDenormals() { __builtin_ia32_ldmxcsr (saved); }
#endif
};

#ifdef FOUNDRY_NEON
inline uint32_t eventParamId (const clap_event_header* e)
{
    if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE ||
        e->size < sizeof (clap_event_param_value))
        return CLAP_INVALID_ID;
    return reinterpret_cast<const clap_event_param_value*> (e)->param_id;
}

inline bool tickEdit (const Engine& engine, uint32_t id)
{
    return (id >= voiceIdBase && id < idLimit)
        || ((id == M::kitTune || id == M::kitDecay) && engine.kitAudioMode && engine.sh.neon && engine.masterValid);
}

// Hosts may repeat a knob at every frame. Look ahead only through exact
// repeats of the current engine value. Leave every event in the queue for
// handle() to publish in order, before the next effective change.
inline bool repeatsValue (const Plugin& p, const clap_event_header* e)
{
    if (e->space_id != CLAP_CORE_EVENT_SPACE_ID || e->type != CLAP_EVENT_PARAM_VALUE ||
        e->size < sizeof (clap_event_param_value))
        return false;
    const auto* v = reinterpret_cast<const clap_event_param_value*> (e);
    const int i = paramIndex (v->param_id);
    if (i < 0)
        return false;
    const float value = clampParam (table().rows[i], (float) v->value);
    return !std::memcmp (&value, &p.applied[i], sizeof value);
}
#endif

// Keep the full parameter snapshot off the usual process stack.
[[gnu::noinline]] void applyPendingPreset (Plugin& p)
{
    // A concurrent preset must reach the engine in one piece. Never spin in audio.
    const unsigned generation = p.generation().load (std::memory_order_acquire);
    float snapshot[paramCount];
    for (uint32_t i = 0; i < paramCount; ++i) snapshot[i] = p.values[i].load (std::memory_order_relaxed);
    std::atomic_thread_fence (std::memory_order_acquire);
    if ((generation & 1) || generation != p.generation().load (std::memory_order_relaxed))
        p.mainChanged.store (true, std::memory_order_release);
    else
    {
        for (uint32_t i = 0; i < paramCount; ++i)
            if (snapshot[i] != p.applied[i])
                p.applied[i] = snapshot[i], p.engine.set (table().rows[i].id, snapshot[i]);
#ifdef FOUNDRY_WAVES
        p.engine.arriving = (1u << voiceCount) - 1; // files may have come with them
        p.engine.handingOver = true;
#endif
    }
}

clap_process_status pluginProcess (const clap_plugin* plugin, const clap_process* process)
{
    auto& p = of (plugin);
    [[maybe_unused]] FlushDenormals flush;
#ifdef FOUNDRY_NEON
    p.engine.sh.neon = p.engine.reverb.vectorMod = p.engine.delay.vectorMod = neonAudioMode();
#endif
    const uint32_t frames = process->frames_count;
    if (process->audio_outputs_count < 1 || process->audio_outputs[0].channel_count < 1)
        return CLAP_PROCESS_ERROR;
    float* left = process->audio_outputs[0].data32[0];
    float* right = process->audio_outputs[0].channel_count > 1 ? process->audio_outputs[0].data32[1] : nullptr;
    float *keyL = nullptr, *keyR = nullptr;
    if (process->audio_outputs_count > 1 && process->audio_outputs[1].channel_count > 0)
    {
        keyL = process->audio_outputs[1].data32[0];
        keyR = process->audio_outputs[1].channel_count > 1 ? process->audio_outputs[1].data32[1] : nullptr;
    }

#ifdef FOUNDRY_SP16
    p.edits.send (p.host, process->in_events, process->out_events, p.values);
#endif
    if (p.mainChanged.load (std::memory_order_acquire)
        && p.mainChanged.exchange (false, std::memory_order_acquire))
    {
        applyPendingPreset (p);
#ifndef FOUNDRY_SP16
        p.tailMoved = true;
#endif
    }
#ifdef FOUNDRY_WAVES
    if (p.engine.handingOver && p.engine.takeWaves() && p.host->request_callback)
        p.host->request_callback (p.host); // to free the old file
#endif
    // The host's transport first: notes at the block's first frame read the song's place (chance, cycles).
    updateTransport (p, process->transport);

    auto audition = [&] (int v) { p.engine.playVoice (v, 104.0f / 127.0f, 0.0f, true); };

    const auto* in = process->in_events;
    const uint32_t count = in != nullptr ? in->size (in) : 0;
    uint32_t next = 0, done = 0;
    while (done < frames)
    {
        // Every event due by now, then sound up to the next one.
        while (next < count)
        {
            const auto* e = in->get (in, next);
            if (e->time > done)
                break;
            if (next || !process->transport || e != &process->transport->header)
                handle (p, e);
            ++next;
        }
        if (!done) p.auditions.take (audition);
        uint32_t until = frames;
        uint32_t boundary = next;
#ifdef FOUNDRY_NEON
        while (boundary < count && repeatsValue (p, in->get (in, boundary)))
            ++boundary;
        // Voice controls, Kit Tune and Kit Decay are read at strikes or ticks.
        // Return faders (Reverb/Delay Level) scale only the wet output of the
        // block loops when those effects are awake and settled.
        alignas (16) float revRamp[tick], dlyRamp[tick];
        bool useRevRamp = false, useDlyRamp = false;
        if (boundary < count)
        {
            const auto* first = in->get (in, boundary);
            const uint32_t firstId = eventParamId (first);
            const bool fader = (firstId == M::revLevel || firstId == M::dlyLevel) && p.engine.sh.neon && p.engine.masterValid;
            if (fader || tickEdit (p.engine, firstId))
            {
                const int64_t nextHit = p.engine.nextDueAfterNow();
                if (nextHit > p.engine.now)
                {
                    const int64_t remaining = std::min (tick - p.engine.now % tick, nextHit - p.engine.now);
                    const uint32_t stop = done + std::min (frames - done, (uint32_t) remaining);
                    const int span = (int) (stop - done);
                    const bool revOk = p.engine.reverbAudioMode && p.engine.reverb.canBlock (span);
                    const bool dlyOk = p.engine.delayAudioMode && p.engine.delay.canBlock (span);
                    auto canCoalesce = [&] (uint32_t id) {
                        if (id == M::revLevel) return revOk;
                        if (id == M::dlyLevel) return dlyOk;
                        return tickEdit (p.engine, id);
                    };
                    if (first->time < stop && canCoalesce (firstId))
                    {
                        uint32_t scan = boundary;
                        uint32_t firstFader = count;
                        uint32_t revAt = 0, dlyAt = 0;
                        float revVal = p.engine.reverb.level, dlyVal = p.engine.delay.level;
                        bool blocked = false;
                        while (scan < count)
                        {
                            const auto* e = in->get (in, scan);
                            if (e->time >= stop) break;
                            const uint32_t id = eventParamId (e);
                            if (!canCoalesce (id)) { blocked = true; break; }
                            if (id == M::revLevel || id == M::dlyLevel)
                            {
                                if (firstFader == count) firstFader = scan;
                                const uint32_t rel = e->time - done;
                                const int idx = paramIndex (id);
                                const float val = clampParam (table().rows[idx], (float) reinterpret_cast<const clap_event_param_value*> (e)->value);
                                if (id == M::revLevel)
                                {
                                    for (uint32_t k = revAt; k < rel; ++k) revRamp[k] = revVal;
                                    revAt = rel, revVal = val, useRevRamp = true;
                                }
                                else
                                {
                                    for (uint32_t k = dlyAt; k < rel; ++k) dlyRamp[k] = dlyVal;
                                    dlyAt = rel, dlyVal = val, useDlyRamp = true;
                                }
                            }
                            ++scan;
                        }
                        if (blocked && (useRevRamp || useDlyRamp))
                        {
                            // An interrupting event before `stop` could leave a non-multiple-of-4
                            // span that exits the vector path, so drop fader coalescing here.
                            scan = firstFader;
                            useRevRamp = useDlyRamp = false;
                        }
                        if (scan > boundary)
                        {
                            if (useRevRamp)
                                for (int k = (int) revAt; k < span; ++k) revRamp[k] = revVal;
                            if (useDlyRamp)
                                for (int k = (int) dlyAt; k < span; ++k) dlyRamp[k] = dlyVal;
                            boundary = scan;
                            if (!blocked)
                                until = stop;
                        }
                    }
                }
            }
        }
#endif
        if (boundary < count)
            until = std::min<uint32_t> (until, std::max<uint32_t> (in->get (in, boundary)->time, done + 1));
#ifdef FOUNDRY_NEON
        p.engine.revLevelRamp = useRevRamp ? revRamp : nullptr;
        p.engine.dlyLevelRamp = useDlyRamp ? dlyRamp : nullptr;
#endif
        p.engine.render (left + done, right ? right + done : nullptr, until - done, keyL ? keyL + done : nullptr, keyR ? keyR + done : nullptr);
#ifdef FOUNDRY_NEON
        p.engine.revLevelRamp = p.engine.dlyLevelRamp = nullptr;
#endif
        done = until;
    }
    for (; next < count; ++next) // events stamped past the block (a host's mistake): applied at its end
        handle (p, in->get (in, next));
    if (p.blockChanged)
    {
        p.blockChanged = false;
        p.askPaint();
    }
#ifndef FOUNDRY_SP16
    if (p.tailMoved)
        tellTail (p);
#endif
#if !defined(FOUNDRY_SP16) && !defined(FOUNDRY_DESKTOP)
    // The MPC idle gate watches only the stereo mix. Keep time running through
    // silent gaps before delayed hits, echoes and hits heard only on SC Key.
    // Active sample voices are already included in idle(). During playback
    // the MPC keeps instruments running, including across silent file gaps.
    const bool previewing = p.preview.render (left, right, frames);
    if ((previewing || (!p.engine.playing && !p.engine.idle())) && p.host->request_process)
        p.host->request_process (p.host);
#elif defined(FOUNDRY_SP16)
    if (p.engine.playingWave() && p.host->request_process)
        p.host->request_process (p.host);
#endif
    return CLAP_PROCESS_CONTINUE;
}

#ifndef FOUNDRY_SP16
bool screenDraw (const void* plugin, const melodee_screen_frame_t* c)
{
    if (!plugin || !c || !c->pixels || c->area != MELODEE_SCREEN_PAGE || c->width != MELODEE_SCREEN_WIDTH
        || c->height != MELODEE_SCREEN_PAGE_HEIGHT || c->stride < c->width) return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
    const bool changed = p.paintPending.exchange (false, std::memory_order_acq_rel);
#ifdef FOUNDRY_MPC
    if (p.files.open)
    {
        if (!c->redraw_all && !p.screen.dirty && !changed) return false;
        p.screen.dirty = p.screen.moving = false;
        drawBrowser (p, *c);
        return true;
    }
#endif
    const bool drew = p.screen.paint (*c, p.values, p.meter, changed);
#ifdef FOUNDRY_MPC
    if (drew && p.screen.waveBank()) drawFiles (p, *c);
#endif
    lightPads (p);
    // Melodee can suspend a quiet instrument while its two-second history is still travelling.
    if (p.screen.moving && p.hostScreen && p.hostScreen->redraw) p.hostScreen->redraw (p.host, 0);
    return drew;
}

bool screenInput (const void* plugin, const melodee_screen_input_t* input)
{
    if (!plugin || !input) return false;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
#ifdef FOUNDRY_MPC
    if (p.screen.waveBank() && fileInput (p, *input)) return true;
    p.fileError = nullptr;
#endif
    if (input->kind == MELODEE_SCREEN_PUSH)
    {
        p.auditions.push (p.screen.voice());
        if (p.hostScreen && p.hostScreen->redraw) p.askPaint (MELODEE_SCREEN_RUN);
        else if (p.host->request_process) p.host->request_process (p.host);
    }
    else
    {
        if (!p.screen.move (input->kind, input->value)) return false;
        p.askPaint();
        lightPads (p);
    }
    // The page chooses bindings. Melodee writes all parameter values through the usual CLAP events.
    return true;
}

void screenControls (const void* plugin, uint32_t ids[3])
{
    if (!plugin || !ids) return;
    auto& p = of (static_cast<const clap_plugin*> (plugin));
#ifdef FOUNDRY_MPC
    if (p.files.open || p.browse != Plugin::none)
    {
        std::fill_n (ids, 3, MELODEE_SCREEN_NO_CONTROL);
        return;
    }
#endif
    p.screen.knobs (ids);
}
const melodee_screen_t screenExtension { screenDraw, screenInput, screenControls };

#endif

#ifdef FOUNDRY_DESKTOP
} // namespace
} // namespace foundry
#include "tiles.h"
namespace foundry
{
namespace
{
#endif

const void* pluginExtension (const clap_plugin*, const char* id)
{
#ifdef FOUNDRY_DESKTOP
    if (std::strcmp (id, CLAP_EXT_HDSLAVE_TILES) == 0) return &tilesExtension;
#endif
#ifdef FOUNDRY_SP16
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN) == 0) return &screen2;
    if (std::strcmp (id, SIXTEEN_EXT_SCREEN_V1) == 0) return &screen1;
    if (std::strcmp (id, SIXTEEN_EXT_SAMPLE_MENU) == 0) return &sampleMenu;
    if (std::strcmp (id, SIXTEEN_EXT_STEP_FOCUS) == 0) return &stepFocus;
    if (std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS) == 0 || std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS_COMPAT) == 0)
        return &remoteControls;
    if (std::strcmp (id, CLAP_EXT_TIMER_SUPPORT) == 0) return &timerSupport;
#else
    // The Sample Plugin SDK's ID for the same table, for a host that knows only that one.
    if (std::strcmp (id, MELODEE_SCREEN_CLAP) == 0 || std::strcmp (id, SAMPLE_SCREEN_CLAP) == 0) return &screenExtension;
    if (std::strcmp (id, CLAP_EXT_TAIL) == 0) return &tailExtension;
#endif
    if (std::strcmp (id, CLAP_EXT_PARAMS) == 0) return &paramsExtension;
    if (std::strcmp (id, CLAP_EXT_STATE) == 0) return &stateExtension;
    if (std::strcmp (id, CLAP_EXT_AUDIO_PORTS) == 0) return &audioExtension;
    if (std::strcmp (id, CLAP_EXT_NOTE_PORTS) == 0) return &noteExtension;
    if (std::strcmp (id, CLAP_EXT_NOTE_NAME) == 0) return &noteNameExtension;
    if (std::strcmp (id, CLAP_EXT_PRESET_LOAD) == 0 || std::strcmp (id, CLAP_EXT_PRESET_LOAD_COMPAT) == 0) return &presetExtension;
    return nullptr;
}

void pluginMainThread (const clap_plugin* plugin)
{
#ifdef FOUNDRY_SP16
    collectWaves (of (plugin));
    wakeEditor (of (plugin));
#else
#ifdef FOUNDRY_MPC
    collectWaves (of (plugin));
    browseFiles (of (plugin));
#endif
    if (of (plugin).lights.take()) lightPads (of (plugin));
#endif
}

// Factory -----------------------------------------------------------------------------------------------------

uint32_t factoryCount (const clap_plugin_factory*) { return 1; }
const clap_plugin_descriptor* factoryDescriptor (const clap_plugin_factory*, uint32_t index) { return index == 0 ? &descriptor : nullptr; }

const clap_plugin* factoryCreate (const clap_plugin_factory*, const clap_host* host, const char* id)
{
    if (! clap_version_is_compatible (host->clap_version) || std::strcmp (id, descriptor.id) != 0)
        return nullptr;
    void* memory = ::operator new (sizeof (Plugin), std::align_val_t (64), std::nothrow);
    if (memory == nullptr)
        return nullptr;
    auto* p = new (memory) Plugin();
    p->host = host;
    p->clap = { &descriptor, p, pluginInit, pluginDestroy, pluginActivate, pluginDeactivate, pluginStart, pluginStop,
                pluginReset, pluginProcess, pluginExtension, pluginMainThread };
    return &p->clap;
}

const clap_plugin_factory factory { factoryCount, factoryDescriptor, factoryCreate };

// Preset discovery: one provider, one location inside the plug-in, the presets of presets.h.
const clap_preset_discovery_provider_descriptor presetProviderDescriptor { CLAP_VERSION, "com.hdslave.foundry.presets",
                                                                           "hdslave Foundry presets", "hdslave" };

bool providerInit (const clap_preset_discovery_provider* provider)
{
    const auto* indexer = static_cast<const clap_preset_discovery_indexer*> (provider->provider_data);
    const clap_preset_discovery_location location { CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT, "Factory",
                                                    CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr };
    return indexer->declare_location (indexer, &location);
}

void providerDestroy (const clap_preset_discovery_provider* provider) { delete provider; }

bool providerMetadata (const clap_preset_discovery_provider*, uint32_t kind, const char*, const clap_preset_discovery_metadata_receiver* r)
{
    if (kind != CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN)
        return false;
    const clap_universal_plugin_id plugin { "clap", descriptor.id };
    for (const auto& preset : presetTable)
    {
        if (! r->begin_preset (r, preset.name, preset.key))
            break;
        r->add_plugin_id (r, &plugin);
        r->set_flags (r, CLAP_PRESET_DISCOVERY_IS_FACTORY_CONTENT);
        r->add_creator (r, "hdslave");
    }
    return true;
}

const void* providerExtension (const clap_preset_discovery_provider*, const char*) { return nullptr; }

uint32_t presetFactoryCount (const clap_preset_discovery_factory*) { return 1; }
const clap_preset_discovery_provider_descriptor* presetFactoryDescriptor (const clap_preset_discovery_factory*, uint32_t index)
{
    return index == 0 ? &presetProviderDescriptor : nullptr;
}
const clap_preset_discovery_provider* presetFactoryCreate (const clap_preset_discovery_factory*, const clap_preset_discovery_indexer* indexer,
                                                           const char* id)
{
    if (indexer == nullptr || id == nullptr || std::strcmp (id, presetProviderDescriptor.id) != 0)
        return nullptr;
    return new (std::nothrow) clap_preset_discovery_provider { &presetProviderDescriptor, const_cast<clap_preset_discovery_indexer*> (indexer),
                                                               providerInit, providerDestroy, providerMetadata, providerExtension };
}

const clap_preset_discovery_factory presetFactory { presetFactoryCount, presetFactoryDescriptor, presetFactoryCreate };

bool entryInit ([[maybe_unused]] const char* path)
{
#ifdef FOUNDRY_WAVES
    sp16::WaveFiles::setRoot (path);
#endif
    (void) table(); // the parameter table, built here rather than on the audio thread
    return true;
}
void entryDeinit() {}
const void* entryFactory (const char* id)
{
    if (std::strcmp (id, CLAP_PLUGIN_FACTORY_ID) == 0) return &factory;
    if (std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID) == 0 || std::strcmp (id, CLAP_PRESET_DISCOVERY_FACTORY_ID_COMPAT) == 0)
        return &presetFactory;
    return nullptr;
}
} // namespace
} // namespace foundry

extern "C" CLAP_EXPORT const clap_plugin_entry clap_entry { CLAP_VERSION, foundry::entryInit, foundry::entryDeinit, foundry::entryFactory };
