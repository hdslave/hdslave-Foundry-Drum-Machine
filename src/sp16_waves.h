// The drums' own files as the pages and the state see them. The host's main thread alone uses this. The engine's
// side of a file is in engine.h, and wave_lifecycle.h passes it across.
#pragma once

#include "engine.h"
#include "wave_file.h"

#include <cstdio>

namespace foundry::sp16
{
inline constexpr const char* samplesFolder = "Samples";
inline constexpr const char* stockFolder = "PIONEER DJ SAMPLER/Samples"; // where the unit's own software keeps them

// What a state names: a path for each drum, empty for none.
struct Paths { char of[voiceCount][wavefile::pathSize] {}; };

struct WaveFiles
{
    enum Status : uint8_t { none, waiting, ready, missing, unreadable, noRoom };
    struct Slot
    {
        char path[wavefile::pathSize] {}; // as a state keeps it, empty for none
        Status status = none;
        wavefile::Loaded info; // `wave` is the engine's, never read here
    };
    Slot slots[voiceCount];
    double rate = 0.0;    // the one the files were last read for
    unsigned version = 1; // counts what the page may have to draw again
    wavefile::Resampler resampler;

    static Status statusOf (wavefile::Result r)
    {
        using wavefile::Result;
        return r == Result::ok ? ready : r == Result::missing ? missing : r == Result::noRoom ? noRoom : unreadable;
    }
    static const char* root() { return folder; }
#ifdef FOUNDRY_MPC
    static void setRoot (const char* pluginPath)
    {
        // hdslaveOS may open a private copy of the library. Its plug-in
        // home still points to the card beside Samples.
        wavefile::sharedFolder (pluginPath, folder);
        constexpr char suffix[] = "/Plugin Data";
        const char* home = std::getenv ("HOME");
        const size_t n = home ? std::strlen (home) : 0;
        if (n >= sizeof suffix && n < sizeof folder && !std::strcmp (home + n - sizeof suffix + 1, suffix))
        {
            std::memcpy (folder, home, n - sizeof suffix + 1);
            folder[n - sizeof suffix + 1] = 0;
        }
    }
    static bool full (char (&out)[2 * wavefile::pathSize], const char* path)
    {
        if (std::strncmp (path, "Samples", 7) || (path[7] && path[7] != '/')
            || !wavefile::relativePath (path, std::strlen (path))) return false;
        if (const char* samples = std::getenv ("MELODEE_SAMPLES"); samples && *samples)
            return wavefile::join (out, samples, path + (path[7] ? 8 : 7));
        return wavefile::join (out, folder, path);
    }
#else
    static void setRoot (const char* pluginPath) { wavefile::sharedFolder (pluginPath, folder); }
    static bool full (char (&out)[2 * wavefile::pathSize], const char* path) { return wavefile::join (out, *path == '/' ? "" : folder, path); }

#endif
    size_t held (int except) const
    {
        size_t sum = 0;
        for (int d = 0; d < voiceCount; ++d)
            if (d != except && slots[d].status == ready) sum += slots[d].info.bytes;
        return sum;
    }
    Status read (const char* path, int drum, wavefile::Loaded& info)
    {
        char place[2 * wavefile::pathSize];
        if (!full (place, path)) return missing;
        return statusOf (wavefile::load (place, rate, wavefile::roomBytes - std::min (wavefile::roomBytes, held (drum)), resampler, info));
    }
    // Whether the file on the stick is still the one that was read.
    bool current (const Slot& slot) const
    {
        char place[2 * wavefile::pathSize];
        struct stat info;
        return slot.status == ready && full (place, slot.path) && ::stat (place, &info) == 0
            && (int64_t) info.st_size == slot.info.length && (int64_t) info.st_mtime == slot.info.changed;
    }

    // --- The list, for a host without a sample menu ---
    wavefile::Listing list;
    char where[wavefile::pathSize] {}; // the folder it shows, empty for the choice of places
    int bar = 0, top = 0;
    bool open = false, readable = true;
    static constexpr int rows = 5;

    // A folder as the page names it.
    static const char* placeName (const char* path)
    {
        return std::strcmp (path, stockFolder) == 0 ? "Stock samples" : path;
    }
    static bool exists (const char* path)
    {
        char place[2 * wavefile::pathSize];
        struct stat info;
        return full (place, path) && ::stat (place, &info) == 0 && S_ISDIR (info.st_mode);
    }
    void moveBar (int to, int first = 0)
    {
        bar = std::clamp (to, first, std::max (0, list.count - 1));
        scroll (std::clamp (top, bar - rows + 1, bar));
        ++version;
    }
    void scroll (int to)
    {
        to = std::clamp (to, 0, std::max (0, list.count - rows));
        if (to != top)
            top = to, ++version;
    }
    // Shows `path` with the bar on `name`.
    void show (const char* path, const char* name = nullptr)
    {
        if (path != where) std::snprintf (where, sizeof where, "%s", path);
        list.clear();
        readable = true;
        if (*where)
        {
            char place[2 * wavefile::pathSize];
            readable = full (place, where) && list.read (place);
        }
        else
            for (const char* place : { samplesFolder, stockFolder })
                if (exists (place)) list.add (place, true);
        int at = 0;
        for (int i = 0; name && i < list.count; ++i)
            if (std::strcmp (list.name (i), name) == 0) at = i;
        top = at - rows / 2;
        moveBar (at);
        open = true;
    }
    // Opens on the drum's file, else where the player last was, else on Samples.
    void browse (int drum)
    {
        char path[wavefile::pathSize];
        std::snprintf (path, sizeof path, "%s", slots[drum].path);
        if (char* slash = std::strrchr (path, '/'))
        {
            *slash = 0;
            show (path, slash + 1);
            if (readable) return;
        }
        if (*where && exists (where)) show (where);
        else show (samplesFolder);
    }
    // Up a folder. False: this is the top.
    bool back()
    {
        char from[wavefile::pathSize];
        std::snprintf (from, sizeof from, "%s", where);
        if (!*where) return false;
        if (std::strcmp (from, samplesFolder) == 0 || std::strcmp (from, stockFolder) == 0)
        {
            if (!exists (stockFolder)) return false;
            show ("", from);
            return true;
        }
        char* slash = std::strrchr (from, '/');
        if (!slash) return false;
        *slash = 0;
        show (from, slash + 1);
        return true;
    }
    // The path of the bar's row. False: there is none, or it is too long to keep.
    bool chosen (char (&path)[wavefile::pathSize]) const
    {
        if (bar < 0 || bar >= list.count) return false;
        const int n = std::snprintf (path, sizeof path, "%s%s%s", where, *where ? "/" : "", list.name (bar));
        return n > 0 && (size_t) n < sizeof path;
    }
    void close()
    {
        open = false;
        list.clear();
        ++version;
    }

private:
    static inline char folder[wavefile::pathSize] = "/root/data";
};
} // namespace foundry::sp16
