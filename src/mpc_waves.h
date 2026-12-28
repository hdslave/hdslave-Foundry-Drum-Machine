// Included after Plugin. The page queues one action. Only the main-thread
// callback opens directories, reads files or releases the old sample.
#pragma once

bool fileInput (Plugin& p, const melodee_screen_input_t& input)
{
    auto& f = p.files;
    if (p.browse != Plugin::none) return true;
    if (input.kind == MELODEE_SCREEN_PUSH)
        p.browse = !f.open ? Plugin::open : f.bar < 0 ? Plugin::clear : Plugin::select;
    else if (f.open && input.kind == MELODEE_SCREEN_WHEEL)
    {
        // Shift + Push belongs to the host. A virtual first row removes
        // the file even if its folder has gone missing or is now empty.
        const int first = *f.slots[p.screen.voice()].path ? -1 : 0;
        const int to = (int) std::clamp<int64_t> ((int64_t) f.bar + input.value, first, f.list.count);
        f.moveBar (to, first);
    }
    else if (f.open && input.kind == MELODEE_SCREEN_STEP)
    {
        if (input.value < 0) p.browse = Plugin::back;
        else f.close();
    }
    else return false;
    p.fileError = nullptr;
    if (p.browse != Plugin::none)
    {
        if (p.host->request_callback) p.host->request_callback (p.host);
        else p.browse = Plugin::none, p.fileError = "FILE BROWSER UNAVAILABLE";
    }
    p.screen.dirty = true;
    p.askPaint();
    return true;
}

void browseFiles (Plugin& p)
{
    using sp16::WaveFiles;
    const auto action = std::exchange (p.browse, Plugin::none);
    if (action == Plugin::none) return;
    auto& f = p.files;
    const int v = p.screen.voice();
    auto& slot = f.slots[v];
    p.screen.dirty = true;
    p.askPaint();
    if (action == Plugin::open) return f.browse (v);
    if (action == Plugin::back)
    {
        if (!f.back()) f.close();
        return;
    }
    bool first = false;
    if (action == Plugin::clear)
    {
        if (!*slot.path) return;
        slot = {};
        f.close();
    }
    else
    {
        char path[wavefile::pathSize];
        if (!f.chosen (path))
        {
            if (f.list.count) p.fileError = "FILE PATH TOO LONG";
            return;
        }
        if (f.list.folder (f.bar)) return f.show (path);
        wavefile::Loaded info {};
        const auto status = p.active ? f.read (path, v, info) : WaveFiles::waiting;
        f.resampler = {};
        if (status != WaveFiles::ready && status != WaveFiles::waiting)
        {
            p.fileError = status == WaveFiles::missing ? "FILE MISSING"
                        : status == WaveFiles::noRoom ? "KIT FULL   8 MB LIMIT" : "UNSUPPORTED WAV";
            return;
        }
        first = !*slot.path;
        std::snprintf (slot.path, sizeof slot.path, "%s", path);
        slot.info = info;
        slot.status = status;
        f.close();
    }
    // The first file starts at full mix. Replacing it preserves the player's mix.
    const int mix = paramIndex (voiceId (v, V::waveMix));
    p.generation().fetch_add (1, std::memory_order_acq_rel);
    publishWave (p, v, slot.info.wave);
    const bool change = first && p.values[mix].load (std::memory_order_relaxed) == 0.f;
    if (change) p.values[mix].store (1.f, std::memory_order_relaxed);
    p.generation().fetch_add (1, std::memory_order_release);
    p.mainChanged.store (true, std::memory_order_release);
    if (change)
        if (auto* params = static_cast<const clap_host_params*> (p.host->get_extension (p.host, CLAP_EXT_PARAMS)))
            if (params->rescan) params->rescan (p.host, CLAP_PARAM_RESCAN_VALUES);
    if (auto* state = static_cast<const clap_host_state*> (p.host->get_extension (p.host, CLAP_EXT_STATE)))
        if (state->mark_dirty) state->mark_dirty (p.host);
    if (p.host->request_process) p.host->request_process (p.host);
}

void drawFiles (const Plugin& p, const melodee_screen_frame_t& c)
{
    Paper g { c.pixels, c.stride };
    const auto& f = p.files;
    const auto& slot = f.slots[p.screen.voice()];
    const char* name = std::strrchr (slot.path, '/');
    g.box (5, 143, 310, 38, Screen::night);
    const char* status = slot.status == sp16::WaveFiles::missing ? "FILE MISSING"
        : slot.status == sp16::WaveFiles::noRoom ? "KIT FULL" : slot.status == sp16::WaveFiles::unreadable ? "WAV ERROR"
        : name ? name + 1 : "NO WAV";
    g.text (9, 146, p.fileError ? p.fileError : p.browse != Plugin::none ? "READING..." : status, Screen::paper, 300);
    g.text (9, 162, f.open ? "PUSH SELECT    - BACK    + CLOSE"
                           : *slot.path ? "PUSH BROWSE   CLEAR WAV AT TOP" : "PUSH BROWSE", Screen::acid, 300);
    if (!f.open) return;
    g.box (5, 4, 310, 139, Screen::night);
    g.text (10, 10, f.where, Screen::acid, 298);
    const int top = *slot.path && !f.top && f.bar < f.rows - 1 ? -1 : f.top;
    if (!f.list.count)
        g.text (10, top < 0 ? 58 : 37, f.readable ? "NO WAV FILES" : "SAMPLES FOLDER UNAVAILABLE", Screen::paper, 298);
    for (int i = top; i < std::min (f.list.count, top + f.rows); ++i)
    {
        const int y = 33 + 21*(i - top);
        if (i == f.bar) g.box (8, y-4, 304, 18, Screen::acid);
        const auto color = i == f.bar ? Screen::night : Screen::paper;
        if (i < 0)
        {
            g.text (12, y, "CLEAR WAV", color);
            continue;
        }
        if (f.list.folder (i)) g.text (12, y, ">", color);
        g.text (25, y, f.list.name (i), color, 282);
    }
}
