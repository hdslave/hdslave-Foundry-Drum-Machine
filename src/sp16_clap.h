// Included after Plugin in foundry.cpp. All editor callbacks except the event drain
// and redraw request run on the host's main thread.
#pragma once

// Build all the step masks at compile time. The host can ask between any two pad
// touches, including when the Key Map or Keys Voice just changed.
struct StepKeys
{
    uint64_t bits[2] {};
    constexpr void add (int key) { bits[key / 64] |= uint64_t (1) << (key % 64); }
};

struct StepMaps
{
    StepKeys banks[voiceCount], pads[voiceCount], gm[voiceCount], pitched, gmPitched;
    constexpr StepMaps()
    {
        for (int key = 0; key < 128; ++key)
        {
            banks[padSlot (key)].add (key);
            if (key >= 36 && key < 36 + voiceCount) pads[key - 36].add (key);
            else pitched.add (key);
            if (key >= 84) gmPitched.add (key);
        }
        for (int pad = 0; pad < voiceCount; ++pad)
            for (int key : voiceSpecs[padVoice[pad]].gm)
            {
                if (key < 0) break;
                gm[pad].add (key);
            }
    }
};

bool CLAP_ABI getStepFocus (const clap_plugin* plugin, sixteen_step_focus_t* out)
{
    auto& p = of (plugin);
    if (!out || out->struct_size < sizeof (*out) || !p.visible.load (std::memory_order_acquire)) return false;
    const auto value = [&] (clap_id id) { return p.values[paramIndex (id)].load (std::memory_order_relaxed); };
    const bool gm = value (M::keyMap) >= 0.5f;
    const int keys = (int) value (M::keysVoice);
    const int voice = p.editor.voice();
    // Space neighbouring drums apart in the host's sixteen-colour pad palette.
    static constexpr unsigned colours[voiceCount] = { 0, 9, 4, 12, 2, 7, 14, 10, 3, 8, 13, 5, 11, 1, 6, 15 };
    out->colour = colours[p.editor.pad];
    out->key = gm ? voiceSpecs[voice].gm[0] : 36 + p.editor.pad;
    static constexpr StepMaps maps {};
    const auto pad = p.editor.pad;
    const StepKeys* drum = &maps.banks[pad];
    if (gm) drum = &maps.gm[pad];
    else if (keys) drum = &maps.pads[pad];
    const auto& extra = gm ? maps.gmPitched : maps.pitched;
    const bool chromatic = keys == voice + 1;
    for (int i = 0; i < 2; ++i)
        out->keys[i] = drum->bits[i] | (chromatic ? extra.bits[i] : 0);
    return true;
}
const sixteen_plugin_step_focus_t stepFocus { sizeof (sixteen_plugin_step_focus_t), SIXTEEN_STEP_FOCUS_VERSION,
                                              getStepFocus };

