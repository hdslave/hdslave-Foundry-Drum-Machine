// The player's own WAV files (SP-16 edition): finding them on the stick, reading them, and turning them into what
// wave.h plays. For the main thread only. It opens files to read and never writes, renames or deletes one.
#pragma once

#include "wave.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <new>

#include <dirent.h>
#include <fcntl.h>
#include <strings.h>
#include <sys/stat.h>
#include <unistd.h>

namespace foundry::wavefile
{
static_assert (sizeof (off_t) == 8, "a 32-bit build needs _FILE_OFFSET_BITS=64, or it cannot open a file whose number or size is large");
constexpr double longest = 10.0;              // seconds of a file that are kept
constexpr size_t roomBytes = 8u << 20;        // what one plug-in instance may hold
constexpr size_t pathSize = 1024;             // a stored path and its zero
constexpr int outlineSize = 246;              // columns of the page's picture

struct Free { void operator() (void* p) const { std::free (p); } };
template <typename T> using Block = std::unique_ptr<T[], Free>;
template <typename T> Block<T> block (size_t count)
{
    return Block<T> (count <= SIZE_MAX / sizeof (T) ? static_cast<T*> (std::malloc (count * sizeof (T))) : nullptr);
}

// --- Paths --------------------------------------------------------------------------------------------------------

inline bool wellFormedUtf8 (const char* text, size_t size)
{
    const auto* s = reinterpret_cast<const unsigned char*> (text);
    for (size_t i = 0; i < size;)
    {
        const unsigned c = s[i++];
        if (c < 0x80) continue;
        const int more = c >= 0xf0 ? 3 : c >= 0xe0 ? 2 : 1;
        if (c < 0xc2 || c > 0xf4 || size - i < (size_t) more) return false;
        uint32_t code = c & (0x3f >> more);
        for (int k = 0; k < more; ++k, ++i)
        {
            if ((s[i] & 0xc0) != 0x80) return false;
            code = code << 6 | (s[i] & 0x3f);
        }
        if ((more == 2 && code < 0x800) || (more == 3 && code < 0x10000) || code > 0x10ffff || (code >= 0xd800 && code < 0xe000))
            return false;
    }
    return true;
}

// A path as a state may hold it: below the shared folder, `/` between its parts, none of them empty, `.` or `..`.
inline bool relativePath (const char* path, size_t size)
{
    if (size == 0 || size >= pathSize || !wellFormedUtf8 (path, size)) return false;
    size_t part = 0;
    for (size_t i = 0; i <= size; ++i)
    {
        if (i < size && path[i] != '/')
        {
            if ((unsigned char) path[i] < 0x20 || path[i] == 0x7f || path[i] == '\\') return false;
            continue;
        }
        const size_t length = i - part;
        if (length == 0 || (path[part] == '.' && (length == 1 || (length == 2 && path[part + 1] == '.')))) return false;
        part = i + 1;
    }
    return true;
}

// A path as a state holds it: below the shared folder, or a whole one for a file kept anywhere else.
inline bool storedPath (const char* path, size_t size)
{
    return size && size < pathSize && (*path == '/' ? relativePath (path + 1, size - 1) : relativePath (path, size));
}
// `file`, a whole path, as a state keeps it. False: a state cannot.
inline bool toStored (const char* folder, const char* file, char (&out)[pathSize])
{
    auto below = [&] (const char* root) -> const char* {
        const size_t n = std::strlen (root);
        if (n < 2 || std::strncmp (file, root, n) != 0) return nullptr;
        return root[n - 1] == '/' ? file + n : file[n] == '/' ? file + n + 1 : nullptr;
    };
    const char* keep = below (folder);
    if (!keep) // the host may know the stick by another name
        if (const std::unique_ptr<char, Free> real { ::realpath (folder, nullptr) }) keep = below (real.get());
    if (*file != '/' || !(keep ? relativePath (keep, std::strlen (keep)) : storedPath (file, std::strlen (file)))) return false;
    std::snprintf (out, sizeof out, "%s", keep ? keep : file);
    return true;
}

// The folder every plug-in on the stick shares: the one above the `Plugins` folder this plug-in was loaded from, else
// the stick the boot menu started the host from, else the unit's own.
inline void sharedFolder (const char* pluginPath, char (&folder)[pathSize])
{
    auto keep = [&] (const char* from, size_t size) {
        if (size >= pathSize) return false;
        std::memcpy (folder, from, size);
        folder[size] = 0;
        return true;
    };
    if (pluginPath)
        for (size_t end = std::strlen (pluginPath); end > 0;)
        {
            size_t from = end;
            while (from > 0 && pluginPath[from - 1] != '/') --from;
            if (pluginPath[end] == '/' && end - from == 7 && strncasecmp (pluginPath + from, "Plugins", 7) == 0)
            {
                if (from == 0 ? keep (".", 1) : keep (pluginPath, from == 1 ? 1 : from - 1)) return;
                break;
            }
            end = from ? from - 1 : 0;
        }
    const char* stick = std::getenv ("BOOTMENU_STICK");
    if (!stick || !*stick || !keep (stick, std::strlen (stick))) keep ("/root/data", 10);
}

inline bool join (char (&out)[2 * pathSize], const char* folder, const char* name)
{
    const int n = std::snprintf (out, sizeof out, "%s%s%s", folder, *folder && *name && folder[std::strlen (folder) - 1] != '/' ? "/" : "", name);
    return n >= 0 && (size_t) n < sizeof out;
}
inline const char* nameOf (const char* path)
{
    const char* slash = std::strrchr (path, '/');
    return slash ? slash + 1 : path;
}
inline bool isWav (const char* name)
{
    const size_t n = std::strlen (name);
    return n > 4 && strcasecmp (name + n - 4, ".wav") == 0;
}

// --- A folder -----------------------------------------------------------------------------------------------------

struct Listing
{
    static constexpr int most = 2000;
    struct Entry { uint32_t name; bool folder; };
    Block<char> names;
    Block<Entry> entries;
    uint32_t used = 0, room = 0;
    int count = 0;
    bool limited = false;

