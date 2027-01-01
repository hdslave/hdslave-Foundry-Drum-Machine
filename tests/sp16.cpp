// Test the actual .clap with a small host. No link to the plug-in implementation.
#include "../src/engine.h"
#include "../src/params.h"
#include "../src/sp16.h"
#include "wav.h"
#include "screen-art.h"
#include "sp16-art.h"
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/step-focus.h>
#include <sixteen/screen-v1.h>
#include <algorithm>
#include <array>
#include <atomic>
#include <dlfcn.h>
#include <pthread.h>
#include <set>
#include <string>
#include <utility>
#include <vector>
#include <sys/stat.h>

namespace
{
using namespace foundry;
#define CHECK(x) do { if (!(x)) { std::fprintf (stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); std::exit (1); } } while (0)
std::atomic<int> wakes { 0 }, paints { 0 }, flushes { 0 }, marks { 0 }, timers { 0 }, callbacks { 0 };
clap_id pageId = CLAP_INVALID_ID;
// The host's own sample menu, as DriftOS has it: what it was asked, and whether it opens.
struct Menu { bool offered = false, opens = true; int asked = 0; uint32_t target = 0; std::string label, current, types; } menu;
const void* extension (const clap_host*, const char* id)
{
    static const sixteen_host_sample_menu_t samples { sizeof samples, SIXTEEN_SAMPLE_MENU_VERSION,
        [] (const clap_host*, const sixteen_sample_request_t* r) {
            CHECK (r && r->struct_size == sizeof *r && r->version == SIXTEEN_SAMPLE_MENU_VERSION);
            ++menu.asked;
            menu.target = r->target;
            menu.label = r->label ? r->label : "";
            menu.current = r->current ? r->current : "";
            menu.types = r->types ? r->types : "";
            return menu.opens;
        } };
    static const clap_host_remote_controls remote { nullptr, [] (const clap_host*, clap_id page) { pageId = page; } };
    static const clap_host_params params { [] (const clap_host*, uint32_t) {}, nullptr, [] (const clap_host*) { ++flushes; } };
    static const clap_host_state state { [] (const clap_host*) { ++marks; } };
    static const sixteen_host_screen_t display { sizeof display, SIXTEEN_SCREEN_VERSION, [] (const void*) { ++paints; } };
    static const clap_host_timer_support timer {
        [] (const clap_host*, uint32_t, clap_id* t) { *t = 42; ++timers; return true; },
        [] (const clap_host*, clap_id t) { CHECK (t == 42); --timers; return true; }
    };
    if (!std::strcmp (id, CLAP_EXT_REMOTE_CONTROLS)) return &remote;
    if (!std::strcmp (id, CLAP_EXT_PARAMS)) return &params;
    if (!std::strcmp (id, CLAP_EXT_STATE)) return &state;
    if (!std::strcmp (id, SIXTEEN_EXT_SCREEN_HOST)) return &display;
    if (menu.offered && !std::strcmp (id, SIXTEEN_EXT_SAMPLE_MENU_HOST)) return &samples;
    if (!std::strcmp (id, CLAP_EXT_TIMER_SUPPORT)) return &timer;
    return nullptr;
}
const clap_host host { CLAP_VERSION, nullptr, "Foundry test", "tests", "", "1", extension,
                       [] (const clap_host*) {}, [] (const clap_host*) { ++wakes; }, [] (const clap_host*) { ++callbacks; } };

struct Inputs
{
    std::vector<const clap_event_header*> entries;
    clap_input_events in { this,
        [] (const clap_input_events* e) { return (uint32_t) static_cast<Inputs*> (e->ctx)->entries.size(); },
        [] (const clap_input_events* e, uint32_t i) { return static_cast<Inputs*> (e->ctx)->entries[i]; } };
};

struct Output
{
    std::set<clap_id> open;
    std::vector<clap_id> changes;
    unsigned room = 10000;
    clap_output_events events { this, [] (const clap_output_events* out, const clap_event_header* e) {
        auto& self = *static_cast<Output*> (out->ctx);
        if (!self.room) return false;
        --self.room;
        CHECK (!e->time && !e->space_id);
        if (e->type == CLAP_EVENT_PARAM_VALUE)
        {
            auto& v = *reinterpret_cast<const clap_event_param_value*> (e);
            CHECK (self.open.count (v.param_id) && v.note_id == -1 && v.key == -1);
            self.changes.push_back (v.param_id);
        }
        else
        {
            auto id = reinterpret_cast<const clap_event_param_gesture*> (e)->param_id;
            if (e->type == CLAP_EVENT_PARAM_GESTURE_BEGIN) CHECK (self.open.insert (id).second);
            else CHECK (e->type == CLAP_EVENT_PARAM_GESTURE_END && self.open.erase (id));
        }
        return true;
    } };
};

clap_event_note note (int key, int id, uint16_t type = CLAP_EVENT_NOTE_ON, int channel = 0)
{
    return { { sizeof (clap_event_note), 0, 0, type, 0 }, id, 0, (int16_t) channel, (int16_t) key, 0.9 };
}

struct Host
{
    const clap_plugin* p;
    const clap_plugin_params* params;
    const sixteen_plugin_screen_t* screen;
    const sixteen_plugin_screen_v1_t* legacy;
    const clap_plugin_remote_controls* pages;
    Output output;
    std::vector<float> audio[2];
    float keyPeak = 0;
    bool started = false;
    // A host that has a state to load activates the plug-in after it.
    explicit Host (const clap_plugin_factory* f, bool run = true)
    {
        p = f->create_plugin (f, &host, "com.hdslave.foundry");
        CHECK (p && p->init (p));
        params = static_cast<const clap_plugin_params*> (p->get_extension (p, CLAP_EXT_PARAMS));
        screen = static_cast<const sixteen_plugin_screen_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN));
        legacy = static_cast<const sixteen_plugin_screen_v1_t*> (p->get_extension (p, SIXTEEN_EXT_SCREEN_V1));
        pages = static_cast<const clap_plugin_remote_controls*> (p->get_extension (p, CLAP_EXT_REMOTE_CONTROLS));
        CHECK (params && screen && legacy && pages);
        if (run) start();
    }
    ~Host() { if (started) stop(); p->destroy (p); }
    void start (double rate = 44100)
    {
        CHECK (!started && p->activate (p, rate, 1, 64) && p->start_processing (p));
        started = true;
    }
    void stop() { p->stop_processing (p); p->deactivate (p); started = false; }
    double get (clap_id id)
    {
        double v;
        CHECK (params->get_value (p, id, &v));
        return v;
    }
    void set (clap_id id, double value)
    {
        clap_event_param_value v {};
        v.header = { sizeof v, 0, 0, CLAP_EVENT_PARAM_VALUE, 0 };
        v.note_id = v.port_index = v.key = v.channel = -1;
        v.param_id = id; v.value = value;
        Inputs input;
        input.entries.push_back (&v.header);
        params->flush (p, &input.in, &output.events);
    }
    void preset (const char* key)
    {
        auto* load = static_cast<const clap_plugin_preset_load*> (p->get_extension (p, CLAP_EXT_PRESET_LOAD));
        CHECK (load && load->from_location (p, CLAP_PRESET_DISCOVERY_LOCATION_PLUGIN, nullptr, key));
    }
    double block (int n = 64, std::initializer_list<clap_event_note> notes = {}, const clap_event_header* control = nullptr)
    {
        Inputs input;
        if (control) input.entries.push_back (control);
        for (const auto& e : notes) input.entries.push_back (&e.header);
        float l[64] {}, r[64] {}, keyL[64] {}, keyR[64] {};
        float* mix[] = {l,r}, *side[] = {keyL,keyR};
        clap_audio_buffer ports[2] {};
        ports[0].data32 = mix; ports[1].data32 = side;
        ports[0].channel_count = ports[1].channel_count = 2;
        clap_event_transport tr {};
        tr.header = { sizeof tr, 0, 0, CLAP_EVENT_TRANSPORT, 0 };
        tr.flags = CLAP_TRANSPORT_HAS_TEMPO | CLAP_TRANSPORT_HAS_BEATS_TIMELINE | CLAP_TRANSPORT_HAS_TIME_SIGNATURE;
        tr.tempo = 120; tr.tsig_num = tr.tsig_denom = 4;
        clap_process run {};
        run.steady_time = audio[0].size(); run.frames_count = n; run.transport = &tr;
        run.audio_outputs = ports; run.audio_outputs_count = 2;
        run.in_events = &input.in; run.out_events = &output.events;
        CHECK (p->process (p, &run) != CLAP_PROCESS_ERROR);
        float peak = 0;
        keyPeak = 0;
        for (int i = 0; i < n; ++i)
        {
            CHECK (std::isfinite (l[i]) && std::isfinite (r[i]) && keyL[i] == keyR[i]);
            keyPeak = std::max (keyPeak, std::abs (keyL[i]));
            peak = std::max ({ peak, std::abs (l[i]), std::abs (r[i]) });
        }
        audio[0].insert (audio[0].end(), l, l+n);
        audio[1].insert (audio[1].end(), r, r+n);
        return peak;
    }
    void tap (int x, int y)
    {
        CHECK (screen->touch (p, 0, x, y) && screen->touch (p, 2, x, y));
    }
    void dump (const std::string& file, int w = 780, int h = 285, uint32_t time = 10000)
    {
        const int stride = w+7;
        std::vector<uint32_t> pixels (stride*h, 0x12345678);
        sixteen_screen_surface_t s { sizeof s, 2, pixels.data(), (uint16_t) w, (uint16_t) h, (uint16_t) stride, 0, time };
        sixteen_screen_rect_t dirty {};
        CHECK (!screen->render (p, &s, true, &dirty, 0) && pixels[0] == 0x12345678);
        CHECK (screen->render (p, &s, true, &dirty, 1) == 1 && dirty.width == w && dirty.height == h);
        FILE* f = std::fopen (file.c_str(), "wb");
        CHECK (f);
        std::fprintf (f, "P6\n%d %d\n255\n", w, h);
        for (int y = 0; y < h; ++y)
        {
            for (int x = 0; x < w; ++x)
            {
                auto pixel = pixels[y*stride+x];
                CHECK (pixel >> 24 == 255);
                for (int shift : {16,8,0}) std::fputc ((pixel >> shift)&255, f);
            }
            for (int i = w; i < stride; ++i) CHECK (pixels[y*stride+i] == 0x12345678);
        }
        std::fclose (f);
        CHECK (!screen->render (p, &s, false, &dirty, 1));
    }
};