void initEditor (Plugin& p)
{
    auto ext = [&] (const char* id) { return p.host->get_extension (p.host, id); };
    const auto* d = static_cast<const sixteen_host_screen_t*> (ext (SIXTEEN_EXT_SCREEN_HOST));
    if (d && d->struct_size >= sizeof (*d) && d->version >= SIXTEEN_SCREEN_VERSION && d->request_redraw)
        p.display = d;
    const auto* m = static_cast<const sixteen_host_sample_menu_t*> (ext (SIXTEEN_EXT_SAMPLE_MENU_HOST));
    if (m && m->struct_size >= sizeof (*m) && m->version >= SIXTEEN_SAMPLE_MENU_VERSION && m->open)
        p.menu = m;
    p.remote = static_cast<const clap_host_remote_controls*> (ext (CLAP_EXT_REMOTE_CONTROLS));
    if (!p.remote) p.remote = static_cast<const clap_host_remote_controls*> (ext (CLAP_EXT_REMOTE_CONTROLS_COMPAT));
    p.timers = static_cast<const clap_host_timer_support*> (ext (CLAP_EXT_TIMER_SUPPORT));
    p.hostParams = static_cast<const clap_host_params*> (ext (CLAP_EXT_PARAMS));
    p.hostState = static_cast<const clap_host_state*> (ext (CLAP_EXT_STATE));
}
void wakeEditor (Plugin& p)
{
    if (p.hostParams && p.hostParams->request_flush) p.hostParams->request_flush (p.host);
    if (p.active && p.host->request_process) p.host->request_process (p.host);
}
void editValue (Plugin& p, int axis, float v, bool final)
{
    auto& q = p.edits;
    const int i = paramIndex (q.ids[axis]);
    v = clampParam (table().rows[i], v);
    if (q.last[axis] == v || (!final && q.room() <= 2*q.open)) return;
    q.last[axis] = v;
    p.values[i].store (v, std::memory_order_relaxed);
    p.mainChanged.store (true, std::memory_order_release);
    q.push (q.ids[axis], CLAP_EVENT_PARAM_VALUE, v);
    q.changed = true;
}
void finishEdit (Plugin& p, bool mark = true)
{
    auto& ed = p.editor;
    // A momentary XY stroke owns its return points. A preset load supersedes both.
    if (mark && ed.spring && ed.drag == ed.xyDrag)
        for (int axis = 0; axis < 2; ++axis) editValue (p, axis, ed.home[axis], true);
    ed.drag = -1;
    ed.down = false;
    ed.press = ed.nothing;
    auto& q = p.edits;
    if (!q.open) return;
    for (unsigned i = 0; i < q.open; ++i) q.push (q.ids[i], CLAP_EVENT_PARAM_GESTURE_END);
    q.open = 0;
    if (mark && q.changed && p.hostState && p.hostState->mark_dirty) p.hostState->mark_dirty (p.host);
    q.changed = false;
    wakeEditor (p);
}
void suggest (Plugin& p)
{
    if (p.remote && p.remote->suggest_page) p.remote->suggest_page (p.host, p.editor.page().pageId());
}
void preview (Plugin& p)
{
    p.auditions.push (p.editor.voice());
    if (p.host->request_process) p.host->request_process (p.host);
}
Plugin& instance (const void* raw) { return of (static_cast<const clap_plugin*> (raw)); }

