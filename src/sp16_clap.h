// Included after Plugin in foundry.cpp. All editor callbacks except the event drain
// and redraw request run on the host's main thread.
#pragma once

void initEditor (Plugin& p)
{
    auto ext = [&] (const char* id) { return p.host->get_extension (p.host, id); };
    const auto* d = static_cast<const sixteen_host_screen_t*> (ext (SIXTEEN_EXT_SCREEN_HOST));
    if (d && d->struct_size >= sizeof (*d) && d->version >= SIXTEEN_SCREEN_VERSION && d->request_redraw)
        p.display = d;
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

const clap_plugin_remote_controls remoteControls {
    [] (const clap_plugin*) -> uint32_t { return sp16::pages.second; },
    [] (const clap_plugin*, uint32_t i, clap_remote_controls_page* page) {
        if (!page || i >= sp16::pages.second) return false;
        const auto layout = sp16::pages.first[i];
        *page = {};
        page->page_id = layout.pageId();
        layout.title (page->page_name, sizeof page->page_name);
        std::snprintf (page->section_name, sizeof page->section_name, "%s",
                       layout.isMix() ? "Mixer" : layout.bank < sp16::Master ? voiceSpecs[layout.voice()].name : "Kit & FX");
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
}
void openScreen (const void* raw, uint16_t w, uint16_t h)
{
    auto& p = instance (raw);
    if (p.visible.load()) closeScreen (raw);
    auto& ed = p.editor;
    ed.w = w; ed.h = h; ed.full = true;
    ed.play = false; // Pad audition is opt-in each time the editor opens.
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
    uint32_t n = ed.render (*surface, force, rects, maxDirty, p.values, p.meter);
    if (ed.timer == CLAP_INVALID_ID && ed.moving) p.askPaint();
    return n;
}
bool turn (const void* raw, int32_t delta)
{
    if (!delta) return false;
    auto& p = instance (raw);
    finishEdit (p);
    p.editor.select ((p.editor.pad + delta%voiceCount + voiceCount) % voiceCount);
    suggest (p);
    return true;
}
bool pushSelector (const void* raw) { preview (instance (raw)); return true; }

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