// Check the whole asset, including the orbit, and the seam before the first tab.
void checkHeader (const sixteen_screen_surface_t& s)
{
    for (int y = 0; y < 40; ++y)
    {
        const auto* row = s.pixels + y*s.stride;
        CHECK (std::equal (row, row+320, sp16::skin::wordmark[y]));
        CHECK (row[320] == 0xff0c1318);
    }
    for (int x = 0; x < 320; ++x) CHECK (s.pixels[40*s.stride+x] == 0xff0c1318);
}

std::vector<uint32_t> pixels (Host& h)
{
    std::vector<uint32_t> image (780*285);
    sixteen_screen_surface_t s { sizeof s, 2, image.data(), 780, 285, 780, 0, 10000 };
    sixteen_screen_rect_t dirty {};
    CHECK (h.screen->render (h.p, &s, true, &dirty, 1) == 1);
    return image;
}
// The bass drum's WAVE page, the last of its five.
void openWaves (Host& h)
{
    h.tap (35, 248);
    h.tap (350, 20);
    h.tap (728, 60);
    CHECK (pageId == 0x109);
}

#include "sp16_waves.h"

void stepFocus (const clap_plugin_factory* f)
{
    Host h (f);
    const auto* focus = static_cast<const sixteen_plugin_step_focus_t*> (
        h.p->get_extension (h.p, SIXTEEN_EXT_STEP_FOCUS));
    CHECK (focus && focus->version == SIXTEEN_STEP_FOCUS_VERSION && focus->struct_size >= sizeof (*focus));
    sixteen_step_focus_t part {};
    part.struct_size = sizeof part;
    auto read = [&] { return focus->get (h.p, &part); };
    auto matches = [&] (int k) { return (part.keys[k/64] >> (k%64) & 1u) != 0; };
    CHECK (!read());
    h.screen->on_open (h.p, 780, 285);
    CHECK (!focus->get (h.p, nullptr));
    --part.struct_size;
    CHECK (!read());
    ++part.struct_size;
    std::set<unsigned> colours;
    for (int pad = 0; pad < voiceCount; ++pad)
    {
        h.tap (35+(pad%4)*69, 105+(3-pad/4)*51);
        CHECK (read() && part.key == unsigned (36+pad));
        CHECK (part.colour < 16 && colours.insert (part.colour).second);
        for (int key = 0; key < 128; ++key) CHECK (matches (key) == (padSlot (key) == pad));
        const auto first = part;
        part.keys[0] = part.keys[1] = 0;
        CHECK (read() && first.keys[0] == part.keys[0] && first.keys[1] == part.keys[1]);
    }
    CHECK (h.screen->selector_turn (h.p, 1) && read() && part.key == 36);
    h.set (M::keysVoice, 1);
    CHECK (read() && matches (36) && matches (60) && !matches (37));
    h.set (M::keysVoice, 2);
    CHECK (read() && matches (36) && !matches (60) && !matches (52));
    h.set (M::keysVoice, 0);
    CHECK (read() && matches (52));
    h.set (M::keyMap, 1);
    CHECK (read() && matches (36) && !matches (52));
    for (int pad = 0; pad < voiceCount; ++pad)
    {
        h.tap (35+(pad%4)*69, 105+(3-pad/4)*51);
        const auto& gm = voiceSpecs[padVoice[pad]].gm;
        CHECK (read() && part.key == unsigned (gm[0]));
        for (int key = 0; key < 128; ++key)
        {
            bool mapped = false;
            for (const auto alias : gm)
            {
                if (alias < 0) break;
                mapped |= alias == key;
            }
            CHECK (matches (key) == mapped);
        }
    }
    // Every mask must agree with the audio engine, even after remapping a
    // selected drum without changing pads. Include GM 83/84 and the top bit.
    auto engine = std::make_unique<Engine>();
    for (int pad = 0; pad < voiceCount; ++pad)
    {
        h.tap (35+(pad%4)*69, 105+(3-pad/4)*51);
        for (int keys = 0; keys <= voiceCount; ++keys)
        {
            h.set (M::keysVoice, keys);
            for (bool gm : { false, true })
            {
                h.set (M::keyMap, gm);
                CHECK (read() && part.key < 128 && matches (part.key));
                for (int key = 0; key < 128; ++key)
                {
                    float pitch;
                    CHECK (matches (key) == (engine->voiceOf (key, pitch, gm, keys) == padVoice[pad]));
                }
            }
        }
    }
    h.set (M::keysVoice, 0);
    h.tap (104, 258); // snare
    CHECK (read() && part.key == 38 && matches (38) && matches (40) && !matches (37) && !matches (96));
    h.screen->on_close (h.p);
    CHECK (!read());
    h.legacy->on_open (h.p);
    CHECK (read() && part.key == 38);
    h.legacy->on_close (h.p);
    CHECK (!read());
}