void filesChanged (Plugin& p)
{
    ++p.files.version;
    p.mainChanged.store (true, std::memory_order_release);
    if (p.hostState && p.hostState->mark_dirty) p.hostState->mark_dirty (p.host);
    wakeEditor (p);
    p.askPaint();
}
// Puts the file at `path` in drum `v`. Null, or why it cannot: then nothing changes.
const char* putFile (Plugin& p, int v, const char* path)
{
    using sp16::WaveFiles;
    auto& f = p.files;
    collectWaves (p);
    wavefile::Loaded info;
    const auto status = p.active ? f.read (path, v, info) : WaveFiles::waiting;
    const char* why = status == WaveFiles::missing ? "That file is gone" : status == WaveFiles::unreadable ? "Not a WAV it can play"
                    : status == WaveFiles::noRoom ? "No room, a kit holds 8 MB" : nullptr;
    if (why) return why;
    auto& slot = f.slots[v];
    // The first WAV replaces the drum sound. Reserve the complete Mix gesture
    // before publishing it so a full edit queue leaves the first load retryable.
    const auto mix = voiceId (v, V::waveMix);
    const bool raiseMix = slot.status == WaveFiles::none && p.values[paramIndex (mix)].load (std::memory_order_relaxed) == 0.0f;
    if (raiseMix)
    {
        finishEdit (p); // a finger may be on another control
        if (!p.edits.begin (p.values, mix))
        {
            wavefile::release (info.wave);
            return "Edits pending, try again";
        }
    }
    if (path != slot.path) std::snprintf (slot.path, sizeof slot.path, "%s", path);
    slot.status = status;
    slot.info = info;
    publishWave (p, v, info.wave);
    if (raiseMix)
    {
        editValue (p, 0, 1.0f, true);
        finishEdit (p);
    }
    filesChanged (p);
    return nullptr;
}
// The same for the drum on show, from the page: it says why not, and with PLAY on the drum sounds.
bool loadFile (Plugin& p, const char* path)
{
    auto& ed = p.editor;
    ed.notice = putFile (p, ed.voice(), path);
    if (ed.notice) ++p.files.version;
    else if (ed.play) preview (p);
    return !ed.notice;
}
// LOAD: the host's own sample menu, open on the drum's file. A host without one leaves it to the page's list.
void chooseFile (Plugin& p)
{
    auto& ed = p.editor;
    const int v = ed.voice();
    char place[2 * wavefile::pathSize];
    const bool has = *p.files.slots[v].path && p.files.full (place, p.files.slots[v].path);
    const sixteen_sample_request_t request { sizeof (request), SIXTEEN_SAMPLE_MENU_VERSION, (uint32_t) v,
                                             voiceSpecs[v].name, has ? place : nullptr, "wav" };
    ed.menuClosed = {};
    ed.keepPlay = p.menu && p.menu->open (p.host, &request);
    if (ed.keepPlay) return;
    p.files.browse (v);
    ed.full = true;
}
const sixteen_plugin_sample_menu_t sampleMenu {
    sizeof (sampleMenu), SIXTEEN_SAMPLE_MENU_VERSION,
    [] (const clap_plugin* plugin, uint32_t target, const char* path, char* reason, uint32_t size) {
        auto& p = of (plugin);
        char keep[wavefile::pathSize];
        const char* why = target >= (uint32_t) voiceCount || !path ? "No such drum"
                        : !wavefile::toStored (p.files.root(), path, keep) ? "Its name cannot be saved"
                        : putFile (p, (int) target, keep);
        if (why && reason && size) std::snprintf (reason, size, "%s", why);
        return !why;
    },
    [] (const clap_plugin* plugin, uint32_t) {
        auto& p = of (plugin);
        if (p.visible.load())
        {
            p.editor.keepPlay = false; // the page is back, or never went: its next opening starts afresh
            return;
        }
        p.editor.menuClosed = std::chrono::steady_clock::now();
        p.files.resampler = {}; // as when the page closes
    }
};
void clearFile (Plugin& p)
{
    const int v = p.editor.voice();
    if (p.files.slots[v].status == sp16::WaveFiles::none) return;
    collectWaves (p);
    p.files.slots[v] = {};
    publishWave (p, v, nullptr);
    filesChanged (p);
}
// The next file in the drum's folder, or the one before. Files it cannot play are passed over.
void stepFile (Plugin& p, int by)
{
    char folder[wavefile::pathSize], path[wavefile::pathSize], place[2 * wavefile::pathSize];
    const char* const file = p.files.slots[p.editor.voice()].path;
    if (!*file) return;
    const char* const name = wavefile::nameOf (file);
    std::snprintf (folder, sizeof folder, "%.*s", (int) (name - file), file); // up to its last slash, or nothing
    wavefile::Listing list;
    const int firstIdx = p.files.full (place, folder) && list.read (place) ? list.step (name, by) : -1;
    if (firstIdx < 0)
    {
        p.editor.notice = "No files in its folder";
        ++p.files.version;
        return;
    }
    for (int tries = 1; tries <= 16; ++tries)
    {
        const int idx = tries == 1 ? firstIdx : list.step (name, tries * by);
        if (tries > 1 && idx == firstIdx) return;
        const char* next = list.name (idx);
        const int n = std::snprintf (path, sizeof path, "%s%s", folder, next);
        if (std::strcmp (next, name) == 0 || n < 0 || (size_t) n >= sizeof path) return;
        if (loadFile (p, path)) return;
    }
}
// The row under the bar: a folder opens, a file goes into the drum.
void chooseRow (Plugin& p)
{
    auto& f = p.files;
    char path[wavefile::pathSize];
    if (!f.chosen (path)) return;
    if (f.list.folder (f.bar)) f.show (path);
    else if (loadFile (p, path)) f.close();
}
void leaveList (Plugin& p)
{
    if (p.files.open) p.files.close();
    if (p.editor.notice)
        p.editor.notice = nullptr, ++p.files.version;
    p.editor.full = true;
}
int waveTarget (const Plugin& p, int x, int y)
{
    using E = sp16::Editor;
    if (x < E::split) return E::nothing;
    const auto& f = p.files;
    if (!f.open)
    {
        if (x < E::modelX || y < E::padTop || y >= E::controlsY) return E::nothing;
        const int key = E::waveKeys.slot (x) + 2 * std::min (1, (y - E::padTop) / (E::waveKeyH + E::gap));
        if (key != E::Load && f.slots[p.editor.voice()].status == sp16::WaveFiles::none) return E::nothing;
        return key;
    }
    if (y < E::padTop) return x >= E::listCancel ? E::Cancel : x >= E::listBack ? E::Back : E::nothing;
    const int row = f.top + (y - E::padTop) / E::listRow;
    if (row >= f.list.count || row >= f.top + f.rows) return E::nothing;
    return E::Entry + row;
}
// A key or a row acts when the finger lifts, on the one it came down on. A finger drifts, so up to `listTurn` pixels
// away still counts. Further up or down it turns the list.
void movePress (Plugin& p, int x, int y, bool up)
{
    using E = sp16::Editor;
    auto& ed = p.editor;
    auto& f = p.files;
    const int dx = x - ed.originX, dy = ed.originY - y, press = ed.press;
    if (press >= E::Entry && std::abs (dy) > E::listTurn && !ed.dragging) ed.dragging = true, ++f.version;
    if (ed.dragging) f.scroll (ed.pressTop + (dy + (dy < 0 ? -E::listRow : E::listRow) / 2) / E::listRow);
    if (!up) return;
    const bool tap = !ed.dragging && (waveTarget (p, x, y) == press || std::max (std::abs (dx), std::abs (dy)) <= E::listTurn);
    ed.press = E::nothing;
    ed.down = ed.dragging = false;
    if (!tap) return;
    switch (press)
    {
        case E::Load: chooseFile (p); break;
        case E::Clear: clearFile (p); break;
        case E::Previous: stepFile (p, -1); break;
        case E::Next: stepFile (p, 1); break;
        case E::Back: if (!f.back()) leaveList (p); break;
        case E::Cancel: leaveList (p); break;
        default:
            if (press - E::Entry != f.bar) f.moveBar (press - E::Entry);
            else chooseRow (p);
            if (!f.open) ed.full = true;
    }
}