    void clear() { names.reset(); entries.reset(); used = room = 0; count = 0; limited = false; }
    const char* name (int i) const { return names.get() + entries[i].name; }
    bool folder (int i) const { return entries[i].folder; }
    bool add (const char* text, bool isFolder)
    {
        const uint32_t size = (uint32_t) std::strlen (text) + 1;
        if (count >= most) return false;
        if (!entries && !(entries = block<Entry> (most))) return false;
        if (used + size > room)
        {
            const uint32_t next = std::max (used + size, room ? 2 * room : 4096u);
            auto* grown = static_cast<char*> (std::realloc (names.get(), next));
            if (!grown) return false;
            (void) names.release();
            names.reset (grown);
            room = next;
        }
        std::memcpy (names.get() + used, text, size);
        entries[count++] = { used, isFolder };
        used += size;
        return true;
    }
    // The folders and WAV files in `path`, folders first, by name without regard to case. False: it cannot be read.
    // Names a state could not hold are left out, and so is what hides behind a leading dot.
    bool read (const char* path)
    {
        clear();
        DIR* dir = ::opendir (path);
        if (!dir) return false;
        while (const dirent* item = ::readdir (dir))
        {
            const char* text = item->d_name;
            if (text[0] == '.' || !relativePath (text, std::strlen (text))) continue;
            bool isFolder = item->d_type == DT_DIR;
            if (item->d_type != DT_DIR && item->d_type != DT_REG)
            {
                char full[2 * pathSize];
                struct stat info;
                if (!join (full, path, text) || ::stat (full, &info) != 0) continue;
                isFolder = S_ISDIR (info.st_mode);
                if (!isFolder && !S_ISREG (info.st_mode)) continue;
            }
            if ((isFolder || isWav (text)) && !add (text, isFolder)) { limited = true; break; }
        }
        ::closedir (dir);
        if (count < 2) return true;
        const char* base = names.get();
        std::sort (entries.get(), entries.get() + count, [base] (const Entry& a, const Entry& b) {
            if (a.folder != b.folder) return a.folder;
            const int order = strcasecmp (base + a.name, base + b.name);
            return order ? order < 0 : std::strcmp (base + a.name, base + b.name) < 0;
        });
        return true;
    }
    // The file `by` places on from `name`, round the folder's files and past its folders. -1: there is none.
    int step (const char* name, int by) const
    {
        int files = 0;
        while (files < count && folder (files)) ++files;
        const int n = count - files;
        if (n <= 0) return -1;
        int at = files;
        while (at < count && strcasecmp (this->name (at), name) < 0) ++at;
        while (at < count && std::strcmp (this->name (at), name) != 0 && strcasecmp (this->name (at), name) == 0) ++at;
        const bool here = at < count && std::strcmp (this->name (at), name) == 0;
        if (!here && by > 0) --by; // the file is gone: its neighbours are the ones around its place
        return files + (((at - files + by) % n) + n) % n;
    }
};

// --- Sample rates --------------------------------------------------------------------------------------------------

// A windowed sinc, 32 zero crossings a side, in 256 phases with a straight line between two of them. Its table is
// kept for the next file of the same rate.
struct Resampler
{
    static constexpr int phases = 256, reach = 32;
    double from = 0.0, to = 0.0;
    int half = 0;
    Block<float> table;