void selection (const clap_plugin_factory* f)
{
    Host h (f);
    const auto* ui = h.screen;
    auto* p = h.p;
    ui->on_open (p, 780, 285);
    const int before = wakes, requests = flushes, dirty = marks;
    const unsigned room = h.output.room;
    auto quiet = [&] {
        CHECK (h.block() == 0 && h.keyPeak == 0);
        CHECK (wakes == before && flushes == requests && marks == dirty && h.output.room == room);
    };
    for (int pad = 0; pad < voiceCount; ++pad)
    {
        h.tap (35+(pad%4)*69, 105+(3-pad/4)*51);
        CHECK (pageId == 0x100u+unsigned (pad)*16);
        quiet();
    }
    h.tap (236, 60); // PLAY must still allow a silent selector turn and mixer selection.
    CHECK (ui->selector_turn (p, 1) && pageId == 0x100);
    quiet();
    h.tap (680, 18);
    for (int pad = 0; pad < voiceCount; ++pad)
    {
        const int x = 340+(pad%4)*124, y = 105+(3-pad/4)*51;
        CHECK (ui->touch (p, 0, x, y));
        quiet(); // No gesture while resting a finger on the cell.
        CHECK (ui->touch (p, 1, x+2, y-2) && ui->touch (p, 2, x+1, y));
        quiet();
    }
    h.tap (350, 18);
    CHECK (pageId == 0x1f0);
    ui->on_close (p);
    ui->on_open (p, 780, 285);
    h.tap (35, 250); // Reopening restores SELECT, even if PLAY was on.
    quiet();
    CHECK (ui->selector_push (p) && h.block() > 0);
    ui->on_close (p);

    // Changing focus while a kit is sounding must leave its sequence and tails intact.
    Host kit (f), reference (f);
    kit.legacy->on_open (kit.p);
    const auto* focus = static_cast<const sixteen_plugin_step_focus_t*> (
        kit.p->get_extension (kit.p, SIXTEEN_EXT_STEP_FOCUS));
    CHECK (focus);
    for (Host* v : { &kit, &reference }) v->block (64, { note (43, 1), note (36, 2) });
    for (int i = 0; i < voiceCount; ++i)
    {
        const int x = 35+(i%4)*69, y = 105+(3-i/4)*51;
        CHECK (kit.legacy->touch (kit.p, 0, x, y) && kit.legacy->touch (kit.p, 2, x, y));
        sixteen_step_focus_t part {};
        part.struct_size = sizeof part;
        CHECK (focus->get (kit.p, &part) && part.key == unsigned (36+i));
        kit.block();
        reference.block();
        CHECK (kit.keyPeak == reference.keyPeak);
    }
    CHECK (kit.audio[0] == reference.audio[0] && kit.audio[1] == reference.audio[1]);
    kit.legacy->on_close (kit.p);
    std::puts ("Silent selection on all pads and mixer cells, reopen, selector audition and unchanged playback passed.");
}