const clap_plugin_remote_controls remoteControls {
    [] (const clap_plugin*) -> uint32_t { return sp16::pages.second; },
    [] (const clap_plugin*, uint32_t i, clap_remote_controls_page* page) {
        if (!page || i >= sp16::pages.second) return false;
        const auto layout = sp16::pages.first[i];
        *page = {};
        page->page_id = layout.pageId();
        layout.title (page->page_name, sizeof page->page_name);
        std::snprintf (page->section_name, sizeof page->section_name, "%s",
                       layout.isMix() ? "Mixer" : layout.isVoice() ? voiceSpecs[layout.voice()].name : "Kit & FX");
        const auto ids = layout.ids();
        std::copy (ids.begin(), ids.end(), page->param_ids);
        page->param_ids[6] = page->param_ids[7] = CLAP_INVALID_ID;
        return true;
    }
};
const clap_plugin_timer_support timerSupport {
    [] (const clap_plugin* plugin, clap_id id) {
        auto& p = of (plugin);
        if (p.editor.timer == id && p.editor.moving) p.askPaint();
    }
};
void closeScreen (const void* raw)
{
    auto& p = instance (raw);
    p.visible.store (false, std::memory_order_release);
    finishEdit (p);
    auto& ed = p.editor;
    if (ed.timer != CLAP_INVALID_ID) p.timers->unregister_timer (p.host, ed.timer);
    ed.timer = CLAP_INVALID_ID;
    ed.moving = false;
    ed.smallCanvas.reset();
    leaveList (p);
    p.files.resampler = {};
}
void openScreen (const void* raw, uint16_t w, uint16_t h)
{
    auto& p = instance (raw);
    if (p.visible.load()) closeScreen (raw);
    auto& ed = p.editor;
    ed.w = w; ed.h = h; ed.full = true;
    // Pad audition is opt-in each time the editor opens. Coming straight back from the sample menu is not an opening.
    using Clock = std::chrono::steady_clock;
    ed.play = ed.play && ed.keepPlay
              && (ed.menuClosed == Clock::time_point {} || Clock::now() - ed.menuClosed < std::chrono::seconds (1));
    ed.keepPlay = false;
    if (w != ed.width || h != ed.height)
        ed.smallCanvas.reset (new (std::nothrow) uint32_t[ed.width*ed.height]);
    ed.seen = p.meter.end.load (std::memory_order_acquire);
    ed.stamp = p.meter.latestMs.load (std::memory_order_relaxed);
    ed.hasHistory = false;
    if (p.display && p.timers && p.timers->register_timer && p.timers->unregister_timer
        && !p.timers->register_timer (p.host, 40, &ed.timer))
        ed.timer = CLAP_INVALID_ID;
    p.paintPending.store (false, std::memory_order_release);
    p.visible.store (true, std::memory_order_release);
    suggest (p);
    p.askPaint();
}