    bool prepare (double in, double out)
    {
        if (table && in == from && out == to) return true;
        table.reset();
        const double narrow = std::min (1.0, out / in); // below the lower of the two Nyquist rates
        half = (int) std::ceil (reach / narrow);
        table = block<float> ((size_t) (phases + 1) * 2 * half);
        if (!table) return false;
        from = in, to = out;
        auto bessel = [] (double x) {
            double sum = 1.0, term = 1.0;
            for (int k = 1; k < 40; ++k) sum += term *= (x / (2 * k)) * (x / (2 * k));
            return sum;
        };
        constexpr double beta = 9.0, turn = 3.14159265358979323846;
        const double scale = 1.0 / bessel (beta);
        for (int phase = 0; phase <= phases; ++phase)
        {
            float* row = table.get() + (size_t) phase * 2 * half;
            double sum = 0.0;
            for (int k = 0; k < 2 * half; ++k)
            {
                const double x = (k - half + 1) - (double) phase / phases, u = x / half;
                const double sinc = std::fabs (x) < 1e-9 ? 1.0 : std::sin (turn * x * narrow) / (turn * x * narrow);
                const double weight = std::fabs (u) >= 1.0 ? 0.0 : sinc * bessel (beta * std::sqrt (1.0 - u * u)) * scale;
                row[k] = (float) weight;
                sum += weight;
            }
            for (int k = 0; k < 2 * half; ++k) row[k] = (float) (row[k] / sum); // a constant stays what it is
        }
        return true;
    }
    // The sound `at` frames into `in`, which is silent outside its `count` frames. At most ten seconds of a file come
    // here, so a frame's number fits an int.
    float sample (const float* in, int count, double at) const
    {
        const int whole = (int) at;
        const double place = (at - whole) * phases;
        const int row = std::min (phases - 1, (int) place);
        const float* a = table.get() + (size_t) row * 2 * half;
        const float* b = a + 2 * half;
        const int first = whole - half + 1;
        const int low = std::max (0, -first), high = std::min (2 * half, count - first);
        float left = 0.0f, right = 0.0f;
        int k = low;
#ifdef FOUNDRY_NEON
        auto left4 = vdupq_n_f32 (0.0f), right4 = left4;
        for (; k + 4 <= high; k += 4)
        {
            const auto four = vld1q_f32 (in + first + k);
            left4 = vmlaq_f32 (left4, vld1q_f32 (a + k), four);
            right4 = vmlaq_f32 (right4, vld1q_f32 (b + k), four);
        }
        auto sum = [] (float32x4_t v) {
            const auto two = vadd_f32 (vget_low_f32 (v), vget_high_f32 (v));
            return vget_lane_f32 (vpadd_f32 (two, two), 0);
        };
        left = sum (left4), right = sum (right4);
#endif
        for (; k < high; ++k)
            left += a[k] * in[first + k], right += b[k] * in[first + k];
        return left + (float) (place - row) * (right - left);
    }
};

// --- A file -------------------------------------------------------------------------------------------------------

enum class Result : uint8_t { ok, missing, unreadable, noRoom };

struct Loaded
{
    Wave* wave = nullptr; // the caller's to free
    size_t bytes = 0;
    float seconds = 0.0f;
    bool cut = false; // only its first ten seconds
    int64_t length = 0, changed = 0; // the file on the stick, to tell whether it is still the same one
    int8_t low[outlineSize] {}, high[outlineSize] {};
};

inline void release (const Wave* wave)
{
    if (wave && wave != &noWave) std::free (const_cast<Wave*> (wave));
}
inline size_t sizeFor (uint32_t frames) { return sizeof (Wave) + sizeof (int16_t) * ((size_t) frames + 2 * Wave::guard); }
inline Wave* silence (uint32_t frames)
{
    void* memory = std::calloc (1, sizeFor (frames));
    return memory ? new (memory) Wave { reinterpret_cast<const int16_t*> (static_cast<Wave*> (memory) + 1) + Wave::guard, frames } : nullptr;
}

struct Reader
{
    int file = -1;
    uint64_t size = 0;
    uint16_t channels = 0, frameBytes = 0;
    int width = 0; // bytes a sample
    bool real = false;
    uint32_t rate = 0;
    uint64_t data = 0, frames = 0;
    int64_t changed = 0;

