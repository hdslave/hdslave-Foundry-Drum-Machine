// The host keeps its header and encoder strip. All geometry is in the 780 x 285 body.
#pragma once
#include "../sp16.h"
#include "sp16_font.h"

namespace foundry::sp16
{
using Ink = uint32_t;
constexpr Ink night = Screen::night, tile = 0xff26343d, edge = 0xff3b5562, muted = 0xffb1c7d1;
constexpr Ink white = 0xfff1f7f9, cyan = 0xff7ee7f8, dark = 0xff14232d;
constexpr Ink tint[] = {cyan, 0xffffbf72, 0xffc5a7ff};

struct Canvas : Paper
{
    void box (int x, int y, int w, int h, Ink colour) const
    {
        for (int j = 0; j < h; ++j) std::fill_n (pixels + (y + j) * stride + x, w, colour);
    }

    type::Panel textLayer () const { return {pixels, stride}; }
    static constexpr Ink ink = 0xff10222d, note = 0xff395463, index = 0xff475f6c;
    static constexpr Ink offTrack = 0xff8099a5, meter = 0xff275361;

    template <size_t H> void panel (int x, int y, int w, const Ink (&rows)[H][17]) const
    {
        for (size_t j = 0; j < H; ++j)
        {
            auto* dst = pixels + (y + j) * stride + x;
            std::copy_n (rows[j], 8, dst);
            std::fill_n (dst + 8, w - 16, rows[j][8]);
            std::copy_n (rows[j] + 9, 8, dst + w - 8);
        }
    }
    // The same skins at another height: the corners as they are, the rows between them spread out.
    template <size_t H> void plate (int x, int y, int w, int h, const Ink (&rows)[H][17]) const
    {
        for (int j = 0; j < h; ++j)
        {
            const Ink (&row)[1][17] = *reinterpret_cast<const Ink (*)[1][17]> (
                &rows[j < 8 ? j : j >= h - 8 ? int (H) - h + j : 8 + (j - 8) * (int (H) - 17) / (h - 17)]);
            panel (x, y + j, w, row);
        }
    }
    // A file's name in the letters the fonts have, one for each of its characters, cut to the width with dots.
    void fileName (type::Role role, int x, int cy, int width, const char* text, Ink colour) const
    {
        char line[128];
        size_t n = 0;
        for (; *text && n < sizeof line - 4; ++text)
            if ((*text & 0xc0) != 0x80) line[n++] = (unsigned char) *text < 0x80 ? *text : '?';
        line[n] = 0;
        while (n && type::Line (role, line, false).width > width) std::strcpy (line + --n, "...");
        textLayer ().label (role, x, cy, width, line, colour);
    }
    void key (int x, int y, int w, int h, const char* name, bool usable, bool held) const
    {
        if (held)
            plate (x, y, w, h, skin::active);
        else
            plate (x, y, w, h, skin::nav);
        textLayer ().label (type::Nav, x + 4, y + h / 2 + 1, w - 8, name, held ? ink : usable ? white : 0xff5d7480, true);
    }
    // `notice`: why the last file was refused, shown in place of the name until the next touch.
    void waveCard (int x, int y, int w, int h, const WaveFiles::Slot& slot, float start, bool reverse, const char* notice) const
    {
        auto t = textLayer ();
        plate (x, y, w, h, skin::live);
        const int left = x + 8, top = y + 27, wide = wavefile::outlineSize, high = 57, middle = top + high / 2;
        box (left, top, wide, high, night);
        const bool shown = slot.status == WaveFiles::ready;
        if (shown) box (left, middle, wide, 1, 0xff2c424e);
        const auto& info = slot.info;
        char text[48];
        if (notice)
            fileName (type::AxisNo, left, y + 14, shown ? wide - 58 : wide, notice, tint[1]);
        else if (slot.status == WaveFiles::none)
            t.label (type::Drum, left, y + 14, wide, "No file", muted);
        else
        {
            char name[wavefile::pathSize];
            std::snprintf (name, sizeof name, "%s", wavefile::nameOf (slot.path));
            if (wavefile::isWav (name)) name[std::strlen (name) - 4] = 0;
            fileName (type::AxisNo, left, y + 14, shown ? wide - 58 : wide, name, shown ? cyan : tint[1]);
        }
        if (!shown)
        {
            const char *head = "Load a WAV file", *line = "LOAD OPENS YOUR SAMPLES";
            if (slot.status == WaveFiles::missing) head = "Missing", line = "THE DRUM'S OWN SOUND PLAYS";
            if (slot.status == WaveFiles::unreadable) head = "Cannot read it", line = "THE DRUM'S OWN SOUND PLAYS";
            if (slot.status == WaveFiles::noRoom) head = "No room", line = "A KIT HOLDS 8 MB OF FILES";
            if (slot.status == WaveFiles::waiting) head = "Not loaded yet", line = "IT LOADS WHEN THE TRACK STARTS";
            t.label (type::Sub, left, middle - 8, wide, head, slot.status == WaveFiles::none ? white : tint[1], true);
            t.label (type::Tiny, left, middle + 10, wide, line, muted, true);
            fileName (type::Tiny, left, y + h - 9, wide, slot.path, muted);
            return;
        }
        std::snprintf (text, sizeof text, "%.2f s", info.seconds);
        const type::Line length (type::Row, text, false);
        t.label (type::Row, left + wide - length.width, y + 14, length.width, text, white);
        const int mark = std::min (wide - 1, int (start * wide));
        for (int i = 0; i < wide; ++i)
        {
            const int up = info.high[i] * (high / 2 - 2) / 128, down = info.low[i] * (high / 2 - 2) / 128;
            box (left + i, middle - up, 1, up - down + 1, i < mark ? 0xff3f5d6a : cyan);
        }
        // A flag stands where the sound begins and points the way it goes. Start cuts the front either way.
        if (mark) box (left + mark, top, 1, high, muted);
        const int flag = reverse ? wide - 1 : mark;
        box (left + flag, top, 1, high, tint[1]);
        box (left + (reverse ? flag - 5 : std::min (wide - 6, flag + 1)), top, 5, 5, tint[1]);
        std::snprintf (text, sizeof text, "START %.3f S", start * info.seconds);
        t.label (type::Tiny, left, y + h - 9, 110, text, muted);
        const char* note = reverse ? "REVERSE" : info.cut ? "FIRST 10 S" : "";
        const type::Line side (type::Tiny, note, false);
        t.label (type::Tiny, left + wide - side.width, y + h - 9, side.width, note, tint[1]);
    }
    // One row of the list: a folder or a WAV file.
    void entry (int x, int y, int w, int h, const char* name, bool folder, bool on, bool held) const
    {
        if (on || held) box (x, y + 2, w, h - 4, on ? held ? 0xff2f6477 : meter : 0xff213e4c);
        if (on) box (x, y + 2, 3, h - 4, cyan);
        else box (x + 8, y + h - 1, w - 16, 1, 0xff2b414d);
        const Ink colour = on ? cyan : folder ? tint[1] : white;
        const int cy = y + h / 2;
        if (folder)
        {
            box (x + 14, cy - 6, 7, 2, colour);
            box (x + 14, cy - 4, 17, 10, colour);
        }
        else
            for (int i = 0; i < 6; ++i)
            {
                static constexpr int tall[] = {3, 8, 13, 6, 10, 4};
                box (x + 14 + 3 * i, cy - tall[i] / 2, 2, tall[i], colour);
            }
        char text[wavefile::pathSize];
        std::snprintf (text, sizeof text, "%s", name);
        if (!folder && wavefile::isWav (text)) text[std::strlen (text) - 4] = 0;
        fileName (type::AxisNo, x + 42, cy, w - 74, text, colour);
        if (folder)
            for (int i = 0; i < 6; ++i)
            {
                box (x + w - 20 + i, cy - 5 + i, 2, 1, colour);
                box (x + w - 20 + i, cy + 5 - i, 2, 1, colour);
            }
    }
    void fileList (const Editor& ed, const WaveFiles& files) const
    {
        using E = Editor;
        auto t = textLayer ();
        const auto& list = files.list;
        box (E::split, E::subY, E::right - E::split, E::bottom - E::subY, night);
        focus (E::split, E::listBack - E::gap - E::split);
        char count[32] = "";
        if (list.count) std::snprintf (count, sizeof count, "%d / %d", files.bar + 1, list.count);
        const type::Line place (type::Row, count, false);
        const int room = E::listBack - E::gap - E::split - 26 - place.width;
        fileName (type::AxisNo, E::split + 9, 59, room,
                  ed.notice ? ed.notice : !*files.where ? "Choose a folder" : WaveFiles::placeName (files.where),
                  ed.notice ? tint[1] : cyan);
        t.label (type::Row, E::listBack - E::gap - 9 - place.width, 60, place.width, count, muted);
        tab (E::listBack, E::listKeyW, "Back", ed.press == E::Back, false);
        tab (E::listCancel, E::listKeyW, "Cancel", ed.press == E::Cancel, false);
        const int w = E::right - E::split;
        panel (E::split, E::padTop, w, skin::live);
        if (!list.count)
        {
            t.label (type::Drum, E::split, 160, w, files.readable ? "No WAV files here" : "Folder not found", white, true);
            t.label (type::Tiny, E::split, 184, w, "PUT WAV FILES IN THE SAMPLES FOLDER ON THE STICK", muted, true);
            return;
        }
        for (int r = 0; r < files.rows && files.top + r < list.count; ++r)
        {
            const int i = files.top + r;
            const char* name = *files.where ? list.name (i) : WaveFiles::placeName (list.name (i));
            entry (E::split + 3, E::padTop + r * E::listRow, w - 16, E::listRow, name, list.folder (i), i == files.bar,
                   ed.press == E::Entry + i && !ed.dragging);
        }
        if (list.count > files.rows)
        {
            const int track = 184, size = std::max (18, track * files.rows / list.count);
            box (E::right - 9, E::padTop + 8, 4, track, 0xff0f1c24);
            box (E::right - 9, E::padTop + 8 + (track - size) * files.top / (list.count - files.rows), 4, size, muted);
        }
    }
    void inset (int x, int y, int w, int h) const
    {
        for (int j = 0; j < h; ++j)
        {
            const int l = std::max (0, 3 - j), r = std::max (0, j - h + 4);
            box (x + l, y + j, w - l - r, 1, j < h / 2 ? 0xff192f3d : 0xff1f3947);
        }
    }
    void focus (int x, int w) const
    {
        panel (x, 43, w, skin::focus);
        box (x + 7, 73, w - 14, 1, 0xff4ba6ba);
    }
    void disc (int x, int y, float radius, Ink colour) const
    {
        const int k = int (radius + .5f);
        for (int j = -k; j <= k; ++j)
            for (int i = -k; i <= k; ++i)
            {
                const float a = std::clamp (radius + .5f - std::sqrt (float (i * i + j * j)), 0.f, 1.f);
                if (a > 0) type::blend (pixels[(y + j) * stride + x + i], colour, unsigned (a * 255));
            }
    }
    void face (int x, int y, int w, int h, int frame) const
    {
        const int sx = frame < 0 ? 133 : (frame % 2) * 182;
        const int sy = frame < 0 ? 32 : 218 + (frame / 2) * 109;
        // Keep the entire strike animation inside the shorter control bay. Live uses
        // the native sprite and a fixed 4 x 8 tile from the idle backdrop on either side.
        const int left = (w - 182) / 2;
        for (int j = 0; j < h; ++j)
        {
            const int row = j * 108 / (h - 1), alpha = j * 108 % (h - 1) * 255 / (h - 1);
            auto* dst = pixels + (y + j) * stride + x;
            const auto* src = art::pixels + (sy + row) * 364 + sx;
            const auto* dots = art::pixels + (40 + j % 8) * 364 + 153;
            for (int i = 0; i < left; ++i) dst[i] = art::palette[dots[(i + 4 - left % 4) % 4]];
            for (int i = 0; i < 182; ++i) dst[left + i] = art::palette[src[i]];
            if (alpha)
                for (int i = 0; i < 182; ++i) type::blend (dst[left + i], art::palette[src[364 + i]], alpha);
            for (int i = left + 182; i < w; ++i) dst[i] = art::palette[dots[(i - left) % 4]];
        }
    }
    void history (int x, int y, int w, int h, int pad, const Screen::History& hits) const
    {
        const int start = x + 27, end = x + w - 57;
        box (x, y, w, h, dark);
        for (int i = 0; i <= 8; ++i)
            box (start + (end - start) * i / 8, y + 2, 1, h - 4, i % 4 ? 0xff263c48 : 0xff3d5b69);
        for (int i = 0; i < 4; ++i)
        {
            const int lane = hits.count ? hits.lanes[i] : (pad / 4) * 4 + i;
            const int cy = y + (2 * i + 1) * h / 8;
            textLayer ().label (type::Tiny, x + 1, cy, 24, voiceSpecs[padVoice[lane]].tag, pad == lane ? cyan : muted,
                                true);
            box (start, cy, end - start + 1, 1, lane == pad ? 0xff456e7e : 0xff354d59);
            for (int j = 0; j < hits.count; ++j)
            {
                const auto& hit = hits.marks[j];
                if (hit.pad != lane) continue;
                const int height = 1 + hit.strength * 5 / 127;
                const int mark = end - hit.age * (end - start) / Screen::span;
                const Ink colour = lane == pad ? cyan : 0xffa9c5d2;
                box (mark, cy - height, 1, 2 * height + 1, colour);
                box (mark - 1, cy - 1, 3, 3, colour);
                if (lane == pad) box (mark - 1, cy - height + 1, 3, std::max (1, 2 * height - 1), colour);
            }
        }
        box (end + 7, y + 5, 1, h - 10, edge);
        textLayer ().label (type::Tiny, end + 9, y + h / 2 - 8, 46, "HITS", white, true);
        textLayer ().label (type::Tiny, end + 9, y + h / 2 + 8, 46, "2 SEC", muted, true);
    }
    void rail (int x, int y, int width, const Param& param, float v, bool light) const
    {
        const int length = int (std::round ((width - 2) * (v - param.min) / (param.max - param.min)));
        const int zero = param.min == -param.max ? (width - 2) / 2 : 0;
        box (x, y, width, 2, light ? 0xff99afb9 : 0xff44616d);
        box (x + std::min (length, zero), y, std::abs (length - zero), 2, light ? 0xff23596a : cyan);
        box (x + length, y - 1, 2, 4, light ? night : white);
    }
    void nav (int x, int w, const char* label, bool on, bool live) const
    {
        if (on)
            panel (x, 2, w, skin::active);
        else
            panel (x, 2, w, skin::nav);
        if (on) box (x + 10, 34, w - 20, 1, 0xff3c7380);
        textLayer ().label (type::Nav, x + 4, 20, w - 8, label, on ? ink : live ? cyan : white, true);
    }
    void track (const char* n, const char* name, bool play) const
    {
        auto t = textLayer ();
        focus (4, 46);
        t.label (type::Number, 6, 59, 42, n, cyan, true);
        t.label (type::Drum, 56, 60, 140, name, white);
        if (play)
            panel (202, 43, 74, skin::play);
        else
            panel (202, 43, 74, skin::sub);
        for (int j = 0; j < 9; ++j) box (207 + (8 - j) * 2 / 5, 55 + j, 3, 1, play ? tint[1] : cyan);
        t.label (type::Mode, 214, 60, 57, play ? "PLAY" : "SELECT", play ? tint[1] : white, true);
    }
    void tab (int x, int w, const char* name, bool on, bool mode) const
    {
        if (on)
            focus (x, w);
        else
            panel (x, 43, w, skin::sub);
        textLayer ().label (type::Sub, x + 3, 59, w - 6, name, mode ? tint[1] : on ? cyan : 0xffc8d9e0, true);
    }
    // `file`: the drum is its own file alone, so that stands in the badge instead of the circuit's model.
    void padKey (int x, int y, int k, const char* tag, bool selected, bool flash, int model, bool file, int level) const
    {
        const Ink mark = file ? 0xffe2eef2 : tint[model];
        auto t = textLayer ();
        char n[16];
        std::snprintf (n, sizeof n, "%02d", k + 1);
        if (flash)
            panel (x, y, 65, skin::flash);
        else if (selected)
            panel (x, y, 65, skin::selected);
        else
            panel (x, y, 65, skin::silver);
        const bool active = selected && !flash;
        t.label (type::PadNo, x + 7, y + 8, 18, n, active ? 0xffb3d7df : index);
        inset (x + 37, y + 3, 23, 11);
        t.label (type::ModelNo, x + 38, y + 8, 21, file ? "WAV" : modelChoices[model], mark, true);
        if (!active) t.label (type::Pad, x + 2, y + 27, 61, tag, 0xfff5fbfc, true);
        t.label (type::Pad, x + 2, y + 26, 61, tag, active ? cyan : ink, true);
        const Ink on = active ? mark : meter, off = active ? 0xff385767 : offTrack;
        for (int i = 0; i < 13; i++)
        {
            box (x + 7 + i * 4, y + 40, 3, 2, i < level ? on : off);
        }
    }
    void modelKey (int x, int y, int w, int m, bool on) const
    {
        if (!on)
            panel (x, y, w, skin::nav);
        else
        {
            if (m == 0)
                panel (x, y, w, skin::active);
            else if (m == 1)
                panel (x, y, w, skin::orange);
            else
                panel (x, y, w, skin::violet);
            const Ink line[] = {0xff3c7380, 0xff725f47, 0xff5a597f};
            box (x + 10, y + 32, w - 20, 1, line[m]);
        }
        textLayer ().label (type::Model, x + 4, y + 18, w - 8, modelChoices[m], on ? ink : tint[m], true);
    }
    void dial (int x, int y, float fraction, bool bipolar) const
    {
        const int pos = std::clamp (int (std::round (fraction * skin::ticks)), 0, skin::ticks);
        const int origin = bipolar ? skin::ticks / 2 : 0;
        const int low = std::min (pos, origin), high = std::max (pos, origin);
        for (int j = 0; j < 41; ++j)
        {
            auto* dst = pixels + (y + j - 20) * stride + x - 20;
            for (int i = 0; i < 41; ++i)
            {
                const auto& p = skin::dial[j][i];
                if (p.alpha) type::blend (dst[i], p.rgb, p.alpha);
                if (p.sweep) type::blend (dst[i], p.angle >= low && p.angle < high ? 0xff00647b : 0xff8ba4af, p.sweep);
            }
        }
        for (int i = skin::offset[pos]; i < skin::offset[pos + 1]; ++i)
        {
            const auto& dot = skin::needle[i];
            type::blend (pixels[(y + dot.y) * stride + x + dot.x], cyan, dot.alpha);
        }
    }
    void strip (int x, int y, int w, int i, const char* name, const Param& p, float v, bool held) const
    {
        auto t = textLayer ();
        const char badge[] = {'K', char ('1' + i), 0};
        char text[48];
        formatParam (p, v, text, sizeof text);
        if (held)
            panel (x, y, w, skin::flash);
        else
            panel (x, y, w, skin::silver);
        inset (x + 8, y + 5, 23, 14);
        t.label (type::Badge, x + 8, y + 12, 23, badge, white, true);
        t.label (type::Caption, x + 36, y + 12, w - 83, name, ink);
        t.value (x + 9, y + 31, w - 56, text, ink, note);
        const float f = (v - p.min) / (p.max - p.min);
        dial (x + w - 25, y + 23, f, p.min == -p.max);
    }
    void mixCell (int x, int y, int w, int k, const char* tag, bool row, bool active, bool held, const Param& p,
                  float v) const
    {
        auto t = textLayer ();
        char n[16], text[48];
        std::snprintf (n, sizeof n, "A%02d", k + 1);
        const bool pale = row && !active;
        if (active)
            panel (x, y, w, skin::selected);
        else if (row)
            panel (x, y, w, skin::silver);
        else
            panel (x, y, w, skin::cell);
        t.label (type::RowNo, x + 8, y + 10, 28, n, pale ? note : muted);
        t.label (type::Row, x + 38, y + 10, 40, tag, pale ? ink : cyan);
        if (row)
        {
            char badge[] = {'K', char ('1' + k % 4), 0};
            inset (x + w - 30, y + 4, 23, 13);
            t.label (type::Badge, x + w - 30, y + 10, 23, badge, held ? cyan : white, true);
        }
        formatParam (p, v, text, sizeof text);
        t.value (x + 8, y + 27, w - 16, text, pale ? ink : active ? cyan : white, pale ? note : muted, true);
        rail (x + 8, y + 40, w - 16, p, v, pale);
    }
};
inline uint32_t Editor::render (const sixteen_screen_surface_t& s, bool force, sixteen_screen_rect_t* dirty,
                                uint32_t maxDirty, const std::atomic<float>* values, const HitMeter& meter, const WaveFiles& files)
{
    if (!maxDirty || !dirty || !s.pixels || s.stride < w || s.width != w || s.height != h) return 0;
    const bool reduced = w != width || h != height;
    if (reduced && !smallCanvas) return 0;
    const Canvas c{{reduced ? smallCanvas.get () : s.pixels, reduced ? unsigned (width) : unsigned (s.stride)}};
    auto tt = c.textLayer ();
    const bool all = force || full;
    unsigned count = 0;
    auto damage = [&] (int x, int y, int wide, int high)
    {
        if (count < maxDirty) dirty[count] = {(int16_t)x, (int16_t)y, (uint16_t)wide, (uint16_t)high};
        ++count;
    };
    const auto value = [values] (clap_id id) { return values[paramIndex (id)].load (std::memory_order_relaxed); };
    Display now{};
    now.drag = drag;
    const auto ids = page ().ids ();
    const Param* controls[6];
    for (int i = 0; i < 6; ++i)
    {
        const int index = paramIndex (ids[i]);
        if (index < 0) return 0;
        controls[i] = &table ().rows[index];
        now.params[i] = values[index].load (std::memory_order_relaxed);
    }
    Screen::History hits;
    const unsigned end = meter.end.load (std::memory_order_acquire);
    if (end != seen)
    {
        seen = end;
        hasHistory = true;
        lastHit = s.now_ms;
        stamp = meter.latestMs.load (std::memory_order_relaxed);
    }
    const uint32_t age = s.now_ms - lastHit;
    if (hasHistory && age < Screen::span)
    {
        Screen reader;
        reader.pad = pad;
        reader.readHits (hits, meter, stamp + age);
        now.face = hits.frame;
        now.historyTime = age + 1;
        now.historyEnd = end;
    }
    const bool wavePage = page ().bank == Wave, listing = wavePage && files.open;
    now.wave = files.version;
    now.press = press;
    moving = hits.count && age < (group == Mixer || wavePage ? 135 : Screen::span);
    if (all)
    {
        c.box (0, 0, width, height, night);
        static_assert (std::size (skin::wordmark) < subY && std::size (skin::wordmark[0]) < tabsX);
        for (size_t y = 0; y < std::size (skin::wordmark); ++y)
            std::copy_n (skin::wordmark[y], std::size (skin::wordmark[y]), c.pixels + y*c.stride);
        for (int i = 0; i < groups; ++i)
        {
            const int x = tabs.edge (i);
            const bool on = group == i;
            c.nav (x, tabs.span (i), titles[i], on, i == Live);
        }
        char number[16];
        std::snprintf (number, sizeof number, "A%02d", pad + 1);
        c.track (number, voiceSpecs[voice ()].name, play);
        c.box (278, 42, 1, 239, 0xff2c424e);
        const int n = subCount ();
        const Row sub{split, n};
        for (int i = 0; i < n && !listing; ++i)
        {
            const int x = sub.edge (i);
            const bool mode = group == Live && i == pairCount;
            const int bank = group == Live ? Basic : subBank (i);
            const bool on = group == Live ? (mode ? spring : pair == i) : bank == page ().bank;
            const char* title = group == Live ? (mode ? (spring ? "RETURN" : "LATCH") : pairs[i].name)
                                : bank == CircuitA && page ().slots () <= 6 ? "Circuit"
                                                                            : names[bank];
            c.tab (x, sub.span (i), title, on, mode);
        }
        damage (0, 0, width, height);
    }
    for (int i = 0; i < voiceCount; ++i)
    {
        const int v = padVoice[i];
        now.model[i] = int (value (voiceId (v, V::model)));
        now.level[i] = int (std::round (13 * (value (voiceId (v, V::level)) - silentDb) / (6 - silentDb)));
        now.flash[i] = hits.flash[i];
        now.file[i] = files.slots[v].status == WaveFiles::ready && value (voiceId (v, V::waveMix)) >= 1.0f;
        if (!all && now.flash[i] == shown.flash[i] && now.model[i] == shown.model[i] && now.file[i] == shown.file[i]
            && now.level[i] == shown.level[i])
            continue;
        const int x = 4 + (i % 4) * padW, y = padTop + (3 - i / 4) * padH;
        const bool active = i == pad, flash = now.flash[i];
        c.padKey (x, y, i, voiceSpecs[v].tag, active, flash, now.model[i], now.file[i], now.level[i]);
        if (!all) damage (x, y, 65, 47);
    }
    if (group == Mixer)
    {
        for (int i = 0; i < voiceCount; ++i)
        {
            const auto id = page ().mixId (i);
            now.mix[i] = value (id);
            if (!all && now.mix[i] == shown.mix[i] && (shown.drag == i) == (drag == i)) continue;
            const auto& p = table ().rows[paramIndex (id)];
            const int x = mixer.edge (i % 4), y = padTop + (3 - i / 4) * padH;
            const bool row = i / 4 == pad / 4;
            c.mixCell (x, y, mixer.span (i % 4), i, voiceSpecs[padVoice[i]].tag, row, i == pad, i == drag, p,
                       now.mix[i]);
            if (!all) damage (x, y, mixer.span (i % 4), cardH);
        }
    }
    else if (listing)
    {
        if (all || now.wave != shown.wave || now.press != shown.press)
        {
            c.fileList (*this, files);
            if (!all) damage (split, subY, right - split, bottom - subY);
        }
    }
    else if (group != Live)
    {
        if (wavePage)
        {
            const auto& slot = files.slots[voice ()];
            if (all || now.wave != shown.wave || now.params[4] != shown.params[4] || now.params[5] != shown.params[5])
            {
                c.waveCard (split, padTop, waveW, controlsY - gap - padTop, slot, now.params[4], now.params[5] > 0.5f, notice);
                if (!all) damage (split, padTop, waveW, controlsY - gap - padTop);
            }
            if (all || now.wave != shown.wave || now.press != shown.press)
            {
                static constexpr const char* labels[] = {"LOAD", "CLEAR", "PREV", "NEXT"};
                for (int i = 0; i < 4; ++i)
                    c.key (waveKeys.edge (i % 2), padTop + (i / 2) * (waveKeyH + gap), waveKeys.span (i % 2), waveKeyH,
                           labels[i], i == Load || slot.status != WaveFiles::none, press == i);
                if (!all) damage (modelX, padTop, right - modelX, 2 * waveKeyH + gap);
            }
        }
        else if (all || now.model[pad] != shown.model[pad])
        {
            if (all)
            {
                tt.label (type::Tiny, 470, 92, 63, "MODEL", muted, true);
                c.print (478, 101, 41, 10, 91, 127);
            }
            for (int m = 0; m < modelCount; ++m)
            {
                const int x = models.edge (m);
                const bool on = m == now.model[pad];
                c.modelKey (x, padTop, models.span (m), m, on);
            }
            if (!all) damage (modelX, padTop, right - modelX, 36);
        }
        for (int i = 0; i < 6; ++i)
        {
            if (!all && shown.params[i] == now.params[i] && (shown.drag == i) == (drag == i)) continue;
            const auto& p = *controls[i];
            const int x = strips.edge (i % 3), y = controlsY + (i / 3) * stripH;
            const char* name = p.name + (ids[i] >= voiceIdBase ? 3 : 0);
            if (page ().bank == Reverb) name += 7;
            if (page ().bank == Delay) name = i == 5 ? "To Reverb" : name + 6;
            if (wavePage) name += 5;
            c.strip (x, y, strips.span (i % 3), i, name, p, now.params[i], drag == i);
            if (!all) damage (x, y, strips.span (i % 3), cardH);
        }
    }
    else
    {
        const auto& axes = pairs[pair];
        const int a = axes.x, b = axes.y;
        if (all || now.params[a] != shown.params[a] || now.params[b] != shown.params[b] || drag != shown.drag)
        {
            c.panel (split, padTop, liveW, skin::live);
            auto legend = [&] (int slot, int x, Ink ink)
            {
                const auto& p = *controls[slot];
                char text[48];
                formatParam (p, now.params[slot], text, sizeof text);
                if (drag == slot)
                {
                    c.box (x - 2, padTop + 5, 131, 26, dark);
                    c.box (x, livePadTop - 3, 127, 2, ink);
                }
                tt.label (type::Axis, x, 99, 57, p.name + 3, ink);
                tt.label (type::AxisNo, x + 61, 99, 71, text, drag == slot ? ink : white);
                return (now.params[slot] - p.min) / (p.max - p.min);
            };
            const float u = legend (a, split + 7, cyan), v = legend (b, liveMid + 7, tint[1]);
            c.box (xyX, xyY, xyW, xyH, night);
            for (int j = 2; j < xyH; j += 6)
                for (int i = 1; i < xyW; i += 6) c.box (xyX + i, xyY + j, 1, 1, edge);
            for (int i = 1; i < 8; ++i) c.box (xyX + i * xyW / 8, xyY, 1, xyH, i == 4 ? edge : tile);
            for (int i = 1; i < 4; ++i) c.box (xyX, xyY + i * xyH / 4, xyW, 1, tile);
            const int x = xyX + int (std::round (u * (xyW - 1)));
            const int y = xyY + int (std::round ((1 - v) * (xyH - 1)));
            c.box (xyX, y, xyW, 1, cyan);
            c.box (x, xyY, 1, xyH, cyan);
            c.disc (x, y, 7.2, night);
            c.disc (x, y, 5.8, drag == xyDrag ? white : tint[1]);
            c.disc (x, y, 2.6, night);
            if (!all) damage (split, padTop, liveW, bottom - padTop);
        }
    }
    if (group != Mixer && !wavePage)
    {
        const bool live = group == Live;
        if (all || shown.face != now.face)
        {
            const int x = live ? 569 : split, faceW = live ? right - x : 182,
                      faceH = live ? 109 : controlsY - gap - padTop;
            c.face (x, padTop, faceW, faceH, now.face);
            if (!all) damage (x, padTop, faceW, faceH);
        }
        if (all || now.historyTime != shown.historyTime || now.historyEnd != shown.historyEnd)
        {
            const int x = live ? 569 : 468, y = live ? 194 : padTop + 36 + gap;
            const int historyH = (live ? bottom : controlsY - gap) - y;
            c.history (x, y, right - x, historyH, pad, hits);
            if (!all) damage (x, y, right - x, historyH);
        }
    }
    shown = now;
    full = false;
    if (!count) return 0;
    if (reduced)
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) s.pixels[y * s.stride + x] = c.pixels[(y * height / h) * width + x * width / w];
    if (reduced || count > maxDirty)
    {
        dirty[0] = {0, 0, (uint16_t)w, (uint16_t)h};
        return 1;
    }
    return count;
}
} // namespace foundry::sp16