// Slide off the original point in each direction. The value must change during the
// drag, remain on release and send one complete gesture for the touched parameter.
void checkDrags (Host& h, clap_id id, int x, int y)
{
    const auto& info = table().rows[paramIndex (id)];
    const double saved = h.get (id);
    struct Stroke { int dx, dy; };
    for (const auto d : {Stroke {0,-16}, Stroke {16,0}, Stroke {0,16}, Stroke {-16,0}})
    {
        const bool increase = d.dx > 0 || d.dy < 0;
        const auto start = increase ? info.min : info.max;
        h.output.room = 10000;
        h.output.changes.clear();
        h.set (id, start);
        CHECK (h.screen->touch (h.p, SIXTEEN_TOUCH_DOWN, x, y) && h.get (id) == start);
        CHECK (h.screen->touch (h.p, SIXTEEN_TOUCH_MOVE, x+d.dx, y+d.dy));
        const double changed = h.get (id);
        CHECK (increase ? changed > start : changed < start);
        h.block (1);
        CHECK (h.output.open.size() == 1 && h.output.open.count (id));
        CHECK (h.screen->touch (h.p, SIXTEEN_TOUCH_UP, x+d.dx, y+d.dy));
        h.block (1);
        CHECK (h.get (id) == changed && h.output.open.empty());
        CHECK (h.output.changes.size() == 1 && h.output.changes[0] == id);
    }
    h.set (id, saved);
}

void panel (const clap_plugin_factory* f, const std::string& dir)
{
    Host h (f);
    auto* p = h.p;
    auto* ui = h.screen;
    const auto count = h.pages->count (p);
    std::set<clap_id> all, pages;
    clap_remote_controls_page page {};
    for (uint32_t i = 0; i < count; ++i)
    {
        CHECK (h.pages->get (p, i, &page) && pages.insert (page.page_id).second);
        for (int k = 0; k < 6; ++k)
        {
            CHECK (paramIndex (page.param_ids[k]) >= 0);
            all.insert (page.param_ids[k]);
        }
        CHECK (page.param_ids[6] == CLAP_INVALID_ID && page.param_ids[7] == CLAP_INVALID_ID);
    }
    CHECK (!h.pages->get (p, count, &page) && all.size() == paramCount);
    ui->on_open (p, 780, 285);
    CHECK (timers == 1 && pages.count (pageId));
    h.dump (dir+"/voice.ppm");
    // Decay can be grabbed by its caption, value or dial.
    for (int x : {662, 632, 751}) checkDrags (h, voiceId (padVoice[0], V::decay), x, x == 662 ? 197 : 215);

    h.tap (236, 60); // Opt in to audition.
    h.tap (110, 248);
    CHECK (wakes && h.block() > 0 && paints);
    const auto snare = voiceId (padVoice[1], V::model);
    h.tap (734, 100);
    CHECK (h.get (snare) == 2 && flushes && marks);
    CHECK (h.get (voiceId (0, V::model)) == 0);
    h.block();
    CHECK (h.output.open.empty() && h.output.changes.back() == snare);
    h.tap (462, 60);
    h.dump (dir+"/circuit.ppm");
    CHECK (ui->selector_turn (p, -1) && ui->selector_push (p));
    h.tap (410, 20);
    h.tap (335, 203);
    h.block();
    CHECK (h.get (voiceId (0, V::filter)) == 1);
    h.dump (dir+"/filter.ppm");
    h.tap (740, 20);
    CHECK (ui->touch (p, 0, 400, 180));
    CHECK (ui->touch (p, 1, 556, 120));
    CHECK (h.get (voiceId (0, V::tune)) == 24 && h.get (voiceId (0, V::decay)) == 1);
    h.output.room = 1;
    h.block();
    CHECK (h.output.open.size() == 1);
    ui->on_close (p);
    h.output.room = 10000;
    h.block();
    CHECK (!timers && h.output.open.empty());
    ui->on_open (p, 390, 143);
    h.tap (145, 138);
    h.block();
    CHECK (h.get (voiceId (0, V::tune)) == -24 && h.get (voiceId (0, V::decay)) < 0.02);
    h.dump (dir+"/small.ppm", 390, 143);
    ui->on_open (p, 780, 285);
    CHECK (timers == 1);
    h.tap (350, 20);
    h.tap (350, 60);
    CHECK (ui->touch (p, 0, 489, 213));
    h.output.changes.clear();
    for (int i = 0; i < 300; ++i) CHECK (ui->touch (p, 1, 489, 150+i%50));
    CHECK (ui->touch (p, 2, 489, 0));
    h.block();
    CHECK (h.get (voiceId (0, V::tune)) == 24 && h.output.open.empty());
    CHECK (ui->touch (p, 0, 489, 213) && ui->touch (p, 1, 489, 235));
    h.preset ("909-kit");
    h.output.changes.clear();
    h.block();
    CHECK (h.output.changes.empty() && h.output.open.empty());
    CHECK (!ui->touch (p, 2, 489, 235));
    const int before = wakes;
    for (int i = 0; i < 16; ++i)
    {
        h.tap (35+(i%4)*69, 105+(3-i/4)*51);
        uint32_t ids[6] {};
        char name[24] {};
        CHECK (h.legacy->knobs (p, ids, name) && ids[0] == voiceId (padVoice[i], V::level));
        CHECK (pages.count (pageId));
    }
    CHECK (wakes == before);
    // Reach every advertised page via the touch layout, then check both encoder APIs.
    std::set<clap_id> visited;
    std::vector<uint32_t> pixels (780*285);
    sixteen_screen_surface_t surface { sizeof surface, 2, pixels.data(), 780, 285, 780, 0, 15000 };
    for (int pad = 0; pad < voiceCount; ++pad)
    {
        h.tap (35+(pad%4)*69, 105+(3-pad/4)*51);
        const bool more = typeSpec (voiceSpecs[padVoice[pad]].type).slots > 6;
        const int tabs[] = { more ? 5 : 4, 3, 2, 2, 4, 6 };
        for (int group = 0; group < 6; ++group)
        {
            if (group == 5 ? pad%4 != 0 : group >= 3 && pad) continue;
            h.tap (353+65*group, 20);
            for (int k = 0; k < tabs[group]; ++k)
            {
                h.tap (282+(2*k+1)*248/tabs[group], 60);
                CHECK (visited.insert (pageId).second);
                uint32_t i = 0;
                while (i < count && h.pages->get (p, i, &page) && page.page_id != pageId) ++i;
                CHECK (i < count && page.page_id == pageId);
                uint32_t ids[6] {};
                char name[SIXTEEN_SCREEN_V1_TAB_NAME_SIZE] {};
                CHECK (h.legacy->knobs (p, ids, name) && std::equal (ids, ids+6, page.param_ids));
                sixteen_screen_rect_t rect {};
                CHECK (ui->render (p, &surface, false, &rect, 1) == 1 && rect.width == 780 && rect.height == 285);
                CHECK (ui->render (p, &surface, false, &rect, 1) == 0);
                checkHeader (surface);
                // All tab counts, models and lower grids share a four-pixel outside margin.
                auto pixel = [&] (int x, int y) { return pixels[y*780+x]; };
                const auto background = pixel (779,284);
                for (int y : {20, 60, 99, 260})
                    CHECK (pixel (775,y) != background && pixel (776,y) == background);
                for (int x : {35, 245, 366, 505, 712})
                    CHECK (pixel (x,280) != background && pixel (x,281) == background);
                if (group != 5)
                {
                    // A blank patch on each silver card must match an unselected pad at the same height.
                    const auto silver = pixel (pad == 12 ? 77 : 8,101);
                    CHECK (silver != background);
                    for (int x : {286,451,616})
                        for (int y : {205,254}) CHECK (pixel (x,y) == silver);
                    for (int x : {445,446,610,611})
                        for (int y = 185; y < 281; ++y) CHECK (pixel (x,y) == background);
                    for (int slot = 0; slot < 6; ++slot)
                        checkDrags (h, ids[slot], 346+165*(slot%3), 207+49*(slot/3));
                }
            }
        }
    }
    CHECK (visited == pages);
    h.tap (610, 20); h.tap (460, 60);
    h.dump (dir+"/delay.ppm");
    ui->on_close (p);
    CHECK (!timers);
    std::printf ("%u pages cover all %u parameters. Touch, selector, gestures, overflow and preset interruption passed.\n", count, paramCount);
}