    Reader() = default;
    Reader (const Reader&) = delete;
    Reader& operator= (const Reader&) = delete;
    ~Reader() { if (file >= 0) ::close (file); }

    static uint32_t u16 (const uint8_t* b) { return b[0] | b[1] << 8; }
    static uint32_t u32 (const uint8_t* b) { return u16 (b) | u16 (b + 2) << 16; }
    bool at (uint64_t place, void* to, size_t count) const
    {
        auto* b = static_cast<uint8_t*> (to);
        while (count)
        {
            const ssize_t got = ::pread (file, b, count, (off_t) place);
            if (got < 0 && errno == EINTR) continue;
            if (got <= 0) return false;
            b += got, place += (uint64_t) got, count -= (size_t) got;
        }
        return true;
    }
    Result open (const char* path)
    {
        // A state may name any path, so only a plain file is opened: opening a device can already have an effect.
        struct stat info;
        const int found = ::stat (path, &info);
        if (found == 0 && !S_ISREG (info.st_mode)) return Result::unreadable;
        file = found == 0 ? ::open (path, O_RDONLY | O_CLOEXEC | O_NONBLOCK) : -1;
        if (file < 0) return errno == ENOENT || errno == ENOTDIR ? Result::missing : Result::unreadable;
        if (::fstat (file, &info) != 0 || !S_ISREG (info.st_mode)) return Result::unreadable;
        size = (uint64_t) info.st_size;
        changed = (int64_t) info.st_mtime;
        uint8_t head[40];
        if (size < 12 || !at (0, head, 12) || std::memcmp (head, "RIFF", 4) != 0 || std::memcmp (head + 8, "WAVE", 4) != 0)
            return Result::unreadable;
        bool format = false, sound = false;
        uint64_t bytes = 0, place = 12;
        for (int chunk = 0; chunk < 1000 && !(format && sound) && size - place >= 8; ++chunk)
        {
            if (!at (place, head, 8)) return Result::unreadable;
            const uint64_t body = place + 8, length = u32 (head + 4), left = size - body;
            if (!format && std::memcmp (head, "fmt ", 4) == 0)
            {
                const size_t want = (size_t) std::min<uint64_t> (length, sizeof head);
                if (want < 16 || want > left || !at (body, head, want)) return Result::unreadable;
                uint32_t tag = u16 (head);
                if (tag == 0xfffe && want >= 26) tag = u16 (head + 24); // the extensible form keeps it further on
                channels = (uint16_t) u16 (head + 2);
                rate = u32 (head + 4);
                frameBytes = (uint16_t) u16 (head + 12);
                if (!channels || frameBytes % channels || rate < 2000 || rate > 384000) return Result::unreadable;
                width = frameBytes / channels;
                real = tag == 3;
                if (!(tag == 1 && width >= 1 && width <= 4) && !(real && width == 4)) return Result::unreadable;
                format = true;
            }
            else if (!sound && std::memcmp (head, "data", 4) == 0)
            {
                data = body;
                bytes = std::min (length, left); // a recorder that lost power leaves a length that is not true
                sound = true;
            }
            if (length + (length & 1) >= left) break;
            place = body + length + (length & 1);
        }
        if (!format || !sound) return Result::unreadable;
        frames = bytes / frameBytes;
        return frames ? Result::ok : Result::unreadable;
    }
    float value (const uint8_t* b) const
    {
        if (real)
        {
            const uint32_t bits = u32 (b);
            float v;
            std::memcpy (&v, &bits, sizeof v);
            return std::isfinite (v) ? std::clamp (v, -4.0f, 4.0f) : 0.0f;
        }
        if (width == 1) return ((int) b[0] - 128) * (1.0f / 128.0f);
        uint32_t bits = 0;
        for (int k = 0; k < width; ++k) bits |= (uint32_t) b[k] << (8 * (4 - width + k));
        return (float) (int32_t) bits * 0x1p-31f;
    }
    // Every frame up to `count` in turn, folded to mono: the first two channels at half each.
    template <typename Take> bool each (uint64_t count, Take&& take) const
    {
        constexpr size_t room = 1 << 16;
        const size_t most = std::max<size_t> (1, room / frameBytes);
        auto bytes = block<uint8_t> (most * frameBytes);
        if (!bytes) return false;
        for (uint64_t done = 0; done < count;)
        {
            const size_t n = (size_t) std::min<uint64_t> (most, count - done);
            if (!at (data + done * frameBytes, bytes.get(), n * frameBytes)) return false;
            for (size_t i = 0; i < n; ++i)
            {
                const uint8_t* b = bytes.get() + i * frameBytes;
                take (done + i, channels > 1 ? 0.5f * (value (b) + value (b + width)) : value (b));
            }
            done += n;
        }
        return true;
    }
};

// Reads the file at `path` into a wave at `rate` that takes at most `room` bytes.
inline Result load (const char* path, double rate, size_t room, Resampler& resampler, Loaded& out)
{
    out = {};
    Reader reader;
    if (const auto opened = reader.open (path); opened != Result::ok) return opened;
    out.length = (int64_t) reader.size, out.changed = reader.changed;
    uint64_t count = reader.frames;
    const auto limit = (uint64_t) (longest * reader.rate);
    out.cut = count > limit;
    count = std::min (count, limit);
    const auto frames = (uint32_t) std::ceil ((double) count * rate / reader.rate);
    const size_t bytes = sizeFor (frames);
    if (bytes > room) return Result::noRoom;
    Wave* wave = silence (frames);
    if (!wave) return Result::noRoom;
    auto* to = const_cast<int16_t*> (wave->data);
    auto word = [] (float v) {
        v = std::clamp (v * 32768.0f, -32768.0f, 32767.0f);
        return (int16_t) (int) (v + (v < 0.0f ? -0.5f : 0.5f));
    };
    bool read;
    if ((double) reader.rate == rate)
        read = reader.each (count, [&] (uint64_t i, float v) { to[i] = word (v); });
    else
    {
        auto original = block<float> ((size_t) count);
        if (!original || !resampler.prepare (reader.rate, rate))
        {
            release (wave);
            return Result::noRoom;
        }
        read = reader.each (count, [&] (uint64_t i, float v) { original[i] = v; });
        for (uint32_t i = 0; read && i < frames; ++i)
            to[i] = word (resampler.sample (original.get(), (int) count, (double) i * reader.rate / rate));
    }
    if (!read)
    {
        release (wave);
        return Result::unreadable;
    }
    if (out.cut)
    {
        const auto fade = std::min (frames, (uint32_t) (0.005 * rate));
        for (uint32_t i = 0; i < fade; ++i)
            to[frames - 1 - i] = (int16_t) (to[frames - 1 - i] * (int64_t) i / fade);
    }
    for (int k = 0; k < outlineSize; ++k)
    {
        const auto first = (uint32_t) ((uint64_t) frames * k / outlineSize);
        const auto last = std::max (first + 1, (uint32_t) ((uint64_t) frames * (k + 1) / outlineSize));
        const auto [low, high] = std::minmax_element (to + first, to + std::min (last, frames));
        out.low[k] = (int8_t) (*low / 256);
        out.high[k] = (int8_t) (*high / 256);
    }
    out.wave = wave;
    out.bytes = bytes;
    out.seconds = (float) (frames / rate);
    return Result::ok;
}
} // namespace foundry::wavefile
