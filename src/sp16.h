// One layout for the touch editor, CLAP remote controls and the legacy six-knob bank.
#pragma once

#include "screen.h"
#include "sp16_waves.h"
#include <clap/clap.h>
#include <sixteen/screen.h>
#include <sixteen/screen-v1.h>
#include <sixteen/sample-menu.h>
#include <bitset>
#include <chrono>
#include <memory>

namespace foundry::sp16
{
enum Group { Voice, Shape, Rhythm, Kit, Effects, Mixer, Live, groups };
inline constexpr const char* titles[] = { "VOICE", "SHAPE", "RHYTHM", "KIT", "FX", "MIX", "LIVE" };
enum Bank { Basic, CircuitA, CircuitB, Amp, Filter, Bend, Sends, Steps, Lfo, Master, Map, Reverb, Delay, Comp, Bus, MixLevel, MixPan, MixTune, MixDecay, MixReverb, MixDelay, Wave, banks };
inline constexpr const char* names[] = {
    "Main", "Circuit A", "Circuit B", "Amp", "Filter", "Bend", "Sends", "Steps", "LFO",
    "Master", "Mapping", "Reverb", "Delay", "Comp", "Bus", "Level", "Pan", "Tune", "Decay", "Reverb", "Delay", "Wave"
};
inline constexpr int first[] = { Basic, Filter, Steps, Master, Reverb, MixLevel, Wave }; // Wave is Voice's last tab
inline constexpr unsigned mixOffsets[] = { V::level, V::pan, V::tune, V::decay, V::reverb, V::delay };

// Each XY mode follows an existing encoder page. X and Y index its six slots.
struct Pair { const char* name; int bank, x, y; };
inline constexpr Pair pairs[] = {
    { "Pitch", Basic, 1, 2 }, { "Filter", Filter, 1, 2 }, { "Sends", Sends, 0, 1 }, { "Drive", Bend, 1, 3 }
};
inline constexpr int pairCount = int (std::size (pairs));

struct Page
{
    int pad, bank;
    int voice() const { return padVoice[pad]; }
    int slots() const { return typeSpec (voiceSpecs[voice()].type).slots; }
    bool available() const { return bank != CircuitB || slots() > 6; }
    bool isMix() const { return bank >= MixLevel && bank <= MixDelay; }
    bool isVoice() const { return bank < Master || bank == Wave; }
    clap_id mixId (int index) const { return voiceId (padVoice[index], mixOffsets[bank-MixLevel]); }
    clap_id pageId() const
    {
        if (isMix()) return 0x200 + (bank-MixLevel)*4 + pad/4;
        return isVoice() ? 0x100 + pad * 16 + (bank == Wave ? Master : bank) : bank; // a pad's tenth id was free
    }
    void title (char* text, size_t n) const
    {
        static constexpr const char* rows[] = { "01-04", "05-08", "09-12", "13-16" };
        if (isMix()) std::snprintf (text, n, "%s %s", names[bank], rows[pad/4]);
        else if (isVoice()) std::snprintf (text, n, "%s %s", voiceSpecs[voice()].tag, names[bank]);
        else std::snprintf (text, n, "%s", names[bank]);
    }