uint32_t renderScreen (const void* raw, const sixteen_screen_surface_t* surface, bool force,
                       sixteen_screen_rect_t* rects, uint32_t maxDirty)
{
    if (!surface || surface->struct_size < sizeof (*surface) || surface->version < SIXTEEN_SCREEN_VERSION
        || !rects || !maxDirty) return 0;
    auto& p = instance (raw);
    p.paintPending.exchange (false, std::memory_order_acq_rel);
    auto& ed = p.editor;
    uint32_t n = ed.render (*surface, force, rects, maxDirty, p.values, p.meter, p.files);
    if (ed.timer == CLAP_INVALID_ID && ed.moving) p.askPaint();
    return n;
}
bool turn (const void* raw, int32_t delta)
{
    if (!delta) return false;
    auto& p = instance (raw);
    finishEdit (p);
    if (p.editor.notice)
        p.editor.notice = nullptr, ++p.files.version;
    if (p.files.open)
    {
        const int limit = wavefile::Listing::most;
        p.files.moveBar (p.files.bar + std::clamp (delta, -limit, limit));
        return true;
    }
    p.editor.select ((p.editor.pad + delta%voiceCount + voiceCount) % voiceCount);
    suggest (p);
    return true;
}
bool pushSelector (const void* raw)
{
    auto& p = instance (raw);
    if (!p.files.open)
    {
        preview (p);
        return true;
    }
    if (p.editor.notice)
        p.editor.notice = nullptr, ++p.files.version;
    chooseRow (p);
    if (!p.files.open) p.editor.full = true;
    return true;
}