void performance (const clap_plugin_factory* f, const std::string& dir)
{
    Host h (f);
    auto* p = h.p;
    auto* ui = h.screen;
    ui->on_open (p, 780, 285);
    h.tap (675, 20);
    h.dump (dir+"/mix.ppm");
    const unsigned offsets[] = { V::level, V::pan, V::tune, V::decay, V::reverb, V::delay };
    for (int mode = 0; mode < 6; ++mode)
    {
        h.tap (322+82*mode, 60);
        for (int i = 0; i < 16; ++i)
        {
            const int x = 340+(i%4)*124, y = 105+(3-i/4)*51;
            const auto id = voiceId (padVoice[i], offsets[mode]);
            const auto& info = table().rows[paramIndex (id)];
            checkDrags (h, id, x, y);
            const double was = h.get (id);
            const int delta = was > (info.min+info.max)*0.5 ? 14 : -14;
            h.output.changes.clear();
            CHECK (ui->touch (p, 0, x, y) && ui->touch (p, 1, x, y+delta));
            // A diagonal drift after a vertical drag must not suddenly change its sign.
            CHECK (ui->touch (p, 2, x+2*delta, y+delta));
            CHECK (h.block() == 0 && h.output.open.empty());
            CHECK (h.output.changes.size() == 1 && h.output.changes[0] == id);
            CHECK ((h.get (id)-was)*delta < 0);
            uint32_t ids[6] {};
            char title[SIXTEEN_SCREEN_V1_TAB_NAME_SIZE] {};
            CHECK (h.legacy->knobs (p, ids, title));
            for (int col = 0; col < 4; ++col)
                CHECK (ids[col] == voiceId (padVoice[i/4*4+col], offsets[mode]));
            CHECK (ids[4] == (mode < 2 ? M::volume : mode < 4 ? M::kitTune : M::revLevel));
            CHECK (ids[5] == (mode < 2 ? M::comp : mode < 4 ? M::kitDecay : M::dlyLevel));
        }
    }
    h.preset ("default");
    h.tap (745, 19);
    h.tap (722, 58); // RETURN
    const unsigned axes[][2] = { { V::tune,V::decay }, { V::cutoff,V::reso },
                                 { V::reverb,V::delay }, { V::bend,V::drive } };
    for (int mode = 0; mode < 4; ++mode)
    {
        h.tap (330+mode*99, 62);
        const auto a = voiceId (padVoice[15], axes[mode][0]), b = voiceId (padVoice[15], axes[mode][1]);
        const double x = h.get (a), y = h.get (b);
        checkDrags (h, a, 312, 99);
        checkDrags (h, b, 510, 99);
        CHECK (h.get (a) == x && h.get (b) == y);
        CHECK (ui->touch (p, 0, 556, 120));
        h.block();
        CHECK (h.get (a) == (mode ? 1 : 24) && h.get (b) == 1);
        CHECK (h.output.open.size() == 2 && h.output.open.count (a) && h.output.open.count (b));
        if (mode == 2) h.dump (dir+"/sends.ppm");
        CHECK (ui->touch (p, 2, 356, 220));
        h.block();
        CHECK (h.get (a) == x && h.get (b) == y && h.output.open.empty());
    }
    h.tap (330, 61);
    const auto tune = voiceId (padVoice[15], V::tune);
    h.set (tune, 7.5);
    CHECK (ui->touch (p, 0, 556, 120));
    for (int j = 0; j < 300; ++j) CHECK (ui->touch (p, 1, 295+j%250, 124+j%140));
    ui->on_close (p);
    h.block();
    CHECK (h.get (tune) == 7.5 && h.output.open.empty());
    ui->on_open (p, 780, 285);
    CHECK (ui->touch (p, 0, 290, 270) && ui->selector_turn (p, 1));
    h.block();
    CHECK (h.get (tune) == 7.5 && h.output.open.empty());
    CHECK (ui->touch (p, 0, 290, 270));
    h.preset ("techno-909");
    h.block();
    CHECK (h.get (voiceId (padVoice[0], V::tune)) == -2 && h.output.open.empty());
    ui->on_close (p);
    std::puts ("Four-way drags passed on all cards, 96 mixer cells and eight Live readouts. XY return passed.");
}