    // Every position is useful even on voices with just two circuit controls.
    std::array<clap_id, 6> ids() const
    {
        using namespace V;
        std::array<clap_id, 6> row {};
        if (isMix())
        {
            for (int i = 0; i < 4; ++i) row[i] = mixId (pad/4*4 + i);
            row[4] = bank >= MixReverb ? M::revLevel : bank >= MixTune ? M::kitTune : M::volume;
            row[5] = bank >= MixReverb ? M::dlyLevel : bank >= MixTune ? M::kitDecay : M::comp;
            return row;
        }
        switch (bank)
        {
            case Basic: row = { level, tune, decay, slot0, slot0 + 1, pan }; break;
            case CircuitA:
            case CircuitB:
            {
                const int base = bank == CircuitB ? 6 : 0;
                const uint32_t extra[] = { model, phase, drive, bend };
                for (int i = 0; i < 6; ++i)
                    row[i] = base+i < slots() ? slotId (base+i) : extra[base+i-slots()];
                break;
            }
            case Amp: row = { attack, gate, velSens, accent, muteDecay, phase }; break;
            case Filter: row = { filter, cutoff, reso, fltEnv, fltDecay, drive }; break;
            case Bend: row = { bendType, bend, bendMix, drive, model, phase }; break;
            case Sends: row = { reverb, delay, duck, link, choke, muteDecay }; break;
            case Steps: row = { prob, cycle, subStep, flam, nudge, accent }; break;
            case Lfo: row = { lfoTarget, lfoWave, lfoRate, lfoDepth, tune, decay }; break;
            case Wave: row = { waveMix, waveLevel, waveTune, waveDecay, waveStart, waveReverse }; break;
            case Master: return { M::volume, M::kitTune, M::kitDecay, M::accent, M::accentVel, M::chokeTime };
            case Map: return { M::keyMap, M::keysVoice, M::step, M::velCurve, M::humanize, M::clip };
            case Reverb: return { M::revLevel, M::revTime, M::revPreDelay, M::revTone, M::revLowCut, M::revMod };
            case Delay: return { M::dlyLevel, M::dlyTime, M::dlyFeedback, M::dlyTone, M::dlyMode, M::dlyToRev };
            case Comp: return { M::comp, M::compAttack, M::compRelease, M::compMix, M::compKey, M::scSource };
            case Bus: return { M::afxFilter, M::afxReso, M::afxDrive, M::scSource, M::scRelease, M::clip };
        }
        for (auto& id : row) id = voiceId (voice(), id);
        return row;
    }
};

constexpr auto catalogue()
{
    std::array<Page, voiceCount * (Master+1) + MixLevel - Master + 4*(Wave-MixLevel)> pages {};
    unsigned n = 0;
    for (int pad = 0; pad < voiceCount; ++pad)
        for (int bank = 0; bank < (pad ? Master : MixLevel); ++bank)
        {
            if (bank == CircuitB && typeSpec (voiceSpecs[padVoice[pad]].type).slots <= 6) continue;
            pages[n++] = { pad, bank };
        }
    // Append mixer banks so existing remote-control page ids and order stay unchanged.
    for (int bank = MixLevel; bank < Wave; ++bank)
        for (int pad = 0; pad < voiceCount; pad += 4) pages[n++] = { pad, bank };
    for (int pad = 0; pad < voiceCount; ++pad) pages[n++] = { pad, Wave }; // and the files after those
    return std::pair { pages, n };
}
inline constexpr auto pages = catalogue();

struct Editor
{
    static constexpr int width = 780, height = 285, split = 282, padTop = 81, padW = 69, padH = 51;
    static constexpr int tabsX = 321, subY = 41, modelX = 546;
    static constexpr int right = width-4, bottom = height-4, gap = 2, cardH = padH-4;
    static constexpr int stripH = cardH+gap, controlsY = bottom-stripH-cardH;
    // Divide each row to the same right edge. Touch uses the same rounding as paint.
    struct Row
    {
        int start, count;
        int edge (int i) const { return start + i*(right+gap-start)/count; }
        int span (int i) const { return edge (i+1)-edge (i)-gap; }
        int slot (int x) const { return std::min (count-1, ((x-start+1)*count-1)/(right+gap-start)); }
    };
    static constexpr Row tabs { tabsX, groups }, models { modelX, modelCount }, strips { split, 3 }, mixer { split, 4 };
    static constexpr int xyX = 290, xyY = 120, xyW = 267, xyH = bottom-xyY-7;
    static constexpr int liveW = xyW + 2*(xyX-split), liveMid = split+liveW/2, livePadTop = xyY-6;
    // WAVE: the file on the left, its four keys on the right. The list takes the whole bay, with its folder and its
    // two keys in place of the tabs.
    static constexpr int waveW = modelX-split-gap, waveKeyH = 50, listRow = 40, listTurn = 25;
    static constexpr Row waveKeys { modelX, 2 };
    static constexpr int listKeyW = 92, listBack = right-2*listKeyW-gap, listCancel = right-listKeyW;
    enum Press { nothing = -1, Load, Clear, Previous, Next, Back, Cancel, Entry }; // Entry + a row of the list
    int press = nothing, pressTop = 0;
    bool dragging = false;
    const char* notice = nullptr; // why the last file was refused
    int w = width, h = height;
    int pad = 0, group = Voice, selected[groups] { Basic, Filter, Steps, Master, Reverb, MixLevel, Basic };
    bool play = false, full = true, moving = false, down = false;
    bool keepPlay = false; // the page closes for the host's sample menu and comes back as it was
    std::chrono::steady_clock::time_point menuClosed {}; // set once that menu has gone while the page was closed
    int pair = 0;
    bool spring = false;
    float home[2] {};
    static constexpr int xyDrag = 16;
    int drag = -1, originX = 0, originY = 0;
    float originValue = 0;
    int direction = 0; // lock the dominant axis after the touch clears the dead zone
    clap_id timer = CLAP_INVALID_ID;
    std::unique_ptr<uint32_t[]> smallCanvas; // allocated only for a host requesting a reduced canvas
    Page page() const { return { pad, group == Live ? pairs[pair].bank : selected[group] }; }
    int voice() const { return padVoice[pad]; }
    int subCount() const
    {
        if (group == Live) return pairCount+1;
        return first[group+1] - first[group] + (group == Voice ? 1 - (page().slots() <= 6) : 0);
    }
    int subBank (int slot) const
    {
        if (group == Voice && slot == subCount()-1) return Wave;
        const int bank = first[group]+slot;
        return bank == CircuitB && page().slots() <= 6 ? Amp : bank;
    }
    void select (int index)
    {
        pad = index;
        if (!Page {pad, selected[Voice]}.available()) selected[Voice] = CircuitA;
        full = true;
    }
    struct Display
    {
        float params[6] {}, mix[voiceCount] {};
        int model[voiceCount] {}, level[voiceCount] {};
        bool file[voiceCount] {};
        bool flash[voiceCount] {};
        int face = -1, drag = -1;
        uint32_t historyTime = 0, historyEnd = 0;
        unsigned wave = 0;
        int press = nothing;
    } shown;
    bool hasHistory = false;
    uint32_t seen = 0, lastHit = 0;
    uint64_t stamp = 0;
    uint32_t render (const sixteen_screen_surface_t&, bool, sixteen_screen_rect_t*, uint32_t,
                     const std::atomic<float>*, const HitMeter&, const WaveFiles&);
};

// The main thread owns gesture boundaries. Keep space for the last point and END even
// if the host is temporarily out of output slots. Only the consumer advances 'read'.
struct Edits
{
    struct Event { clap_id id; uint16_t type; float value; unsigned generation; bool cancelled = false; };
    static constexpr unsigned capacity = 256;
    Event items[capacity] {};
    std::atomic<unsigned> written { 0 }, read { 0 }, generation { 0 };
    unsigned open = 0;
    clap_id ids[2] {};
    float last[2] {};
    bool changed = false;
    unsigned room() const
    {
        return capacity - (written.load (std::memory_order_relaxed) - read.load (std::memory_order_acquire));
    }
    void push (clap_id id, uint16_t type, float value = 0)
    {
        const unsigned at = written.load (std::memory_order_relaxed);
        items[at % capacity] = { id, type, value, generation.load (std::memory_order_relaxed) };
        written.store (at+1, std::memory_order_release);
    }
    bool begin (const std::atomic<float>* values, clap_id a, clap_id b = CLAP_INVALID_ID)
    {
        const unsigned count = b == CLAP_INVALID_ID ? 1 : 2;
        if (open || room() < 3*count) return false;
        ids[0] = a; ids[1] = b;
        open = count;
        for (unsigned i = 0; i < open; ++i)
        {
            last[i] = values[paramIndex (ids[i])].load (std::memory_order_relaxed);
            push (ids[i], CLAP_EVENT_PARAM_GESTURE_BEGIN);
        }
        return true;
    }
    // 'values' holds what the engine plays. A host write applied after this queue was
    // read (an encoder or a step lock on the knob being dragged) replaces the screen's
    // value there, and the stale edit must not reach the host afterwards.
    void send (const clap_host* host, const clap_input_events* in, const clap_output_events* out,
               const std::atomic<float>* values)
    {
        const unsigned end = written.load (std::memory_order_acquire);
        unsigned r = read.load (std::memory_order_relaxed);
        if (r == end) return;
        // A newer host write wins even if the output queue refuses a gesture
        // and we have to retry it later. Only the consumer owns these slots.
        if (in)
        {
            std::bitset<paramCount> changed;
            const unsigned count = in->size (in);
            for (unsigned i = 0; i < count; ++i)
            {
                const auto* h = in->get (in, i);
                if (h->space_id != CLAP_CORE_EVENT_SPACE_ID || h->type != CLAP_EVENT_PARAM_VALUE
                    || h->size < sizeof (clap_event_param_value)) continue;
                const int index = paramIndex (reinterpret_cast<const clap_event_param_value*> (h)->param_id);
                if (index >= 0) changed[index] = true;
            }
            for (unsigned i = r; i != end; ++i)
            {
                auto& e = items[i % capacity];
                if (e.type == CLAP_EVENT_PARAM_VALUE && changed[paramIndex (e.id)]) e.cancelled = true;
            }
        }
        while (r != end && out && out->try_push)
        {
            const Event& e = items[r % capacity];
            if (e.type == CLAP_EVENT_PARAM_VALUE)
            {
                // A preset or state supersedes outstanding values, but not the gesture brackets.
                // So does any later write to the parameter: only the current value is reported.
                if (!e.cancelled && e.generation == generation.load (std::memory_order_acquire)
                    && e.value == values[paramIndex (e.id)].load (std::memory_order_relaxed))
                {
                    clap_event_param_value event {};
                    event.header = { sizeof event, 0, CLAP_CORE_EVENT_SPACE_ID, e.type, CLAP_EVENT_IS_LIVE };
                    event.param_id = e.id;
                    event.note_id = event.port_index = event.channel = event.key = -1;
                    event.value = e.value;
                    if (!out->try_push (out, &event.header)) break;
                }
            }
            else
            {
                clap_event_param_gesture event { { sizeof event, 0, CLAP_CORE_EVENT_SPACE_ID, e.type, CLAP_EVENT_IS_LIVE }, e.id };
                if (!out->try_push (out, &event.header)) break;
            }
            ++r;
        }
        read.store (r, std::memory_order_release);
        if (r != end && host->request_callback) host->request_callback (host);
    }
};
} // namespace foundry::sp16
