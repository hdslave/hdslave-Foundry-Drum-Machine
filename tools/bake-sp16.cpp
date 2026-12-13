// Build-time resources for the SP-16 body. No font engine, heap or trigonometry in the editor.
#include <ft2build.h>
#include FT_FREETYPE_H
#include FT_OUTLINE_H
#include <png.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <vector>

namespace
{
using Ink = uint32_t;
struct Style
{
    const char* name;
    int face, cap;
    double tracking, weight = 0, stretch = 1;
};
// Barlow Condensed Bold Italic for primary information, upright Barlow SemiBold for annotations.
constexpr Style styles[] = {{"Nav", 0, 13, .39, .04, .96},
                            {"Sub", 0, 12, .83, 0, 1.08},
                            {"Number", 0, 16, .25, 0, 1.05},
                            {"Drum", 0, 17, .3, 0, 1.07},
                            {"Mode", 0, 12, .43, .05},
                            {"Pad", 0, 19, .36, .03, 1.15},
                            {"PadNo", 1, 7, .18, .07},
                            {"ModelNo", 1, 7, .22, .14},
                            {"Model", 0, 21, .7, .05, 1.12},
                            {"Tiny", 1, 9, .25, .15},
                            {"Badge", 0, 9, .45},
                            {"Caption", 0, 11, .60, .02, 1.06},
                            {"Large", 0, 19, .42, .02, 1.08},
                            {"UnitText", 1, 10, .1, .21},
                            {"Row", 0, 10, .48},
                            {"RowNo", 1, 8, .15, .10},
                            {"MixValue", 0, 18, .42, .02, 1.08},
                            {"Axis", 0, 12, .34},
                            {"AxisNo", 0, 14, .3},
                            {"LongCaption", 0, 11, .30, .03, .89},
                            {"LongValue", 0, 19, .20, .02, .93}};

void require (bool ok)
{
    if (!ok)
    {
        std::fprintf (stderr, "Cannot rasterize the SP-16 fonts.\n");
        std::exit (1);
    }
}

void fonts (const char* condensed, const char* upright)
{
    constexpr int scale = 6;
    FT_Library lib;
    FT_Face faces[2];
    require (!FT_Init_FreeType (&lib) && !FT_New_Face (lib, condensed, 0, &faces[0]) &&
             !FT_New_Face (lib, upright, 0, &faces[1]));
    std::puts ("namespace foundry::sp16::type {\nenum Role {");
    for (const auto& s : styles) std::printf ("%s, ", s.name);
    std::puts ("};\ninline constexpr int cap[] = {");
    for (const auto& s : styles) std::printf ("%d,", s.cap);
    std::puts ("};\nstruct Glyph { uint32_t offset; int8_t x,y; uint8_t w,h; uint16_t advance; };"
               "\ninline constexpr Glyph glyphs[][95] = {");
    std::vector<uint8_t> data;
    for (const auto& s : styles)
    {
        auto face = faces[s.face];
        require (!FT_Load_Char (face, 'H', FT_LOAD_NO_SCALE));
        const long em = std::lround (64. * s.cap * scale * face->units_per_EM / face->glyph->metrics.height);
        require (!FT_Set_Char_Size (face, std::lround (em * s.stretch), em, 72, 72));
        std::puts ("{");
        for (int c = 32; c <= 126; ++c)
        {
            require (FT_Get_Char_Index (face, c) && !FT_Load_Char (face, c, FT_LOAD_NO_HINTING | FT_LOAD_NO_BITMAP));
            const auto g = face->glyph;
            if (s.weight) require (!FT_Outline_Embolden (&g->outline, std::lround (s.weight * 64 * scale)));
            require (!FT_Render_Glyph (g, FT_RENDER_MODE_NORMAL));
            const auto& b = g->bitmap;
            const int top = s.cap * scale - g->bitmap_top;
            const int y0 = int (std::floor (double (top) / scale)), dy = top - y0 * scale;
            const int w = (b.width + scale - 1) / scale, h = (b.rows + dy + scale - 1) / scale;
            std::printf ("{%zu,%d,%d,%d,%d,%ld},\n", data.size (), g->bitmap_left, y0, w, h,
                         std::lround (g->advance.x / 64. + scale * (s.tracking + s.weight)));
            // Preserve fractional advances and bearings. Store two coverage samples per byte.
            for (int y = 0; y < h; ++y)
                for (int x = 0; x < w; ++x)
                {
                    int sum = 0;
                    for (int j = std::max (0, y * scale - dy); j < std::min (int (b.rows), (y + 1) * scale - dy); ++j)
                        for (int i = x * scale; i < std::min (int (b.width), (x + 1) * scale); ++i)
                            sum += b.buffer[j * b.pitch + i];
                    const int a = (sum + 17 * scale * scale / 2) / (17 * scale * scale);
                    if ((y * w + x) % 2)
                        data.back () |= a << 4;
                    else
                        data.push_back (a);
                }
        }
        std::puts ("},");
    }
    std::puts ("};\ninline constexpr uint8_t coverage[] = {");
    for (size_t i = 0; i < data.size (); ++i) std::printf ("%d,%s", data[i], (i % 32 == 31) ? "\n" : "");
    std::puts ("};\n}");
    for (auto face : faces) FT_Done_Face (face);
    FT_Done_FreeType (lib);
}

constexpr Ink night = 0xff0c1318, ink = 0xff10222d, white = 0xfff1f7f9, cyan = 0xff7ee7f8;
constexpr Ink amber = 0xffffbf72, purple = 0xffc5a7ff;
Ink mix (Ink a, Ink b, double f)
{
    f = std::clamp (f, 0., 1.);
    auto ch = [&] (int shift)
    { return unsigned (((a >> shift) & 255) * (1 - f) + ((b >> shift) & 255) * f + .5) << shift; };
    return 0xff000000 | ch (16) | ch (8) | ch (0);
}

// Eight pixels at each edge reproduce the diagonal cuts and the rim. Stretch only the flat centre.
void plate (const char* name, int h, Ink top, Ink bottom, Ink rim, double bevel, int cut = 6)
{
    std::printf ("inline constexpr uint32_t %s[%d][17] = {\n", name, h);
    for (int y = 0; y < h; ++y)
    {
        const double pos = (y + .5) / h;
        const Ink base = mix (top, bottom, pos);
        std::printf ("{");
        for (int i = 0; i < 17; ++i)
        {
            const int x = i < 8 ? i : i == 8 ? 50 : 84 + i;
            const double d = std::min (
                {x + .5, 100.5 - x, y + .5, h - .5 - y, .7071 * (std::min (x + y + 1, 101 + h - x - y - 1) - cut)});
            const double light = (.5 - pos) * 1.65 + (.5 - (x + .5) / 101) * .29;
            const double strength = bevel * std::abs (light);
            const double k = (light > 0 ? .26 : .64) * strength * std::clamp (2.65 - d, 0., 1.);
            const Ink fill = mix (base, light > 0 ? 0xffffffff : ink, k);
            const Ink border = mix (rim, light > 0 ? 0xfff3fbff : 0xff000508, strength * (light > 0 ? .25 : .58));
            std::printf ("0x%08x,", mix (night, mix (border, fill, d - .5), d + .5));
        }
        std::puts ("},");
    }
    std::puts ("};");
}

void panels ()
{
    auto dark = [] (const char* name, int h) { plate (name, h, 0xff304655, 0xff152631, 0xff405c6a, .54); };
    auto cap = [] (const char* name, int h, Ink c)
    { plate (name, h, mix (c, white, .44), mix (c, ink, .13), mix (c, white, .68), .58); };
    dark ("nav", 36);
    dark ("sub", 33);
    dark ("cell", 47);
    cap ("active", 36, cyan);
    cap ("orange", 36, amber);
    cap ("violet", 36, purple);
    cap ("flash", 47, cyan);
    plate ("silver", 47, 0xffe3eef2, 0xffb9cdd6, 0xffb8cdd6, .62);
    plate ("selected", 47, 0xff102734, 0xff154052, cyan, .12);
    plate ("focus", 33, 0xff102734, 0xff154052, cyan, .12);
    plate ("play", 33, 0xff5e3822, 0xff392216, amber, .4);
    plate ("live", 200, 0xff233945, 0xff14232d, 0xff3b5562, .36);
}

// The moving needle is sparse. Precompute just its covered pixels for each position.
// The fixed face, scale and sweep use the same sampling grid on either card colour.
constexpr double range = 3.14159265359 * 1.51;
constexpr int ticks = 120, samples = 3;
template <class F> void sample (int x, int y, F fn)
{
    for (int j = 0; j < samples; ++j)
        for (int i = 0; i < samples; ++i) fn (x + (i + .5) / samples - .5, y + (j + .5) / samples - .5);
}

void dial ()
{
    std::puts ("struct Pixel { uint32_t rgb; uint8_t alpha, sweep, angle; };"
               "\ninline constexpr Pixel dial[41][41] = {");
    for (int y = -20; y <= 20; ++y)
    {
        std::puts ("{");
        for (int x = -20; x <= 20; ++x)
        {
            int n = 0, sweep = 0, red = 0, green = 0, blue = 0;
            sample (x, y,
                    [&] (double u, double v)
                    {
                        const double r = std::hypot (u, v), q = std::atan2 (u, -v), depth = .53 - v * .041 - u * .015;
                        Ink c;
                        if (r < 10.1)
                            c = mix (0xff12232e, 0xff435c6b, depth + .05 * std::cos (2 * q + .4));
                        else if (r < 11)
                            c = mix (0xff1f3441, 0xff99b4c2, depth);
                        else if (r < 11.75)
                            c = 0xff12232e;
                        else if (r < 13)
                            c = mix (0xff0b1720, 0xff8dabb9, .68 * depth + .13 + .08 * std::cos (28 * q));
                        else if (r < 14.1)
                            c = 0xff0a161c;
                        else if (r < 15.45)
                            c = mix (0xffcfdee5, 0xff26414e, (15.45 - r) * .39);
                        else if (std::abs (q) <= range * .5 && r >= 16.05 && r <= 18.2)
                        {
                            ++sweep;
                            return;
                        }
                        else if (std::abs (q) <= range * .5 && r > 18.7 && r < 20.1 &&
                                 std::abs (std::remainder (q, range / 12)) < .028)
                            c = 0xff43616f;
                        else
                            return;
                        red += (c >> 16) & 255;
                        green += (c >> 8) & 255;
                        blue += c & 255;
                        ++n;
                    });
            auto mean = [n] (int a) { return n ? (a + n / 2) / n : 0; };
            const Ink rgb = 0xff000000 | (mean (red) << 16) | (mean (green) << 8) | mean (blue);
            const int angle = std::clamp (int ((std::atan2 (x, -y) / range + .5) * ticks), 0, ticks - 1);
            std::printf ("{0x%08x,%d,%d,%d},", rgb, n * 255 / 9, sweep * 255 / 9, angle);
        }
        std::puts ("},");
    }
    std::printf ("};\ninline constexpr int ticks = %d;\n", ticks);
    std::puts ("struct Dot { int8_t x, y; uint8_t alpha; };\ninline constexpr Dot needle[] = {");
    int offsets[ticks + 2]{}, count = 0;
    for (int t = 0; t <= ticks; ++t)
    {
        const double angle = (double (t) / ticks - .5) * range, s = std::sin (angle), c = std::cos (angle);
        for (int y = -13; y <= 13; ++y)
            for (int x = -13; x <= 13; ++x)
            {
                int n = 0;
                sample (x, y,
                        [&] (double u, double v)
                        {
                            const double d = u * s - v * c;
                            if (std::abs (u * c + v * s) < 1.25 && d > 2.4 && d <= 12.8) ++n;
                        });
                if (n)
                {
                    std::printf ("{%d,%d,%d},", x, y, n * 255 / 9);
                    ++count;
                }
            }
        std::puts ("");
        offsets[t + 1] = count;
    }
    std::puts ("};\ninline constexpr int offset[] = {");
    for (int start : offsets) std::printf ("%d,", start);
    std::puts ("};");
}

// The SP-16 wordmark is independent of the indexed MPC sprite sheet.
// Store the native pixels for one row copy per scanline on full redraws.
bool wordmark (const char* path)
{
    png_image image {};
    image.version = PNG_IMAGE_VERSION;
    if (!png_image_begin_read_from_file (&image, path)) return false;
    if (image.width != 320 || image.height != 40 || (image.format & PNG_FORMAT_FLAG_ALPHA))
    {
        png_image_free (&image);
        return false;
    }
    image.format = PNG_FORMAT_RGB;
    std::vector<uint8_t> rgb (PNG_IMAGE_SIZE (image));
    if (!png_image_finish_read (&image, nullptr, rgb.data(), 0, nullptr)) return false;
    std::puts ("inline constexpr uint32_t wordmark[40][320] = {");
    for (unsigned y = 0; y < image.height; ++y)
    {
        std::puts ("{");
        for (unsigned x = 0; x < image.width; ++x)
        {
            const auto* p = rgb.data() + 3*(y*image.width+x);
            std::printf ("0xff%02x%02x%02x,%s", p[0], p[1], p[2], x%16 == 15 ? "\n" : "");
        }
        std::puts ("},");
    }
    std::puts ("};");
    return true;
}
} // namespace

int main (int argc, char** argv)
{
    if (argc != 4) return 1;
    std::puts ("#pragma once\n#include <cstdint>");
    fonts (argv[1], argv[2]);
    std::puts ("namespace foundry::sp16::skin {");
    if (!wordmark (argv[3]))
    {
        std::fprintf (stderr, "Expected a 320 x 40 opaque SP-16 wordmark in %s\n", argv[3]);
        return 1;
    }
    panels ();
    dial ();
    std::puts ("}");
    return std::ferror (stdout) != 0;
}