// Reconstruct the host image from only the reported rectangles. It must match
// both the retained pixels and a fresh full draw, including the final idle frame.
void repaint (const clap_plugin_factory* f, Stick& stick)
{
    Host h (f);
    auto* ui = h.screen;
    auto* p = h.p;
    ui->on_open (p, 780, 285);
    std::vector<uint32_t> pixels (780*285), uploaded (pixels);
    sixteen_screen_surface_t s { sizeof s, 2, pixels.data(), 780, 285, 780, 0, 100 };
    auto frame = [&] (uint32_t time) {
        s.now_ms = time;
        sixteen_screen_rect_t rects[SIXTEEN_SCREEN_MAX_DIRTY] {};
        s.pixels = pixels.data();
        const auto count = ui->render (p, &s, false, rects, SIXTEEN_SCREEN_MAX_DIRTY);
        CHECK (count <= SIXTEEN_SCREEN_MAX_DIRTY);
        for (uint32_t i = 0; i < count; ++i)
        {
            const auto& r = rects[i];
            CHECK (r.x >= 0 && r.y >= 0 && r.x+r.width <= 780 && r.y+r.height <= 285);
            for (int y = 0; y < r.height; ++y)
            {
                const int at = r.x+(r.y+y)*780;
                std::copy_n (&pixels[at], r.width, &uploaded[at]);
            }
        }
        CHECK (pixels == uploaded);
        checkHeader (s);
        s.pixels = uploaded.data();
        CHECK (ui->render (p, &s, true, rects, 1) == 1 && pixels == uploaded);
        return count;
    };
    CHECK (frame (100) == 1);
    h.block (64, { note (36, 1) });
    CHECK (frame (140) >= 2);
    h.block (64, { note (37, 2), note (39, 3) });
    CHECK (frame (140) >= 2); // More strikes in the same UI tick.
    for (int ms : {180, 240, 340, 750, 1980, 2140}) CHECK (frame (ms));
    CHECK (!frame (2300));
    h.tap (680, 18);
    CHECK (frame (2400) == 1);
    h.set (voiceId (padVoice[12], V::level), -12);
    CHECK (frame (2410) == 2); // A non-selected mixer cell and its pad bar.
    h.tap (743, 18);
    CHECK (frame (2600) == 1);
    // Both Live margins should continue the staggered texture at the same phase.
    for (int y = 0; y < 109; ++y)
        for (int x : {569, 571, 765, 767})
        {
            const int src = (40+y%8)*364+153+(x-581+12)%4;
            CHECK (pixels[(81+y)*780+x] == art::palette[art::pixels[src]]);
        }
    // Moving from the Decay readout into the XY area keeps the original parameter.
    const auto tune = voiceId (padVoice[0], V::tune), decay = voiceId (padVoice[0], V::decay);
    const double before = h.get (tune), start = h.get (decay);
    CHECK (ui->touch (p, 0, 448, 99) && frame (2602) == 1);
    CHECK (ui->touch (p, 1, 446, 142) && frame (2604) == 1);
    CHECK (ui->touch (p, 2, 446, 142) && frame (2606) == 1);
    CHECK (h.get (tune) == before && h.get (decay) < start);
    h.set (tune, 4);
    CHECK (frame (2610) == 1);
    // The entire XY handle stays inside its dirty rectangle at all four corners.
    for (int x : {290,556})
        for (int y : {120,274})
        {
            CHECK (ui->touch (p, 0, x, y) && frame (2620) == 1);
            CHECK (ui->touch (p, 2, x, y) && frame (2630) == 1);
        }
    h.tap (350, 20);
    CHECK (frame (2700) == 1);
    for (int x : {304,474,640})
        for (int y : {200,280})
        {
            CHECK (ui->touch (p, 0, x, y) && frame (2710) == 1);
            CHECK (ui->touch (p, 2, x, y) && frame (2720) == 1);
        }
    // The files' page and their list.
    stick.folder ("Samples/Draw");
    for (int i = 0; i < 9; ++i) stick.file ("Samples/Draw/"+std::to_string (i)+".wav", wavFile (rough (5000, i)));
    openWaves (h);
    CHECK (frame (2800) == 1);
    CHECK (ui->touch (p, 0, 600, 105) && frame (2810) == 1 && ui->touch (p, 2, 600, 105) && frame (2820) == 1);
    CHECK (ui->touch (p, 0, 500, 101) && frame (2830) == 1); // the row lights up under the finger
    CHECK (ui->touch (p, 2, 500, 101) && frame (2840) == 1); // and the folder it names opens
    CHECK (ui->touch (p, 0, 500, 261) && frame (2850) == 1);
    for (int y : {240, 200, 120, 150})
    {
        CHECK (ui->touch (p, 1, 500, y));
        frame (2860);
    }
    CHECK (ui->touch (p, 2, 500, 150) && ui->selector_turn (p, 1) && frame (2870) == 1);
    CHECK (ui->selector_push (p) && frame (2880) == 1);
    CHECK (ui->touch (p, 0, 718, 157) && frame (2890) == 1 && ui->touch (p, 2, 718, 157) && frame (2900));
    h.set (voiceId (0, V::waveStart), .5);
    CHECK (frame (2910) == 2);
    h.set (voiceId (0, V::waveMix), .5); // the card, and the drum's badge, which said WAV
    CHECK (frame (2915) == 2);
    h.block (64, { note (36, 9) });
    CHECK (frame (2920) && frame (3100));
    ui->on_close (p);
    std::puts ("Incremental pad, face, hit history, mixer, XY and file redraws match full frames.");
}