bool touch (const void* raw, int32_t phase, int32_t sx, int32_t sy)
{
    using E = sp16::Editor;
    auto& p = instance (raw);
    auto& ed = p.editor;
    if (!ed.w || !ed.h || phase < 0 || phase > 2) return false;
    const int x = std::clamp<int> (sx, 0, ed.w-1)*E::width/ed.w;
    const int y = std::clamp<int> (sy, 0, ed.h-1)*E::height/ed.h;
    const bool up = phase == SIXTEEN_TOUCH_UP;
    if (phase == SIXTEEN_TOUCH_DOWN)
    {
        finishEdit (p);
        ed.originX = x; ed.originY = y; ed.direction = 0;
        if (ed.notice)
            ed.notice = nullptr, ++p.files.version, p.askPaint();
        // Keep the touched slot for the entire stroke, even after leaving its bounds.
        auto grab = [&] (int slot) {
            if (!p.edits.begin (p.values, ed.page().ids()[slot])) return false;
            ed.drag = slot;
            ed.originValue = p.edits.last[0];
            return true;
        };
        if (y < E::subY)
        {
            if (x < E::tabsX) return false;
            leaveList (p);
            ed.group = E::tabs.slot (x);
            ed.full = true;
            suggest (p);
        }
        else if (x < E::split)
        {
            if (y < E::padTop)
            {
                if (x < 200) return false;
                ed.play = !ed.play;
                ed.full = true;
            }
            else
            {
                int col = std::clamp ((x-3)/E::padW, 0, 3), row = std::min (3, (y-E::padTop)/E::padH);
                ed.select (col+4*(3-row));
                if (ed.play) preview (p);
                suggest (p);
            }
        }
        else if (p.files.open || (ed.page().bank == sp16::Wave && y >= E::padTop && y < E::controlsY))
        {
            ed.press = waveTarget (p, x, y);
            if (ed.press == E::nothing) return false;
            ed.pressTop = p.files.top;
            ed.dragging = false;
        }
        else if (y < E::padTop)
        {
            const int n = ed.subCount();
            const int tab = E::Row { E::split, n }.slot (x);
            if (ed.group != sp16::Live) ed.selected[ed.group] = ed.subBank (tab);
            else if (tab == sp16::pairCount) ed.spring = !ed.spring;
            else ed.pair = tab;
            ed.full = true;
            suggest (p);
        }
        else if (ed.group == sp16::Live)
        {
            if (x >= E::split+E::liveW) return false;
            const auto& pair = sp16::pairs[ed.pair];
            if (y < E::livePadTop)
            {
                // The two readouts edit a single parameter. Only the XY surface springs back.
                if (!grab (x < E::liveMid ? pair.x : pair.y)) return false;
            }
            else
            {
                const auto ids = ed.page().ids();
                if (!p.edits.begin (p.values, ids[pair.x], ids[pair.y])) return false;
                ed.home[0] = p.edits.last[0]; ed.home[1] = p.edits.last[1];
                ed.drag = E::xyDrag;
            }
        }
        else if (ed.group == sp16::Mixer)
        {
            const int col = E::mixer.slot (x);
            const int row = std::min (3, (y-E::padTop)/E::padH);
            const int index = col+4*(3-row);
            ed.select (index); // A mix cell selects silently, even in PLAY mode.
            ed.drag = index;
            suggest (p);
        }
        else if (y < E::controlsY)
        {
            if (x < E::modelX || y >= E::padTop+40) return false;
            if (!p.edits.begin (p.values, voiceId (ed.voice(), V::model))) return false;
            editValue (p, 0, float (E::models.slot (x)), true);
            finishEdit (p);
        }
        else
        {
            const int pos = E::strips.slot (x) + 3*std::min (1, (y-E::controlsY)/E::stripH);
            if (!grab (pos)) return false;
        }
        ed.down = true;
    }
    if (!ed.down) return false;
    if (ed.press != E::nothing)
    {
        movePress (p, x, y, up);
        return true;
    }
    if (ed.drag == E::xyDrag)
    {
        if (!up || !ed.spring)
        {
            const auto& info = table().rows[paramIndex (p.edits.ids[0])];
            float horizontal = info.min + (info.max-info.min)*(x-E::xyX)/(E::xyW-1);
            if (info.unit == Unit::semitones && std::abs (horizontal) < 0.5f) horizontal = 0;
            editValue (p, 0, horizontal, up);
            editValue (p, 1, 1-(y-E::xyY)/float (E::xyH-1), up);
        }
    }
    else if (ed.drag >= 0)
    {
        const int dx = x-ed.originX, dy = ed.originY-y;
        if (!ed.direction && std::max (std::abs (dx), std::abs (dy)) > 3)
            ed.direction = std::abs (dy) > std::abs (dx) ? 2 : 1;
        // A mixer tap only changes focus. Don't wake audio or start automation
        // unless the finger actually moves beyond the drag threshold.
        if (ed.group == sp16::Mixer && !p.edits.open)
        {
            if (!ed.direction || !p.edits.begin (p.values, ed.page().mixId (ed.drag)))
            {
                if (up) finishEdit (p);
                return true;
            }
            ed.originValue = p.edits.last[0];
        }
        const auto& info = table().rows[paramIndex (p.edits.ids[0])];
        if (ed.direction)
        {
            const int distance = ed.direction == 2 ? dy : dx;
            const float step = info.kind == Kind::choice ? 1.0f/14 : (info.max-info.min)/145;
            editValue (p, 0, ed.originValue+distance*step, up);
        }
        else if (up && info.kind == Kind::choice)
            editValue (p, 0, ed.originValue >= info.max ? info.min : ed.originValue+1, true);
    }
    if (up) finishEdit (p);
    else if (p.edits.open) wakeEditor (p);
    return true;
}

const sixteen_plugin_screen_t screen2 {
    sizeof (sixteen_plugin_screen_t), SIXTEEN_SCREEN_VERSION,
    [] (const void*, uint16_t* w, uint16_t* h) { *w = sp16::Editor::width; *h = sp16::Editor::height; return true; },
    openScreen, closeScreen, renderScreen, touch, turn, pushSelector
};
const sixteen_plugin_screen_v1_t screen1 {
    [] (const void* raw) { openScreen (raw, sp16::Editor::width, sp16::Editor::height); }, closeScreen,
    [] (const void* raw, const sixteen_screen_surface_v1_t* s, bool force) {
        if (!s) return false;
        sixteen_screen_surface_t v2 { sizeof v2, SIXTEEN_SCREEN_VERSION, s->pixels, s->width, s->height, s->stride, 0, s->now_ms };
        sixteen_screen_rect_t rect {};
        return renderScreen (raw, &v2, force, &rect, 1) > 0;
    },
    touch, turn, pushSelector,
    [] (const void* raw, uint32_t* knobs, char* title) {
        const auto page = instance (raw).editor.page();
        auto ids = page.ids();
        std::copy (ids.begin(), ids.end(), knobs);
        page.title (title, SIXTEEN_SCREEN_V1_TAB_NAME_SIZE);
        return true;
    }
};
