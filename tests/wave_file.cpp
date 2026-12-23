// The reader of the drums' own files (src/wave_file.h) by itself: every format, the rates, the names a state may
// hold, and files cut short or full of noise. `make sanitize` runs it under AddressSanitizer and UBSan.
#include "wave_file.h"

#include <atomic>
#include <climits>
#include <functional>
#include <random>
#include <string>
#include <thread>
#include <vector>

namespace
{
using namespace foundry;
using namespace foundry::wavefile;
#define CHECK(x) do { if (!(x)) { std::fprintf (stderr, "%s:%d: %s\n", __FILE__, __LINE__, #x); std::exit (1); } } while (0)
using Bytes = std::vector<uint8_t>;

std::string folder;
std::string write (const Bytes& bytes, const char* name = "test.wav")
{
    const auto path = folder+"/"+name;
    FILE* f = std::fopen (path.c_str(), "wb");
    CHECK (f && (bytes.empty() || std::fwrite (bytes.data(), 1, bytes.size(), f) == bytes.size()) && std::fclose (f) == 0);
    return path;
}
void put (Bytes& to, uint64_t v, int size) { for (int i = 0; i < size; ++i) to.push_back (uint8_t (v >> (8*i))); }
void text (Bytes& to, const char* s) { while (*s) to.push_back (uint8_t (*s++)); }

struct Form { int tag, bits, channels; bool extensible, extra; };
Bytes make (const Form& form, uint32_t rate, uint32_t frames, const std::function<double (uint32_t, int)>& sound)
{
    const uint32_t bytes = uint32_t (form.bits/8), block = bytes*form.channels, size = frames*block;
    Bytes b;
    text (b, "RIFF"); put (b, 0, 4); text (b, "WAVE");
    if (form.extra) // chunks nobody here reads, one of an odd length
    {
        text (b, "bext"); put (b, 5, 4); text (b, "abcde"); put (b, 0, 1);
        text (b, "LIST"); put (b, 4, 4); text (b, "INFO");
    }
    text (b, "fmt "); put (b, form.extensible ? 40 : 16, 4);
    put (b, form.extensible ? 0xfffe : form.tag, 2); put (b, form.channels, 2); put (b, rate, 4); put (b, rate*block, 4);
    put (b, block, 2); put (b, form.bits, 2);
    if (form.extensible)
    {
        put (b, 22, 2); put (b, form.bits, 2); put (b, 3, 4); put (b, form.tag, 2);
        for (int v : { 0, 0, 0, 0, 0x10, 0, 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 }) put (b, uint32_t (v), 1);
    }
    text (b, "data"); put (b, size, 4);
    for (uint32_t i = 0; i < frames; ++i)
        for (int c = 0; c < form.channels; ++c)
        {
            const double v = sound (i, c);
            if (form.tag == 3)
            {
                const float real = float (v);
                uint32_t bits;
                std::memcpy (&bits, &real, 4);
                put (b, bits, 4);
            }
            else if (form.bits == 8) put (b, uint32_t (std::lrint (v*127)+128), 1);
            else put (b, uint32_t (int32_t (std::llrint (v*((1ll << (form.bits-1))-1)))), int (bytes));
        }
    if (size & 1) put (b, 0, 1);
    const uint32_t whole = uint32_t (b.size())-8;
    for (int i = 0; i < 4; ++i) b[4+i] = uint8_t (whole >> (8*i));
    return b;
}
// What came back, checked against what `load` promises whatever it was given.
struct Read
{
    Result result;
    Loaded info;
    Read (const std::string& path, double rate = 44100, size_t room = roomBytes)
    {
        static Resampler resampler;
        result = load (path.c_str(), rate, room, resampler, info);
        CHECK ((result == Result::ok) == (info.wave != nullptr));
        if (!info.wave) return;
        CHECK (info.wave->frames && info.bytes == sizeFor (info.wave->frames) && info.bytes <= room);
        CHECK (info.seconds > 0 && info.seconds < longest+.001);
        for (uint32_t i = 0; i < Wave::guard; ++i) CHECK (info.wave->data[-1-(int) i] == 0 && info.wave->data[info.wave->frames+i] == 0);
        for (int k = 0; k < outlineSize; ++k) CHECK (info.low[k] <= info.high[k]);
    }
    ~Read() { release (info.wave); }
    Read (const Read&) = delete;
    Read& operator= (const Read&) = delete;
};

double tone (double hz, double rate, uint32_t i) { return .5*std::sin (6.283185307179586*hz*i/rate); }

void formats()
{
    auto sound = [] (uint32_t i, int c) { return c == 0 ? tone (300, 44100, i) : c == 1 ? -.25 : 1.; }; // a third channel is left out
    for (bool extensible : { false, true })
        for (bool extra : { false, true })
            for (int channels : { 1, 2, 3 })
                for (auto [tag, bits] : std::vector<std::pair<int, int>> { { 1, 8 }, { 1, 16 }, { 1, 24 }, { 1, 32 }, { 3, 32 } })
                {
                    const Read r (write (make ({ tag, bits, channels, extensible, extra }, 44100, 999, sound)));
                    CHECK (r.result == Result::ok && r.info.wave->frames == 999 && !r.info.cut);
                    for (uint32_t i = 0; i < 999; ++i)
                    {
                        const double want = channels == 1 ? sound (i, 0) : .5*(sound (i, 0)+sound (i, 1));
                        CHECK (std::fabs (r.info.wave->data[i]/32768.-want) < (bits == 8 ? 1.1/128 : 2./32768));
                    }
                }
    // What it does not play: other codecs, 64-bit floats, no sound at all.
    for (const Form& form : { Form { 2, 16, 1, false, false }, Form { 3, 16, 1, false, false }, Form { 0x55, 8, 2, false, false }, Form { 1, 40, 1, false, false } })
        CHECK (Read (write (make (form, 44100, 100, [] (uint32_t, int) { return 0.; }))).result == Result::unreadable);
    CHECK (Read (write (make ({ 1, 16, 1, false, false }, 44100, 0, sound))).result == Result::unreadable);
    CHECK (Read (write ({})).result == Result::unreadable && Read (folder).result == Result::unreadable);
    CHECK (Read (folder+"/none.wav").result == Result::missing && Read (folder+"/none/none.wav").result == Result::missing);
    // Floats that are no numbers, or far too loud, do not come through.
    auto wild = make ({ 3, 32, 1, false, false }, 44100, 4, sound);
    const uint32_t values[] = { 0x7fc00000, 0x7f800000, 0xff800000, 0x7f7fffff };
    for (int i = 0; i < 16; ++i) wild[wild.size()-16+i] = uint8_t (values[i/4] >> (8*(i%4)));
    const Read r (write (wild));
    CHECK (r.info.wave && r.info.wave->data[0] == 0 && r.info.wave->data[1] == 0 && r.info.wave->data[2] == 0 && r.info.wave->data[3] == 32767);
}

void rates()
{
    for (double to : { 44100., 48000., 96000. })
        for (uint32_t from : { 8000u, 22050u, 44100u, 48000u, 96000u, 192000u })
        {
            // Up to most of the lower Nyquist rate the tone is the one that went in.
            const double low = std::min<double> (to, from);
            for (double hz : { 100., .2*low, .42*low })
            {
                const Read r (write (make ({ 1, 24, 1, false, false }, from, from/4, [&] (uint32_t i, int) { return tone (hz, from, i); })), to);
                CHECK (r.info.wave && std::abs (int (r.info.wave->frames)-int (to/4)) <= 8);
                double worst = 0;
                const uint32_t edge = uint32_t (40*to/low);
                for (uint32_t i = edge; i+edge < r.info.wave->frames; ++i)
                    worst = std::max (worst, std::fabs (r.info.wave->data[i]/32768.-tone (hz, to, i)));
                if (worst >= 1e-4) std::fprintf (stderr, "%g Hz from %u to %g: %g\n", hz, from, to, worst);
                CHECK (worst < 1e-4); // -74 dB of the tone
            }
            // What the new rate cannot hold is gone, not folded back.
            if (from > 1.3*to)
            {
                const Read r (write (make ({ 1, 24, 1, false, false }, from, from/4, [&] (uint32_t i, int) { return tone (.6*to, from, i); })), to);
                for (uint32_t i = 200; i+200 < r.info.wave->frames; ++i) CHECK (std::abs (r.info.wave->data[i]) < 4);
            }
        }
}

void limits()
{
    const auto loud = [] (uint32_t, int) { return .9; };
    const Read whole (write (make ({ 1, 8, 1, false, false }, 8000, 80000, loud)));
    CHECK (whole.info.wave && !whole.info.cut && whole.info.wave->frames == 441000);
    const Read cut (write (make ({ 1, 8, 1, false, false }, 8000, 80001, loud)));
    CHECK (cut.info.wave && cut.info.cut && cut.info.wave->frames == 441000);
    CHECK (cut.info.wave->data[440999] == 0 && cut.info.wave->data[440000] > 29000 && cut.info.wave->data[440890] < 20000); // faded, not chopped
    const size_t needs = whole.info.bytes;
    CHECK (Read (folder+"/test.wav", 44100, needs).result == Result::ok);
    CHECK (Read (folder+"/test.wav", 44100, needs-1).result == Result::noRoom && Read (folder+"/test.wav", 44100, 0).result == Result::noRoom);
    // A length the recorder never came back to write: the file's own end counts.
    for (uint32_t length : { 0xffffffffu, 0x7fffffffu, 5000u })
    {
        auto b = make ({ 1, 16, 1, false, false }, 44100, 1000, loud);
        for (int i = 0; i < 4; ++i) b[40+i] = uint8_t (length >> (8*i));
        const Read r (write (b));
        CHECK (r.info.wave && r.info.wave->frames == 1000);
    }
}

void names()
{
    auto good = [] (const std::string& s) { return relativePath (s.data(), s.size()); };
    for (const char* s : { "a", "Samples/a.wav", "Samples/a b/..c.wav", "Samples/...", "S/\xc3\xa9\xe9\xbc\x93\xf0\x9f\xa5\x81.wav" }) CHECK (good (s));
    for (const char* s : { "", "/", "/a", "a/", "a//b", ".", "..", "a/..", "../a", "a/../b", "a/./b", "a\\b", "a\nb", "a\x7f", "\xff", "\xc3",
                           "\xc0\xaf", "\xed\xa0\x80", "\xf4\x90\x80\x80", "\xe9\xbc" }) CHECK (!good (s));
    CHECK (good (std::string (1023, 'a')) && !good (std::string (1024, 'a')) && !good (std::string ("a\0b", 3)));

    // A whole path is the other form a state takes. What the host hands over becomes the one below the stick if it can.
    auto stored = [] (const std::string& s) { return storedPath (s.data(), s.size()); };
    for (const char* s : { "a.wav", "Samples/a.wav", "/a.wav", "/media/other/Loops/a b.wav" }) CHECK (stored (s));
    for (const char* s : { "", "/", "//a.wav", "/a/../b.wav", "/a/", "../a.wav", "/a\nb" }) CHECK (!stored (s));
    CHECK (stored ("/"+std::string (1022, 'a')) && !stored ("/"+std::string (1023, 'a')));
    auto kept = [] (const std::string& root, const std::string& file) {
        char out[pathSize] = "none";
        const bool ok = toStored (root.c_str(), file.c_str(), out);
        CHECK (ok || !std::strcmp (out, "none"));
        return std::string (out);
    };
    CHECK (kept ("/media/stick", "/media/stick/Samples/a.wav") == "Samples/a.wav");
    CHECK (kept ("/media/stick/", "/media/stick/Samples/a.wav") == "Samples/a.wav");
    CHECK (kept ("/media/stick", "/media/stick2/Samples/a.wav") == "/media/stick2/Samples/a.wav");
    CHECK (kept ("/", "/Samples/a.wav") == "/Samples/a.wav");
    for (const char* s : { "", "Samples/a.wav", "/media/stick", "/media/stick/", "/media/stick/../a.wav", "/media/stick//a.wav" })
        CHECK (kept ("/media/stick", s) == (std::strcmp (s, "/media/stick") ? "none" : s));
    const auto other = folder+"/other";
    CHECK (symlink (folder.c_str(), other.c_str()) == 0);
    char real[PATH_MAX];
    CHECK (realpath (folder.c_str(), real));
    CHECK (kept (other, std::string (real)+"/Samples/a.wav") == "Samples/a.wav"); // the same stick by another name
    std::remove (other.c_str());

    auto shared = [] (const char* plugin, const char* stick) {
        if (stick) setenv ("BOOTMENU_STICK", stick, 1);
        else unsetenv ("BOOTMENU_STICK");
        char out[pathSize];
        sharedFolder (plugin, out);
        return std::string (out);
    };
    CHECK (shared ("/media/stick/Plugins/Foundry.clap", "/other") == "/media/stick");
    CHECK (shared ("/media/stick/Plugins/Drums/Foundry.clap", nullptr) == "/media/stick");
    CHECK (shared ("/media/Plugins/more/PLUGINS/Foundry.clap", nullptr) == "/media/Plugins/more");
    CHECK (shared ("/Plugins/Foundry.clap", nullptr) == "/" && shared ("Plugins/Foundry.clap", nullptr) == ".");
    CHECK (shared ("/tmp/Foundry.clap", "/media/stick") == "/media/stick" && shared ("/tmp/MyPlugins/Foundry.clap", nullptr) == "/root/data");
    CHECK (shared ("/tmp/Plugins", nullptr) == "/root/data" && shared (nullptr, "") == "/root/data");
    CHECK (shared (("/"+std::string (2000, 'a')+"/Plugins/Foundry.clap").c_str(), "/s") == "/s");

    CHECK (isWav ("a.wav") && isWav ("a.WAV") && !isWav (".wav") && !isWav ("a.wave") && !isWav ("wav"));
    Listing list;
    for (const char* s : { "Kits", "Loops" }) CHECK (list.add (s, true));
    CHECK (list.step ("a.wav", 1) == -1);
    for (const char* s : { "a.wav", "B.wav", "c.wav" }) CHECK (list.add (s, false));
    CHECK (list.step ("a.wav", 1) == 3 && list.step ("c.wav", 1) == 2 && list.step ("a.wav", -1) == 4 && list.step ("B.wav", 7) == 4);
    // From a file that is gone: the ones around the place it had.
    CHECK (list.step ("b2.wav", 1) == 4 && list.step ("b2.wav", -1) == 3 && list.step ("z.wav", 1) == 2 && list.step ("0.wav", -1) == 4);

    const auto dir = folder+"/list";
    CHECK (mkdir (dir.c_str(), 0700) == 0 && mkdir ((dir+"/zoo").c_str(), 0700) == 0 && mkfifo ((dir+"/pipe.wav").c_str(), 0600) == 0);
    for (const char* s : { "list/b.wav", "list/A.WAV", "list/no.txt", "list/.c.wav" }) write ({ 1 }, s);
    CHECK (list.read (dir.c_str()) && list.count == 3);
    CHECK (!std::strcmp (list.name (0), "zoo") && list.folder (0) && !std::strcmp (list.name (1), "A.WAV") && !std::strcmp (list.name (2), "b.wav"));
    CHECK (Read (dir+"/pipe.wav").result == Result::unreadable); // and it does not wait for one
    // Nothing but a plain file is opened at all. A pipe's writer waits for the first reader that opens it.
    {
        const auto writer = [&] { return ::open ((dir+"/pipe.wav").c_str(), O_WRONLY | O_NONBLOCK); };
        CHECK (writer() < 0 && errno == ENXIO);
        std::atomic<bool> opened { false };
        std::thread waiting ([&] { const int fd = ::open ((dir+"/pipe.wav").c_str(), O_WRONLY); opened = true; ::close (fd); });
        usleep (50000);
        CHECK (Read (dir+"/pipe.wav").result == Result::unreadable);
        usleep (50000);
        CHECK (!opened);
        const int end = ::open ((dir+"/pipe.wav").c_str(), O_RDONLY | O_NONBLOCK);
        waiting.join();
        ::close (end);
    }
    CHECK (!list.read ((dir+"/none").c_str()) && list.count == 0);
    for (const char* s : { "/b.wav", "/A.WAV", "/no.txt", "/.c.wav", "/pipe.wav", "/zoo", "" }) std::remove ((dir+s).c_str());
}

// Cut anywhere, with any bytes changed, or nothing but noise after a header: an answer, never a crash.
void damaged()
{
    std::mt19937 any (20261222);
    auto sound = [] (uint32_t i, int c) { return tone (500+200*c, 44100, i); };
    int played = 0, refused = 0;
    auto offer = [&] (const Bytes& b, double rate) {
        const Read r (write (b), rate, 200000);
        ++(r.info.wave ? played : refused);
    };
    const Form forms[] = { { 1, 16, 2, false, true }, { 1, 24, 1, true, false }, { 3, 32, 2, true, true }, { 1, 8, 1, false, false } };
    for (const auto& form : forms)
    {
        const auto whole = make (form, 44100, 60, sound);
        for (size_t n = 0; n <= whole.size(); ++n) offer ({ whole.begin(), whole.begin()+n }, n%3 ? 44100 : 48000);
        for (int k = 0; k < 1500; ++k)
        {
            auto b = whole;
            for (int hits = 1+int (any()%4); hits-- > 0;)
            {
                const size_t at = any()%std::min<size_t> (b.size(), k%3 ? 90 : b.size());
                b[at] = k%2 ? uint8_t (any()) : uint8_t (any()%2 ? 0xff : 0);
            }
            if (k%5 == 0) b.resize (any()%b.size());
            offer (b, 44100);
        }
    }
    for (int k = 0; k < 1500; ++k)
    {
        Bytes b (any()%400);
        for (auto& v : b) v = uint8_t (any());
        const char* head = k%3 == 0 ? "RIFF....WAVEfmt \x10\0\0\0\1\0" : "RIFF....WAVE";
        const size_t size = k%3 == 0 ? 22 : 12;
        if (b.size() > size) std::copy_n (reinterpret_cast<const uint8_t*> (head), size, b.begin());
        offer (b, 48000);
    }
    CHECK (played > 100 && refused > 100);
    std::printf ("Damaged files: %d played, %d refused.\n", played, refused);
}
} // namespace

int main()
{
    char name[] = "/tmp/foundry-files-XXXXXX";
    CHECK (mkdtemp (name));
    folder = name;
    formats();
    rates();
    limits();
    names();
    damaged();
    std::remove ((folder+"/test.wav").c_str());
    CHECK (rmdir (name) == 0);
    std::puts ("WAV formats, sample rates, limits, names and damaged files passed.");
}