void cuts (const clap_plugin_factory* f)
{
    Host h (f);
    h.set (M::chokeTime, 1);
    h.set (voiceId (0, V::decay), 1);
    h.set (voiceId (2, V::link), 1);
    h.set (voiceId (2, V::nudge), 80);
    h.set (voiceId (0, V::flam), 50);
    h.block (64, { note (36, 10) });
    h.block (64, { note (36, 11), note (36, 10, CLAP_EVENT_NOTE_OFF), note (36, 10, CLAP_EVENT_NOTE_CHOKE) });
    for (int i = 0; i < 20; ++i) h.block();
    CHECK (h.block() > 0.001);
    h.block (64, { note (-1, 11, CLAP_EVENT_NOTE_CHOKE, -1) });
    for (int i = 0; i < 14; ++i) h.block();
    for (int i = 0; i < 100; ++i) CHECK (h.block() < 1e-6);
    std::puts ("Retrigger and note-id cuts passed, including a pending flam and a delayed linked hit.");
}

void polyphony (const clap_plugin_factory* f)
{
    for (int model = 0; model < modelCount; ++model)
    {
        Host solo (f), played (f);
        for (auto* h : { &solo, &played })
        {
            h->set (M::clip, 0);
            h->set (voiceId (0, V::model), model);
            h->set (voiceId (0, V::decay), 1);
            h->set (voiceId (0, V::velSens), 1);
            h->set (voiceId (0, V::pan), -1);
            h->set (voiceId (2, V::pan), 1);
            h->block (64, { note (36, 10), note (37, 11) });
            for (int i = 0; i < 7; ++i) h->block();
        }
        auto ghost = note (36, 12);
        ghost.header.time = 7;
        ghost.velocity = 0;
        played.block (64, { note (36, 10, CLAP_EVENT_NOTE_OFF), note (37, 11, CLAP_EVENT_NOTE_OFF), ghost });
        solo.block();
        for (int i = 0; i < 12; ++i)
        {
            solo.block();
            played.block();
        }
        CHECK (played.audio[0] == solo.audio[0]); // the old kick rings through the silent retrigger
        CHECK (played.audio[1] == solo.audio[1]); // the kick and both releases leave the snare alone
        CHECK (played.keyPeak > .001f);
        played.block (64, { note (36, 10, CLAP_EVENT_NOTE_CHOKE) });
        for (int i = 0; i < 16; ++i) played.block();
        CHECK (played.keyPeak == 0); // the host can still cut the original strike by id
    }

    Host hats (f);
    hats.set (voiceId (8, V::decay), 1);
    hats.set (voiceId (7, V::level), -60);
    hats.block (64, { note (43, 21) });
    for (int i = 0; i < 8; ++i) CHECK (hats.block() > .001);
    hats.block (64, { note (39, 22) });
    for (int i = 0; i < 80; ++i) hats.block();
    CHECK (hats.block() == 0); // the factory hat cut group still works
    std::puts ("Kick retriggers and overlapping snare tails ring out. Note-id and hat cuts still work.");
}

