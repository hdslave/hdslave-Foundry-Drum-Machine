// Native-size Barlow masks from tools/bake-sp16.cpp. All measurements use ink bounds.
#pragma once
#include "sp16-art.h"
#include <algorithm>
#include <string_view>

namespace foundry::sp16::type
{
inline void blend (uint32_t& dst, uint32_t src, unsigned a)
{
    if (a == 255)
    {
        dst = src;
        return;
    }
    if (!a) return;
    const auto channel = [&] (int shift)
    { return ((((src >> shift) & 255) * a + ((dst >> shift) & 255) * (255 - a) + 127) / 255) << shift; };
    dst = 0xff000000 | channel (16) | channel (8) | channel (0);
}

struct Line
{
    Role role;
    std::string_view text;
    bool upper;
    int left = 0, width = 0;

    const Glyph& glyph (unsigned char ch) const
    {
        if (upper && ch >= 'a' && ch <= 'z') ch -= 'a' - 'A';
        return glyphs[role][(ch >= 32 && ch <= 126 ? ch : '?') - 32];
    }

    Line (Role r, std::string_view s, bool caps) : role (r), text (s), upper (caps)
    {
        int pen = 0;
        for (char ch : text)
        {
            const auto& g = glyph (ch);
            if (g.w)
            {
                if (!width) left = pen + g.x;
                width = std::max (width, (pen + g.x - left + 3) / 6 + g.w);
            }
            pen += g.advance;
        }
    }
};

struct Panel
{
    uint32_t* pixels;
    unsigned stride;

    // Preserve the cap height of a row. Only long labels need horizontal fitting.
    void draw (const Line& line, int x, int baseline, int limit, uint32_t colour, bool centre = false) const
    {
        const int width = std::min (line.width, limit);
        if (width <= 0) return;
        if (centre) x += (limit - width) / 2;
        const int y = baseline - cap[line.role];
        int pen = -line.left;
        for (char ch : line.text)
        {
            const auto& g = line.glyph (ch);
            const int start = (pen + g.x + 3) / 6;
            pen += g.advance;
            if (!g.w) continue;
            const int l = (start * width + line.width / 2) / line.width;
            const int r = ((start + g.w) * width + line.width / 2) / line.width;
            for (int j = 0; j < g.h; ++j)
            {
                auto* dst = pixels + (y + g.y + j) * stride + x + l;
                for (int i = 0; i < r - l; ++i)
                {
                    const int sample = r - l == g.w ? i : ((2 * i + 1) * g.w) / (2 * (r - l));
                    const int k = j * g.w + sample;
                    const int a = (coverage[g.offset + k / 2] >> (4 * (k % 2))) & 15;
                    blend (dst[i], colour, a * 17);
                }
            }
        }
    }

    void label (Role role, int x, int cy, int width, const char* text, uint32_t colour, bool centre = false) const
    {
        const bool caps = role == Sub || role == Drum || role == Caption || role == Axis;
        Line line (role, text, caps);
        if (role == Caption && line.width > width) line = Line (LongCaption, text, true);
        draw (line, x, cy + (cap[line.role] + 1) / 2, width, colour, centre);
    }

    void value (int x, int cy, int width, std::string_view text, uint32_t colour, uint32_t subdued,
                bool mix = false) const
    {
        const bool number = text.find_first_of ("0123456789+-") == 0;
        const bool filter = text.substr (0, 3) == "LP " || text.substr (0, 3) == "HP ";
        const auto space = number || filter ? text.rfind (' ') : text.npos;
        const Line unit (UnitText, space == text.npos ? std::string_view{} : text.substr (space + 1), false);
        const int room = width - (unit.width ? unit.width + 5 : 0);
        const auto main = text.substr (0, space);
        Line digits (mix ? MixValue : Large, main, !number);
        if (digits.width > room) digits = Line (LongValue, main, !number);
        if (digits.width > room) digits = Line (AxisNo, main, !number);
        const int baseline = cy + cap[digits.role] / 2;
        draw (digits, x, baseline, room, colour);
        if (unit.width) draw (unit, x + std::min (room, digits.width) + 5, baseline, unit.width, subdued);
    }
};
} // namespace foundry::sp16::type
