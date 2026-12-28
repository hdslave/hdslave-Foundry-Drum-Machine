// Included after Plugin in foundry.cpp. Shared by both hardware editions.
#pragma once

// The drums' own files. The main thread reads and frees them, and the engine takes them over between two blocks.
void collectWaves (Plugin& p)
{
    for (auto& done : p.engine.retired)
        wavefile::release (done.exchange (nullptr, std::memory_order_acquire));
}
// A drum's next file, null for none. While the plug-in runs, `mainChanged` tells the engine to look.
void publishWave (Plugin& p, int v, const Wave* wave)
{
    auto& e = p.engine;
    if (p.active)
        wavefile::release (e.pending[v].exchange (wave ? wave : &noWave, std::memory_order_acq_rel));
    else
        wavefile::release (std::exchange (e.waves[v], wave));
}
// With the audio thread at rest: what was on its way arrives, and nothing plays any more.
void settleWaves (Plugin& p)
{
    auto& e = p.engine;
    collectWaves (p);
    for (auto& voice : e.voices) voice.file.stop();
    e.arriving = e.loaded = 0;
    e.handingOver = false;
    for (int v = 0; v < voiceCount; ++v)
    {
        wavefile::release (std::exchange (e.leaving[v], nullptr));
        if (const Wave* next = e.pending[v].exchange (nullptr, std::memory_order_acquire))
            wavefile::release (std::exchange (e.waves[v], next == &noWave ? nullptr : next));
        if (e.waves[v]) e.loaded |= 1u << v;
    }
}
// Before the first block: every file the state names is read, or known to be missing.
void activateWaves (Plugin& p, double rate)
{
    using sp16::WaveFiles;
    auto& f = p.files;
    const bool moved = f.rate != rate;
    f.rate = rate;
    for (int v = 0; moved && v < voiceCount; ++v)
        if (f.slots[v].status == WaveFiles::ready)
            publishWave (p, v, nullptr), f.slots[v].status = WaveFiles::waiting;
    for (int v = 0; v < voiceCount; ++v)
        if (auto& slot = f.slots[v]; *slot.path && slot.status != WaveFiles::ready)
        {
            slot.status = f.read (slot.path, v, slot.info);
            publishWave (p, v, slot.info.wave);
        }
    f.resampler = {};
    ++f.version;
    settleWaves (p);
    p.askPaint();
}

// A state's or a kit's files, read here and published with its values. A drum whose file has not changed keeps it.
struct WaveChange { const Wave* wave[voiceCount] {}; bool moved[voiceCount] {}; };
WaveChange readWaves (Plugin& p, const sp16::Paths* paths)
{
    using sp16::WaveFiles;
    WaveChange change;
    auto& f = p.files;
    collectWaves (p);
    auto path = [paths] (int v) { return paths ? paths->of[v] : ""; };
    for (int v = 0; v < voiceCount; ++v)
    {
        auto& slot = f.slots[v];
        change.moved[v] = std::strcmp (slot.path, path (v)) != 0 || (*slot.path && !f.current (slot));
        if (!change.moved[v]) continue;
        std::snprintf (slot.path, sizeof slot.path, "%s", path (v));
        slot.status = *slot.path ? WaveFiles::waiting : WaveFiles::none;
        slot.info = {};
    }
    for (int v = 0; p.active && v < voiceCount; ++v)
        if (auto& slot = f.slots[v]; change.moved[v] && *slot.path)
        {
            slot.status = f.read (slot.path, v, slot.info);
            change.wave[v] = slot.info.wave;
        }
    f.resampler = {};
    ++f.version;
    return change;
}
void publishWaves (Plugin& p, const WaveChange& change)
{
    for (int v = 0; v < voiceCount; ++v)
        if (change.moved[v]) publishWave (p, v, change.wave[v]);
}