void demo (const clap_plugin_factory* f, const std::string& dir)
{
    Host h (f);
    h.preset ("techno-909");
    h.screen->on_open (h.p, 780, 285);
    h.tap (740, 20);
    for (int step = 0; step < 64; ++step)
    {
        const int k = step%16;
        if (step == 32) h.preset ("bent-808");
        if (k == 4 || k == 12) h.block (64, {note (36, step), note (37, 80+step), note (39, 160+step)});
        else if (k%4 == 0 || k == 14) h.block (64, {note (36, step), note (39, 160+step)});
        else if (k%4 == 2) h.block (64, {note (43, step)});
        else if (k == 15) h.block (64, {note (38, step), note (44, 80+step)});
        else h.block (64, {note (39, step)});
        if (step == 16) h.dump (dir+"/live.ppm");
        int frames = (step+1)*44100/8 - int (h.audio[0].size());
        while (frames > 0) { h.block (std::min (64,frames)); frames -= 64; }
    }
    for (int i = 0; i < 1378; ++i) h.block();
    CHECK (writeWav ((dir+"/Foundry-demo.wav").c_str(), h.audio[0], h.audio[1], 44100));
    h.screen->on_close (h.p);
}
void pendingEdits (const clap_plugin_factory* f)
{
    for (bool useFlush : { false, true })
        for (unsigned room : { 0u, 1u, 100u })
        {
            Host h (f);
            h.screen->on_open (h.p, 780, 285);
            CHECK (h.screen->touch (h.p, 0, 489, 213) && h.screen->touch (h.p, 1, 489, 0) && h.screen->touch (h.p, 2, 489, 0));
            CHECK (h.get (67) == 24);
            if (room == 1) { h.output.room = 1; h.block(); }
            h.output.room = room;
            if (useFlush) h.set (67, -7);
            else
            {
                clap_event_param_value v {};
                v.header = { sizeof v, 0, 0, CLAP_EVENT_PARAM_VALUE, 0 };
                v.param_id = 67; v.value = -7;
                v.note_id = v.port_index = v.channel = v.key = -1;
                h.block (64, {}, &v.header);
            }
            h.output.room = 100;
            h.block();
            CHECK (h.get (67) == -7 && h.output.changes.empty() && h.output.open.empty());
            h.screen->on_close (h.p);
        }
    Host h (f);
    h.screen->on_open (h.p, 780, 285);
    CHECK (h.screen->selector_push (h.p));
    auto choke = note (-1, -1, CLAP_EVENT_NOTE_CHOKE, -1);
    choke.port_index = -1;
    CHECK (h.block (64, { choke }) == 0 && h.keyPeak == 0);
    for (int i = 0; i < 64; ++i) CHECK (h.block() == 0 && h.keyPeak == 0);
    CHECK (h.screen->selector_push (h.p));
    CHECK (h.block() > .01);
    h.screen->on_close (h.p);
}
// A host write applied after the edit queue was read (an encoder or a step lock on the
// knob being dragged) replaces the screen's value. That stale value must never reach the
// host afterwards, or the host would show one value while the plug-in plays another.
void staleEdits()
{
    static sp16::Edits q;
    static std::atomic<float> values[paramCount];
    const clap_id id = voiceId (padVoice[0], V::level);
    const int i = paramIndex (id);
    values[i] = 0.5f;
    CHECK (q.begin (values, id));
    values[i] = 0.7f;
    q.push (id, CLAP_EVENT_PARAM_VALUE, 0.7f);
    values[i] = 0.2f; // handle() stores the host's write
    Output out;
    Inputs none;
    q.send (&host, &none.in, &out.events, values);
    CHECK (out.changes.empty() && out.open.count (id));
    values[i] = 0.9f;
    q.push (id, CLAP_EVENT_PARAM_VALUE, 0.9f);
    q.push (id, CLAP_EVENT_PARAM_GESTURE_END);
    q.send (&host, &none.in, &out.events, values);
    CHECK (out.changes.size() == 1 && out.changes[0] == id && out.open.empty());
}
// A tap made while the host stops a quiet plug-in plays once processing restarts.
void sleepTap (const clap_plugin_factory* f)
{
    Host h (f);
    h.screen->on_open (h.p, 780, 285);
    CHECK (h.screen->selector_push (h.p));
    h.p->stop_processing (h.p);
    CHECK (h.p->start_processing (h.p));
    CHECK (h.block() > .01);
    h.screen->on_close (h.p);
}
// A reset restarts the engine's clock. Hits from before it must not show as new ones:
// the LIVE page after a reset and one hit matches a fresh instance with the same hit.
void resetHits (const clap_plugin_factory* f)
{
    auto live = [] (Host& h) {
        std::vector<uint32_t> pixels (780*285);
        sixteen_screen_surface_t s { sizeof s, 2, pixels.data(), 780, 285, 780, 0, 10000 };
        sixteen_screen_rect_t dirty {};
        CHECK (h.screen->render (h.p, &s, true, &dirty, 1) == 1);
        return pixels;
    };
    Host a (f), b (f);
    for (Host* h : { &a, &b })
    {
        h->screen->on_open (h->p, 780, 285);
        h->tap (740, 20);
    }
    for (int i = 0; i < 40; ++i)
        a.block (64, { note (36 + i%16, i) });
    a.p->reset (a.p);
    for (Host* h : { &a, &b })
    {
        h->block();
        h->block (64, { note (40, 999) });
        h->block();
    }
    CHECK (live (a) == live (b));
    for (Host* h : { &a, &b }) h->screen->on_close (h->p);
}

// What other hosts look for in the file, a pad map or a screen of their own, stays out of the SP-16 build.
void onlyThisEdition (const char* library)
{
    FILE* f = std::fopen (library, "rb");
    CHECK (f);
    std::string bytes;
    char part[4096];
    for (size_t n; (n = std::fread (part, 1, sizeof part, f)) > 0;) bytes.append (part, n);
    std::fclose (f);
    CHECK (bytes.find ("com.hdslave.foundry") != std::string::npos);
    for (const char* theirs : { "pad_layout", "melodee.screen", "sample.screen" })
        CHECK (bytes.find (theirs) == std::string::npos);
}
} // namespace

int main (int argc, char** argv)
{
    CHECK (argc == 3);
    onlyThisEdition (argv[1]);
    void* lib = dlopen (argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!lib) { std::fprintf (stderr, "%s\n", dlerror()); return 1; }
    const auto* entry = static_cast<const clap_plugin_entry*> (dlsym (lib, "clap_entry"));
    Stick stick;
    CHECK (entry && entry->init ((stick.root+"/Plugins/Foundry.clap").c_str()));
    auto* f = static_cast<const clap_plugin_factory*> (entry->get_factory (CLAP_PLUGIN_FACTORY_ID));
    CHECK (f);
    pendingEdits (f);
    staleEdits();
    sleepTap (f);
    resetHits (f);
    std::puts ("Stale screen edits, a tap at sleep and hits across a reset passed.");
    selection (f);
    stepFocus (f);
    panel (f, argv[2]);
    performance (f, argv[2]);
    repaint (f, stick);
    cuts (f);
    polyphony (f);
    waveReplace (f, stick);
    waveLayer (f, stick);
    waveShape (f, stick);
    waveCuts (f, stick);
    waveTails (f, stick);
    waveOldState (f);
    waveMissing (f, stick);
    waveRoom (f, stick);
    waveRates (f, stick);
    std::puts ("A drum's own file replaces it, layers with it, rings on, keeps its path when missing and its pitch at any rate.");
    waveSwap (f, stick);
    waveThreads (f);
    waveAwake (f, stick);
    wavePage (f, stick, argv[2]);
    waveMenu (f, stick);
    std::puts ("Files change while they play. The page, its list and its keys passed.");
    demo (f, argv[2]);
    entry->deinit();
    dlclose (lib);
}
