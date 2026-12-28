// Included after Plugin. Screen input, drawing and the main-thread callback are
// serialized by the host. Only the callback reads a directory or decodes a WAV.
#pragma once

void closeBrowser (Plugin& p)
{
    p.preview.cancel();
    wavefile::release (p.trial.info.wave);
    p.trial = {};
    p.files.close();
    p.browse = Plugin::none;
    p.confirming = false;
    p.wheel = 0;
    p.fileError = nullptr;
}

void scrollFiles (Plugin& p, int delta)
{
    auto& f = p.files;
    const int first = *f.slots[p.screen.voice()].path ? -1 : 0;
    f.moveBar (f.bar + delta, first);
    p.confirming = false;
    p.preview.cancel();
}

bool fileInput (Plugin& p, const melodee_screen_input_t& input)
{
    auto& f = p.files;
    const bool step = input.kind == MELODEE_SCREEN_STEP;
    const bool push = input.kind == MELODEE_SCREEN_PUSH;
    const bool turn = input.kind == MELODEE_SCREEN_WHEEL;
    if (!push && !step && !turn) return false;
    const int limit = wavefile::Listing::most;
    const int delta = std::clamp (input.value, -limit, limit) * (input.shift ? f.rows : 1);
    if (p.browse == Plugin::listen || (turn && (p.browse == Plugin::confirm || p.browse == Plugin::clear)))
        p.browse = Plugin::none;
    if (p.browse != Plugin::none)
    {
        // The rack can deliver several gestures before servicing a callback.
        // Keep turns meant for a pending listing, never a second blind Push.
        if (step && (input.value < 0 || p.browse == Plugin::open))
        {
            p.browse = Plugin::none;
            p.wheel = 0;
            p.confirming = false;
        }
        else if (turn && (p.browse == Plugin::open || p.browse == Plugin::back || p.browse == Plugin::select))
            p.wheel = std::clamp (p.wheel + delta, -limit, limit);
    }
    else if (turn && f.open) scrollFiles (p, delta);
    else if (push)
    {
        if (!f.open) p.browse = Plugin::open;
        else if (f.bar < 0) p.browse = p.confirming ? Plugin::clear : Plugin::confirm;
        else if (f.bar < f.list.count) p.browse = Plugin::select;
    }
    else if (step && f.open)
    {
        if (p.confirming) p.confirming = false;
        else if (input.value < 0) p.browse = Plugin::back;
        else if (f.bar >= 0 && f.bar < f.list.count && !f.list.folder (f.bar)) p.browse = Plugin::listen;
        else p.browse = Plugin::close;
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
    const int turns = std::exchange (p.wheel, 0);
    auto& f = p.files;
    const int v = p.screen.voice();
    auto& slot = f.slots[v];
    p.screen.dirty = true;
    p.askPaint();
    if (action == Plugin::close) return closeBrowser (p);
    if (action == Plugin::open)
    {
        if (!*slot.path && *p.lastName && f.exists (f.where)) f.show (f.where, p.lastName);
        else f.browse (v);
        return scrollFiles (p, turns);
    }
    if (action == Plugin::back)
    {
        if (!f.back()) return closeBrowser (p);
        *p.lastName = 0;
        return scrollFiles (p, turns);
    }
    if (action == Plugin::confirm)
    {
        p.confirming = true;
        return;
    }
    bool first = false;
    if (action == Plugin::clear)
    {
        if (!p.confirming || !*slot.path) return;
        slot = {};
    }
    else
    {
        char path[wavefile::pathSize];
        if (!f.chosen (path))
        {
            p.fileError = "FILE PATH TOO LONG";
            return;
        }
        if (f.list.folder (f.bar))
        {
            f.show (path);
            *p.lastName = 0;
            return scrollFiles (p, turns);
        }
        if (!p.active)
        {
            p.fileError = "AUDIO NOT READY";
            return;
        }
        // Repeated Plus can reuse a preview. Read again on Push because a
        // replacement on the card can have the same size and modification time.
        auto& trial = p.trial;
        if (action != Plugin::listen || std::strcmp (trial.path, path) || !f.current (trial))
        {
            wavefile::release (trial.info.wave);
            trial = {};
            trial.status = f.read (path, v, trial.info);
            f.resampler = {};
            if (trial.status != WaveFiles::ready)
            {
                p.fileError = trial.status == WaveFiles::missing ? "FILE MISSING"
                            : trial.status == WaveFiles::noRoom ? "KIT FULL   8 MB LIMIT" : "UNSUPPORTED WAV";
                return;
            }
            std::snprintf (trial.path, sizeof trial.path, "%s", path);
        }
        if (action == Plugin::listen)
        {
            if (!p.preview.start (*trial.info.wave, f.rate)) p.fileError = "NO ROOM FOR PREVIEW";
            else if (p.host->request_process) p.host->request_process (p.host);
            return;
        }
        first = !*slot.path;
        slot = std::exchange (trial, WaveFiles::Slot {});
        std::snprintf (p.lastName, sizeof p.lastName, "%s", f.list.name (f.bar));
    }
    closeBrowser (p);
    p.screen.bank = p.screen.kitEnd(); // K1 now blends the chosen WAV with the drum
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

// The panel font has ASCII glyphs. Substitute once per unavailable glyph,
// keeping the distinguishing digits at the end of long sample names.
void fileLabel (const Paper& g, int x, int y, const char* text, uint32_t color, int columns)
{
    char label[wavefile::pathSize];
    int n = 0;
    for (auto* s = (const unsigned char*) text; *s && n < (int) sizeof label - 1; ++s)
        if ((*s & 0xc0) != 0x80) label[n++] = *s >= 32 && *s < 127 ? *s : '?';
    if (n > columns)
    {
        const int left = (columns - 3) / 2, right = columns - 3 - left;
        std::memcpy (label + left, "...", 3);
        std::memmove (label + left + 3, label + n - right, right);
        n = columns;
    }
    label[n] = 0;
    g.text (x, y, label, color);
}

void drawBrowser (const Plugin& p, const melodee_screen_frame_t& c)
{
    Paper g { c.pixels, c.stride };
    const auto& f = p.files;
    const auto& slot = f.slots[p.screen.voice()];
    const bool valid = f.bar >= 0 && f.bar < f.list.count;
    const bool folder = valid && f.list.folder (f.bar);
    const bool root = !std::strcmp (f.where, sp16::samplesFolder);
    constexpr auto acid = Screen::acid, paper = Screen::paper, night = Screen::night, quiet = Screen::quiet;
    constexpr auto dark = 0xff22343eu, amber = 0xffffbe79u;
    g.box (0, 0, 320, 218, night);
    g.box (0, 0, 320, 25, dark);
    g.box (6, 4, 36, 17, acid);
    char line[64];
    std::snprintf (line, sizeof line, "A%02d", p.screen.pad + 1);
    g.text (12, 6, line, night, 25, false, 8);
    g.text (51, 6, voiceSpecs[p.screen.voice()].name, paper, 155, true, 8);
    if (valid)
    {
        std::snprintf (line, sizeof line, "%d / %d", f.bar + 1, f.list.count);
        g.text (312 - 7 * int (std::strlen (line)), 7, line, quiet);
    }
    fileLabel (g, 9, 30, f.where, acid, 43);
    const int top = *slot.path && !f.top && f.bar < f.rows - 1 ? -1 : f.top;
    if (!f.list.count)
    {
        g.text (12, 83, f.readable ? "NO WAV FILES HERE" : "FOLDER UNAVAILABLE", paper);
        g.text (12, 103, root ? "ADD WAVS TO Melodee/Samples" : "PRESS - TO GO UP A FOLDER", acid);
    }
    for (int i = top; i < std::min (f.list.count, top + f.rows); ++i)
    {
        const int y = 52 + 22*(i - top);
        if (i == f.bar) g.box (5, y - 5, 310, 21, i < 0 ? amber : acid);
        else if ((i - top) % 2) g.box (5, y - 5, 310, 21, 0xff14222b);
        const auto color = i == f.bar ? night : paper;
        if (i < 0)
        {
            g.text (11, y, "CLEAR WAV", i == f.bar ? night : amber);
            fileLabel (g, 90, y, wavefile::nameOf (slot.path), color, 31);
            continue;
        }
        const char* name = f.list.name (i);
        const auto where = std::strlen (f.where);
        const bool assigned = !std::strncmp (slot.path, f.where, where) && slot.path[where] == '/'
            && !std::strcmp (slot.path + where + 1, name);
        if (assigned || f.list.folder (i)) g.text (11, y, assigned ? "*" : ">", i == f.bar ? night : acid);
        fileLabel (g, 26, y, name, color, 40);
    }
    const char* hint = f.list.limited ? "LIST LIMITED   SPLIT THIS FOLDER"
                     : *slot.path && !f.list.count ? "TURN LEFT TO CLEAR WAV"
                     : *slot.path ? "* LOADED    SHIFT + WHEEL JUMPS 5" : "WHEEL SELECT    SHIFT + WHEEL JUMPS 5";
    if (p.browse != Plugin::none) hint = "READING...";
    else if (p.fileError) hint = p.fileError;
    else if (p.confirming) hint = "CLEAR THIS DRUM?  FILE STAYS ON CARD";
    else if (f.bar < 0) hint = "REMOVE FROM THIS DRUM ONLY";
    else if (p.preview.sent)
    {
        const auto& info = p.trial.info;
        std::snprintf (line, sizeof line, "PREVIEW  %.2fs%s", info.seconds, info.cut ? "  TRIM" : "");
        hint = line;
        // The decoder already measured the outline. Show the full file
        // next to its duration without reading the card on a repaint.
        for (int i = 0; i < wavefile::outlineSize; i += 2)
        {
            const int high = std::max (int (info.high[i]), int (info.high[i+1])) / 13;
            const int low = std::min (int (info.low[i]), int (info.low[i+1])) / 13;
            g.box (188 + i/2, 170 - high, 1, high - low + 1, acid);
        }
    }
    g.text (9, 165, hint, p.fileError || p.confirming ? amber : quiet, 302);
    g.box (0, 185, 320, 33, dark);
    g.text (9, 196, p.confirming ? "- CANCEL" : root ? "- CLOSE" : "- BACK", paper);
    if (!p.confirming && valid && !folder) g.text (94, 196, "+ PREVIEW", paper);
    else if (!p.confirming && !root) g.text (94, 196, "+ CLOSE", paper);
    if (valid || f.bar < 0)
    {
        g.box (207, 190, 107, 22, f.bar < 0 ? amber : acid);
        g.text (217, 196, p.confirming ? "PUSH AGAIN" : f.bar < 0 ? "PUSH CLEAR" : folder ? "PUSH OPEN" : "PUSH LOAD", night, 90, true, 8);
    }
}

void drawFiles (const Plugin& p, const melodee_screen_frame_t& c)
{
    using sp16::WaveFiles;
    Paper g { c.pixels, c.stride };
    const auto& slot = p.files.slots[p.screen.voice()];
    g.box (5, 143, 310, 38, Screen::night);
    const char* warning = slot.status == WaveFiles::missing ? "MISSING" : slot.status == WaveFiles::noRoom ? "KIT FULL"
                        : slot.status == WaveFiles::unreadable ? "WAV ERROR" : slot.info.cut ? "10s TRIM" : nullptr;
    if (p.fileError || p.browse != Plugin::none)
        g.text (9, 146, p.fileError ? p.fileError : "READING...", Screen::paper);
    else if (*slot.path)
    {
        fileLabel (g, 9, 146, wavefile::nameOf (slot.path), Screen::paper, 32);
        char time[20];
        std::snprintf (time, sizeof time, "%.2fs", slot.info.seconds);
        g.text (247, 146, warning ? warning : time, warning ? 0xffffbe79 : Screen::quiet, 63);
    }
    else g.text (9, 146, "NO WAV    DRUM CIRCUIT ONLY", Screen::paper);
    const bool zero = *slot.path && p.values[paramIndex (voiceId (p.screen.voice(), V::waveMix))].load (std::memory_order_relaxed) == 0.f;
    const char* hint = zero ? (p.screen.bank == p.screen.kitEnd() ? "PUSH BROWSE    TURN K1 UP TO HEAR WAV" : "PUSH BROWSE    - FOR WAVE MIX")
                      : *slot.path ? "PUSH REPLACE / CLEAR    WHEEL DRUM" : "PUSH BROWSE    WHEEL CHANGE DRUM";
    g.text (9, 162, hint, Screen::acid, 301);
}
