// The drums' own files, driven as DriftOS drives them. Included by sp16.cpp after its host.
#pragma once

using Bytes = std::vector<uint8_t>;

void put (Bytes& to, uint32_t v, int size)
{
    for (int i = 0; i < size; ++i) to.push_back (uint8_t (v >> (8*i)));
}
Bytes wavFile (const std::vector<int16_t>& sound, uint32_t rate = 44100)
{
    Bytes b;
    const uint32_t size = uint32_t (sound.size()*2);
    for (char c : std::string ("RIFF")) b.push_back (c);
    put (b, 36+size, 4);
    for (char c : std::string ("WAVEfmt ")) b.push_back (c);
    put (b, 16, 4); put (b, 1, 2); put (b, 1, 2); put (b, rate, 4); put (b, rate*2, 4); put (b, 2, 2); put (b, 16, 2);
    for (char c : std::string ("data")) b.push_back (c);
    put (b, size, 4);
    for (int16_t s : sound) put (b, uint16_t (s), 2);
    return b;
}

// A stick of its own for each run: Plugins beside Samples, as the host lays them out.
struct Stick
{
    std::string root;
    std::vector<std::string> made;
    Stick()
    {
        char name[] = "/tmp/foundry-stick-XXXXXX";
        CHECK (mkdtemp (name));
        root = name;
        made.push_back (root);
        folder ("Plugins");
        folder ("Samples");
    }
    ~Stick()
    {
        for (size_t i = made.size(); i-- > 0;) std::remove (made[i].c_str());
    }
    void folder (const std::string& path)
    {
        made.push_back (root+"/"+path);
        CHECK (mkdir (made.back().c_str(), 0700) == 0);
    }
    void file (const std::string& path, const Bytes& bytes)
    {
        const auto full = root+"/"+path;
        FILE* f = std::fopen (full.c_str(), "wb");
        CHECK (f && std::fwrite (bytes.data(), 1, bytes.size(), f) == bytes.size() && std::fclose (f) == 0);
        if (std::find (made.begin(), made.end(), full) == made.end()) made.push_back (full);
    }
    void erase (const std::string& path) { CHECK (std::remove ((root+"/"+path).c_str()) == 0); }
};

Bytes saved (Host& h)
{
    auto* state = static_cast<const clap_plugin_state*> (h.p->get_extension (h.p, CLAP_EXT_STATE));
    Bytes bytes;
    // In small pieces, as a host may take them.
    clap_ostream out { &bytes, [] (const clap_ostream* s, const void* data, uint64_t size) -> int64_t {
        const auto n = std::min<uint64_t> (size, 7);
        const auto* b = static_cast<const uint8_t*> (data);
        static_cast<Bytes*> (s->ctx)->insert (static_cast<Bytes*> (s->ctx)->end(), b, b+n);
        return int64_t (n);
    } };
    CHECK (state && state->save (h.p, &out));
    return bytes;
}
bool loaded (Host& h, const Bytes& bytes)
{
    struct Source { const Bytes& bytes; size_t at; } source { bytes, 0 };
    clap_istream in { &source, [] (const clap_istream* s, void* data, uint64_t size) -> int64_t {
        auto& from = *static_cast<Source*> (s->ctx);
        const auto n = std::min<uint64_t> ({ size, from.bytes.size()-from.at, 5 });
        std::copy_n (from.bytes.data()+from.at, n, static_cast<uint8_t*> (data));
        from.at += n;
        return int64_t (n);
    } };
    auto* state = static_cast<const clap_plugin_state*> (h.p->get_extension (h.p, CLAP_EXT_STATE));
    return state->load (h.p, &in);
}
using Files = std::vector<std::pair<int, std::string>>; // a voice and its path
struct Setting { clap_id id; float value; };

// A state as a build before 0.8.0 wrote it, without the files' controls, and then what 0.8.0 adds.
Bytes oldState (const std::vector<Setting>& settings)
{
    Bytes b;
    for (char c : std::string ("FNDY")) b.push_back (c);
    put (b, 1, 4);
    put (b, paramCount-6*voiceCount, 4);
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const auto& row = table().rows[i];
        if (row.id >= voiceIdBase && (row.id-voiceIdBase) % voiceIdStride >= V::waveMix) continue;
        float v = row.def;
        for (const auto& s : settings) if (s.id == row.id) v = s.value;
        uint32_t bits;
        std::memcpy (&bits, &v, 4);
        put (b, row.id, 4);
        put (b, bits, 4);
    }
    return b;
}
void addFiles (Bytes& b, const Files& files, uint32_t version = 1)
{
    for (char c : std::string ("WAVE")) b.push_back (c);
    put (b, version, 4);
    put (b, uint32_t (files.size()), 4);
    for (const auto& [voice, path] : files)
    {
        put (b, uint32_t (voice), 1); put (b, 0, 1); put (b, uint32_t (path.size()), 2);
        b.insert (b.end(), path.begin(), path.end());
    }
}
// The files a saved state names, read the way a later version will have to.
Files filesOf (Host& h)
{
    const auto b = saved (h);
    auto u = [&b] (size_t at, int size) { uint32_t v = 0; for (int i = 0; i < size; ++i) v |= uint32_t (b.at (at+i)) << (8*i); return v; };
    CHECK (!std::memcmp (b.data(), "FNDY", 4) && u (8,4) == paramCount);
    size_t at = 12+8*size_t (paramCount);
    Files files;
    if (b.size() == at) return files;
    CHECK (!std::memcmp (b.data()+at, "WAVE", 4) && u (at+4,4) == 1);
    const uint32_t n = u (at+8,4);
    at += 12;
    for (uint32_t i = 0; i < n; ++i)
    {
        const auto length = u (at+2,2);
        files.emplace_back (int (b.at (at)), std::string (b.begin()+at+4, b.begin()+at+4+length));
        at += 4+length;
    }
    CHECK (at == b.size() && n);
    return files;
}
std::string fileOf (Host& h, int voice)
{
    for (const auto& [v, path] : filesOf (h)) if (v == voice) return path;
    return "";
}

// Volume at 0 dB with nothing behind it, and a drum that is only its file: what comes out is the file.
constexpr int wd = 0; // the drum most cases use, on key 36
std::vector<Setting> plain (float mix, std::vector<Setting> more = {})
{
    std::vector<Setting> s { { M::clip, 0 }, { M::volume, 0 }, { M::comp, 0 }, { M::revLevel, silentDb }, { M::dlyLevel, silentDb } };
    for (int v = 0; v < voiceCount; ++v)
    {
        for (unsigned offset : { V::level, V::velSens, V::accent, V::drive, V::reverb, V::delay, V::duck })
            s.push_back ({ voiceId (v, offset), 0 });
        s.push_back ({ voiceId (v, V::waveMix), mix });
    }
    s.insert (s.end(), more.begin(), more.end());
    return s;
}
// All of it: values, the files' controls and the files.
Bytes stateOf (const std::vector<Setting>& settings, const Files& files)
{
    auto b = oldState (settings);
    uint32_t n = paramCount-6*voiceCount;
    for (const auto& s : settings)
        if (s.id >= voiceIdBase && (s.id-voiceIdBase) % voiceIdStride >= V::waveMix)
        {
            uint32_t bits;
            std::memcpy (&bits, &s.value, 4);
            put (b, s.id, 4);
            put (b, bits, 4);
            ++n;
        }
    for (int i = 0; i < 4; ++i) b[8+i] = uint8_t (n >> (8*i));
    if (!files.empty()) addFiles (b, files);
    return b;
}
// DriftOS runs its audio thread with denormals flushed, rounding to nearest. That is what turns the NEON code on.
struct AudioMode
{
#ifdef __arm__
    unsigned was = 0;
    bool on;
    explicit AudioMode (bool use) : on (use)
    {
        if (!on) return;
        asm volatile (".fpu neon\nvmrs %0, fpscr" : "=r"(was));
        asm volatile ("vmsr fpscr, %0" :: "r"((was & ~(3u << 22)) | (1u << 24)));
    }
    ~AudioMode() { if (on) asm volatile ("vmsr fpscr, %0" :: "r"(was)); }
#else
    explicit AudioMode (bool) {}
#endif
};
// One strike on `key` at frame 0 and what follows, in blocks of `size`.
std::vector<float> strike (Host& h, int frames, int size = 64, int key = 36)
{
    const size_t from = h.audio[0].size();
    bool hit = true;
    for (int left = frames; left > 0; left -= size)
    {
        if (hit) h.block (std::min (size, left), { note (key, 1) });
        else h.block (std::min (size, left));
        hit = false;
    }
    return { h.audio[0].begin()+from, h.audio[0].end() };
}
std::vector<int16_t> rough (int frames, uint32_t seed = 1, int size = 20000) // no two neighbours alike
{
    std::vector<int16_t> s (frames);
    for (auto& v : s) seed = seed*1664525u+1013904223u, v = int16_t (int (seed >> 16) % (2*size+1) - size);
    return s;
}
std::vector<int16_t> sine (int frames, double hz, double rate = 44100, double size = 16000)
{
    std::vector<int16_t> s (frames);
    for (int i = 0; i < frames; ++i) s[i] = int16_t (std::lrint (size*std::sin (6.283185307179586*hz*i/rate)));
    return s;
}

// Mix 100 %: the file's own samples from the frame of the strike, and nothing of the circuit.
void waveReplace (const clap_plugin_factory* f, Stick& stick)
{
    const auto sound = rough (3001);
    stick.file ("Samples/rough.wav", wavFile (sound));
    const auto state = stateOf (plain (1), { { wd, "Samples/rough.wav" } });
    for (bool audioMode : { false, true })
        for (int size : { 1, 17, 64 })
        {
            Host h (f, false);
            CHECK (loaded (h, state));
            h.start();
            const AudioMode mode (audioMode);
            const auto out = strike (h, 4096, size); // ready in the first block after activate, as an offline render needs
            for (size_t i = 0; i < sound.size(); ++i) CHECK (out[i] == sound[i]*(1.f/32768));
            // The last sample is not zero, so it eases out rather than stopping dead.
            CHECK (std::fabs (out[sound.size()]) < std::fabs (out[sound.size()-1]) && out[sound.size()]*out[sound.size()-1] > 0);
            for (size_t i = sound.size()+1500; i < out.size(); ++i) CHECK (out[i] == 0);
            CHECK (fileOf (h, wd) == "Samples/rough.wav");
        }
    // Reverse from its end, Start partway in: the same samples again once the 2 ms ease is over.
    for (bool reverse : { false, true })
    {
        Host h (f, false);
        CHECK (loaded (h, stateOf (plain (1, { { voiceId (wd, V::waveStart), .5f }, { voiceId (wd, V::waveReverse), float (reverse) } }),
                                   { { wd, "Samples/rough.wav" } })));
        h.start();
        const auto out = strike (h, 4096);
        CHECK (std::fabs (out[0]) < .05f); // no click as it comes in
        for (int i = 1200; i < 1500; ++i)
            CHECK (std::fabs (out[i] - sound[reverse ? 3000-i : 1500+i]*(1.f/32768)) < 2e-6f);
        for (int i = 1501+1400; i < 4096; ++i) CHECK (out[i] == 0);
    }
}

// 50 % is the circuit and the file, both at full. 0 % is the circuit to the bit, whatever file is there.
void waveLayer (const clap_plugin_factory* f, Stick& stick)
{
    stick.file ("Samples/tone.wav", wavFile (sine (6000, 700, 44100, 6000)));
    auto render = [&] (float mix, bool file, bool audioMode, std::vector<Setting> more = {}) {
        Host h (f, false);
        CHECK (loaded (h, stateOf (plain (mix, more), file ? Files { { wd, "Samples/tone.wav" } } : Files {})));
        h.start();
        const AudioMode mode (audioMode);
        auto out = strike (h, 30000);
        const auto again = strike (h, 30000);
        out.insert (out.end(), again.begin(), again.end());
        return out;
    };
    for (bool audioMode : { false, true })
        for (int model = 0; model < modelCount; ++model)
        {
            const std::vector<Setting> drum { { voiceId (wd, V::model), float (model) }, { voiceId (wd, V::level), -12 } };
            const auto circuit = render (0, false, audioMode, drum), file = render (1, true, audioMode, drum);
            CHECK (render (0, true, audioMode, drum) == circuit);
            CHECK (render (1, false, audioMode, drum) == circuit); // Mix without a file changes nothing
            const auto less = render (.25f, true, audioMode, drum), both = render (.5f, true, audioMode, drum),
                       more = render (.75f, true, audioMode, drum);
            float loud = 0;
            for (size_t i = 0; i < both.size(); ++i)
            {
                CHECK (std::fabs (less[i]-circuit[i]-.5f*file[i]) < 1e-5f);
                CHECK (std::fabs (both[i]-circuit[i]-file[i]) < 1e-5f);
                CHECK (std::fabs (more[i]-.5f*circuit[i]-file[i]) < 1e-5f);
                loud = std::max (loud, std::fabs (circuit[i]));
            }
            CHECK (loud > .05f);
        }
}

// What Start, Reverse, Decay and the two Tunes make of a file whose every sample is known.
void waveShape (const clap_plugin_factory* f, Stick& stick)
{
    stick.file ("Samples/flat.wav", wavFile (std::vector<int16_t> (40000, 16000)));
    stick.file ("Samples/pure.wav", wavFile (sine (20000, 1000)));
    constexpr double flat = 16000/32768.;
    auto render = [&] (const char* path, std::vector<Setting> settings, int frames, bool audioMode) {
        Host h (f, false);
        CHECK (loaded (h, stateOf (plain (1, settings), { { wd, path } })));
        h.start();
        const AudioMode mode (audioMode);
        return strike (h, frames);
    };
    for (bool audioMode : { false, true })
    {
        // Coming in partway, going out at the end and turning back: no step larger than the 2 ms ease makes.
        for (std::vector<Setting> way : { std::vector<Setting> { { voiceId (wd, V::waveStart), .25f } }, { { voiceId (wd, V::waveReverse), 1 } } })
        {
            const auto out = render ("Samples/flat.wav", way, 44100, audioMode);
            double last = 0;
            for (float v : out)
            {
                CHECK (std::fabs (v-last) < .006);
                last = v;
            }
            CHECK (std::fabs (out[5000]-flat) < 1e-6 && last == 0);
        }
        // Decay 50 % falls 60 dB in 20 ms * 500^.5.
        const auto falls = render ("Samples/flat.wav", { { voiceId (wd, V::waveDecay), .5f } }, 44100, audioMode);
        const double whole = .02*std::sqrt (500.)*44100;
        for (double part : { .25, .5, .75 })
            CHECK (std::fabs (20*std::log10 (falls[size_t (whole*part)]/flat)+60*part) < .1);
        CHECK (falls[size_t (whole*1.5)] == 0);
        // Seven semitones up, by the file's own Tune or the drum's.
        const auto tuned = render ("Samples/pure.wav", { { voiceId (wd, V::waveTune), 7 } }, 4096, audioMode);
        for (int i = 0; i < 1500; ++i)
            CHECK (std::fabs (tuned[i]-flat*std::sin (6.283185307179586*1000*std::exp2 (7/12.)*i/44100)) < 2e-4);
        CHECK (render ("Samples/pure.wav", { { voiceId (wd, V::tune), 7 } }, 4096, audioMode) == tuned);
        CHECK (render ("Samples/pure.wav", { { voiceId (wd, V::tune), 5 }, { voiceId (wd, V::waveTune), -5 } }, 4096, audioMode)
               == render ("Samples/pure.wav", {}, 4096, audioMode));
    }
}

// Everything at once, cut every way: pitch, an LFO on it, decay, start, the filter, flams and moving knobs.
void waveCuts (const clap_plugin_factory* f, Stick& stick)
{
    stick.file ("Samples/long.wav", wavFile (rough (30000, 7)));
    const auto state = stateOf (plain (.7f, { { voiceId (wd, V::waveTune), 3.5f }, { voiceId (wd, V::waveDecay), .45f },
        { voiceId (wd, V::waveStart), .1f }, { voiceId (wd, V::flam), 20 }, { voiceId (wd, V::filter), 1 }, { voiceId (wd, V::cutoff), .7f },
        { voiceId (wd, V::lfoTarget), 1 }, { voiceId (wd, V::lfoDepth), .3f }, { voiceId (2, V::waveReverse), 1 },
        { voiceId (2, V::waveTune), -7 } }), { { wd, "Samples/long.wav" }, { 2, "Samples/long.wav" } });
    for (bool audioMode : { false, true })
    {
        std::vector<float> first;
        for (int size : { 64, 1, 7, 17, 48 })
        {
            Host h (f, false);
            CHECK (loaded (h, state));
            h.start();
            const AudioMode mode (audioMode);
            int at = 0;
            auto run = [&] (int until, std::initializer_list<clap_event_note> notes) {
                bool send = true;
                while (at < until)
                {
                    const int n = std::min (size, until-at);
                    if (send) h.block (n, notes); else h.block (n);
                    send = false;
                    at += n;
                }
            };
            run (3000, { note (36, 1), note (37, 2) });
            run (5011, { note (36, 3) }); // over the first
            h.set (voiceId (wd, V::waveMix), .2f);
            h.set (voiceId (wd, V::waveLevel), 5);
            run (9000, {});
            h.set (voiceId (wd, V::waveMix), 1);
            run (16000, { note (36, 4), note (37, 5) });
            CHECK (*std::max_element (h.audio[0].begin(), h.audio[0].end()) > .1f);
            if (first.empty()) first = h.audio[0];
            CHECK (h.audio[0] == first);
        }
    }
}

// Two strikes ring together as two circuits do: the old one goes on in a shared tail.
void waveTails (const clap_plugin_factory* f, Stick& stick)
{
    const auto sound = rough (9000, 3, 9000);
    stick.file ("Samples/tail.wav", wavFile (sound));
    Host h (f, false);
    CHECK (loaded (h, stateOf (plain (1), { { wd, "Samples/tail.wav" } })));
    h.start();
    strike (h, 2048);
    strike (h, 9000);
    for (int i = 0; i < 9000; ++i)
        if (i+2048 < 9000 || i > 9000-2048+1400) // but for the 2 ms after the first one's end
            CHECK (std::fabs (h.audio[0][2048+i]-(sound[i]+(i+2048 < 9000 ? sound[i+2048] : 0))*(1.f/32768)) < 1e-6f);
    // A cut by note stops one of them within the host's 20 ms.
    Host cut (f, false);
    CHECK (loaded (cut, saved (h)));
    cut.start();
    cut.block (64, { note (36, 5) });
    cut.block (64, { note (36, 5, CLAP_EVENT_NOTE_CHOKE) });
    for (int i = 0; i < 16; ++i) cut.block();
    CHECK (cut.block() < 1e-3);
}

// A state without files, from any version before, is the sound it was.
void waveOldState (const clap_plugin_factory* f)
{
    std::vector<Setting> settings;
    for (uint32_t i = 0; i < paramCount; ++i)
    {
        const auto& row = table().rows[i];
        if (row.id >= voiceIdBase && (row.id-voiceIdBase) % voiceIdStride >= V::waveMix) continue;
        const float k = ((i*37)%101)/100.f;
        if (i && i%3 == 0) settings.push_back ({ row.id, row.kind == Kind::continuous ? row.min+(row.max-row.min)*k : std::round (row.min+(row.max-row.min)*k) });
    }
    auto neutral = settings; // what a build with the controls writes when nobody has touched them
    for (int v = 0; v < voiceCount; ++v)
        for (unsigned offset = V::waveMix; offset < V::count; ++offset)
            neutral.push_back ({ voiceId (v, offset), offset == V::waveDecay ? 1.f : 0.f });
    Host was (f, false), now (f, false);
    CHECK (loaded (was, oldState (settings)) && loaded (now, stateOf (neutral, {})));
    CHECK (saved (was) == saved (now));
    was.start();
    now.start();
    for (Host* h : { &was, &now })
        for (int i = 0; i < 400; ++i)
        {
            if (i%25 == 0) h->block (64, { note (36+i/25, i), note (36+(i/25+7)%16, 500+i) });
            else h->block();
        }
    CHECK (was.audio[0] == now.audio[0] && was.audio[1] == now.audio[1]);
    CHECK (*std::max_element (was.audio[0].begin(), was.audio[0].end()) > .01f);
    CHECK (filesOf (was).empty());
    // A newer state's extra section, or a newer form of this one, is passed over.
    auto more = oldState (settings);
    for (char c : std::string ("NEXTxxxxxxxx")) more.push_back (c);
    CHECK (loaded (now, more) && filesOf (now).empty());
    more = oldState (settings);
    addFiles (more, { { 1, "Samples/a.wav" } }, 2);
    CHECK (loaded (now, more) && filesOf (now).empty());
}

// A file that is not there leaves the drum its own sound. Its path stays, and it plays once it is back.
void waveMissing (const clap_plugin_factory* f, Stick& stick)
{
    const Files files { { wd, "Samples/Kits/gone.wav" }, { 5, "Samples/Kl\xc3\xa4nge \xe9\xbc\x93.wav" } };
    const auto state = stateOf (plain (1), files);
    Host h (f, false), none (f, false);
    CHECK (loaded (h, state) && loaded (none, oldState (plain (1))));
    CHECK (filesOf (h) == files); // saved before it was ever active
    h.start();
    none.start();
    CHECK (strike (h, 8000) == strike (none, 8000) && filesOf (h) == files);
    stick.folder ("Samples/Kits");
    const auto sound = rough (500, 9);
    stick.file ("Samples/Kits/gone.wav", wavFile (sound));
    h.stop();
    h.start();
    const auto out = strike (h, 2048);
    for (int i = 0; i < 500; ++i) CHECK (out[i] == sound[i]*(1.f/32768));
    // The same project once more while it runs keeps what plays. A changed file is read again.
    CHECK (loaded (h, saved (h)));
    CHECK (strike (h, 2048) == out);
    stick.file ("Samples/Kits/gone.wav", wavFile (rough (700, 10)));
    CHECK (loaded (h, saved (h)));
    CHECK (strike (h, 2048) != out);

    // What a state may not name is refused whole, and leaves everything as it was.
    const auto before = saved (h);
    std::vector<Bytes> bad;
    for (const Files& names : std::vector<Files> { { { 16, "Samples/a.wav" } }, { { 0, "../a.wav" } }, { { 0, "/../a.wav" } }, { { 0, "//a.wav" } }, { { 0, "" } },
                                                   { { 0, "Samples//a.wav" } }, { { 0, "Samples/./a.wav" } }, { { 0, "Samples/\xff.wav" } },
                                                   { { 0, std::string (1024, 'a') } }, { { 0, "a.wav" }, { 0, "b.wav" } } })
    {
        bad.push_back (oldState ({ { voiceId (3, V::tune), 5 } }));
        addFiles (bad.back(), names);
    }
    auto whole = oldState ({ { voiceId (3, V::tune), 5 } });
    const size_t pairs = whole.size();
    addFiles (whole, { { 0, "Samples/a.wav" }, { 3, "Samples/b.wav" } });
    for (size_t n = pairs+4; n < whole.size(); ++n) bad.emplace_back (whole.begin(), whole.begin()+n);
    for (const auto& b : bad) CHECK (!loaded (h, b));
    CHECK (saved (h) == before);
    CHECK (loaded (h, whole) && saved (h) != before);
}

// Ten seconds of a file and 8 MiB of files. What does not fit keeps its path and its circuit.
void waveRoom (const clap_plugin_factory* f, Stick& stick)
{
    stick.file ("Samples/eleven.wav", wavFile (rough (11*44100, 5, 8000)));
    Files files;
    for (int v = 0; v < voiceCount; ++v) files.emplace_back (v, "Samples/eleven.wav");
    Host h (f, false), none (f, false);
    CHECK (loaded (h, stateOf (plain (1), files)) && loaded (none, oldState (plain (1))));
    h.start();
    none.start();
    CHECK (filesOf (h) == files);
    int own = 0;
    for (int pad = 0; pad < voiceCount; ++pad)
    {
        for (Host* x : { &h, &none }) x->p->reset (x->p);
        own += strike (h, 640, 64, 36+pad) != strike (none, 640, 64, 36+pad);
    }
    CHECK (own == 9); // nine of 882 kB
    h.p->reset (h.p);
    const auto out = strike (h, 10*44100+4096);
    CHECK (out[10*44100-400] != 0);
    for (size_t i = 10*44100; i < out.size(); ++i) CHECK (std::fabs (out[i]) < 1e-3f);
}

// Another sample rate, there and back, and the pitch it keeps.
void waveRates (const clap_plugin_factory* f, Stick& stick)
{
    stick.file ("Samples/48k.wav", wavFile (sine (24000, 1000, 48000), 48000));
    Host h (f, false);
    CHECK (loaded (h, stateOf (plain (1), { { wd, "Samples/48k.wav" } })));
    for (double rate : { 44100., 48000., 96000., 44100. })
    {
        h.start (rate);
        const auto out = strike (h, 4096);
        for (int i = 300; i < 4096; ++i)
            CHECK (std::fabs (out[i]-16000/32768.*std::sin (6.283185307179586*1000*i/rate)) < 2e-4);
        h.stop();
    }
}

// The files change while they play: no click, no wait, and the old one goes back to the main thread.
void waveSwap (const clap_plugin_factory* f, Stick& stick)
{
    stick.folder ("Samples/Swap");
    stick.file ("Samples/Swap/a.wav", wavFile (sine (44100, 60)));
    stick.file ("Samples/Swap/b.wav", wavFile (sine (44100, 90)));
    stick.file ("Samples/Swap/c.wav", Bytes { 'n', 'o', 't', ' ', 'a', ' ', 'W', 'A', 'V' });
    Host h (f, false);
    CHECK (loaded (h, stateOf (plain (1), { { wd, "Samples/Swap/a.wav" } })));
    h.start();
    h.screen->on_open (h.p, 780, 285);
    openWaves (h);
    h.block (64, { note (36, 1) });
    for (int i = 0; i < 20; ++i) h.block();
    const int asked = callbacks;
    h.tap (718, 157); // NEXT
    CHECK (fileOf (h, wd) == "Samples/Swap/b.wav");
    for (int i = 0; i < 40; ++i) h.block();
    CHECK (callbacks > asked && h.block() < 1e-4); // the old sound has gone and nobody struck the new one
    h.p->on_main_thread (h.p);
    float last = 0;
    for (float v : h.audio[0])
    {
        CHECK (std::fabs (v-last) < .02f);
        last = v;
    }
    h.tap (718, 157); // past the one that is no WAV, round to the first
    CHECK (fileOf (h, wd) == "Samples/Swap/a.wav");
    h.tap (600, 157); // PREV, the same way back
    CHECK (fileOf (h, wd) == "Samples/Swap/b.wav");
    // More changes than the engine has blocks to look at.
    for (int i = 0; i < 9; ++i)
    {
        h.tap (718, 157);
        if (i%4 == 3) h.block (64, { note (36, 10+i) });
    }
    const auto from = h.audio[0].size();
    const auto path = fileOf (h, wd);
    for (int i = 0; i < 40; ++i) h.block();
    h.p->on_main_thread (h.p);
    strike (h, 512);
    Host fresh (f, false);
    CHECK (loaded (fresh, stateOf (plain (1), { { wd, path } })));
    fresh.start();
    const auto expected = strike (fresh, 512);
    CHECK (std::equal (expected.begin(), expected.end(), h.audio[0].begin()+from+40*64));
    const int unsaved = marks;
    h.tap (718, 105); // CLEAR
    CHECK (marks > unsaved && filesOf (h).empty() && h.get (voiceId (wd, V::waveMix)) == 1);
    for (int i = 0; i < 40; ++i) h.block();
    Host none (f, false);
    CHECK (loaded (none, oldState (plain (1))));
    none.start();
    h.p->reset (h.p);
    CHECK (strike (h, 4000) == strike (none, 4000));
    // A factory kit is a whole kit.
    h.screen->on_close (h.p);
    CHECK (loaded (h, stateOf (plain (1), { { wd, "Samples/Swap/a.wav" }, { 4, "Samples/Swap/b.wav" } })) && filesOf (h).size() == 2);
    h.preset ("909-kit");
    CHECK (filesOf (h).empty());
}

// The audio thread plays while the main thread loads, clears and steps through files as fast as it can.
void waveThreads (const clap_plugin_factory* f)
{
    Host h (f, false);
    const std::vector<Bytes> states { stateOf (plain (1), { { wd, "Samples/Swap/a.wav" } }), stateOf (plain (.5f), {}),
        stateOf (plain (1), { { wd, "Samples/Swap/b.wav" }, { 2, "Samples/Swap/a.wav" }, { 4, "Samples/gone.wav" } }) };
    CHECK (loaded (h, states[2]));
    h.start();
    h.screen->on_open (h.p, 780, 285);
    openWaves (h);
    struct Audio { Host& h; std::atomic<int> blocks { 0 }; std::atomic<bool> stop { false }; } audio { h };
    pthread_t thread;
    CHECK (pthread_create (&thread, nullptr, [] (void* raw) -> void* {
        auto& a = *static_cast<Audio*> (raw);
        const AudioMode mode (true);
        for (int i = 0; !a.stop; ++i, ++a.blocks)
        {
            if (i%9 == 0) a.h.block (64, { note (36, i), note (38, i+1), note (44, i+2) });
            else a.h.block();
            if (i%1000 == 0) a.h.audio[0].clear(), a.h.audio[1].clear();
        }
        return nullptr;
    }, &audio) == 0);
    for (int i = 0; i < 300 || audio.blocks < 2000; ++i)
    {
        CHECK (loaded (h, states[i%3]));
        if (i%2) { h.screen->touch (h.p, 0, 718, 157); h.screen->touch (h.p, 2, 718, 157); } // NEXT
        if (i%5 == 0) { h.screen->touch (h.p, 0, 718, 105); h.screen->touch (h.p, 2, 718, 105); } // CLEAR
        if (i%4 == 0) h.p->on_main_thread (h.p);
        if (i%7 == 0) saved (h);
    }
    audio.stop = true;
    CHECK (pthread_join (thread, nullptr) == 0);
    CHECK (loaded (h, states[2]));
    for (int i = 0; i < 40; ++i) h.block();
    h.p->on_main_thread (h.p);
    h.p->reset (h.p);
    Host fresh (f, false);
    CHECK (loaded (fresh, states[2]));
    fresh.start();
    CHECK (strike (h, 2048) == strike (fresh, 2048) && filesOf (h) == filesOf (fresh));
    h.screen->on_close (h.p);
}

// Silence inside a file must not let the host put the plug-in to sleep before the sound that follows it.
void waveAwake (const clap_plugin_factory* f, Stick& stick)
{
    std::vector<int16_t> late (60000);
    std::fill (late.begin()+59000, late.end(), 9000);
    stick.file ("Samples/late.wav", wavFile (late));
    Host h (f, false), none (f, false);
    CHECK (loaded (h, stateOf (plain (1), { { wd, "Samples/late.wav" } })) && loaded (none, oldState (plain (0))));
    h.start();
    none.start();
    h.block (64, { note (36, 1) });
    int before = wakes;
    for (int i = 0; i < 900; ++i) CHECK (h.block() == 0 && wakes == ++before);
    for (int i = 0; i < 100; ++i) h.block();
    before = wakes;
    for (int i = 0; i < 10; ++i) h.block();
    CHECK (wakes == before);
    none.block (64, { note (36, 1) });
    for (int i = 0; i < 100; ++i) none.block();
    CHECK (wakes == before);
}

// The page: keys that act on the lift, a list that scrolls, folders, the selector, and what it says.
void wavePage (const clap_plugin_factory* f, Stick& stick, const std::string& dir)
{
    stick.folder ("Samples/Pack");
    stick.folder ("Samples/Pack/Deep");
    for (int i = 0; i < 12; ++i)
    {
        char name[64];
        std::snprintf (name, sizeof name, "Samples/Pack/Hit %02d.wav", i);
        auto drum = rough (12000+1500*i, 7+i, 9000);
        for (size_t k = 0; k < drum.size(); ++k)
            drum[k] = int16_t (drum[k]*std::exp (-int (k)/300.)+15000*std::exp (-int (k)/3000.)*std::sin (.0002*k*(60+10*i)+9*(1-std::exp (-int (k)/400.))));
        stick.file (name, wavFile (drum));
    }
    stick.file ("Samples/Pack/.hidden.wav", wavFile (rough (10)));
    stick.file ("Samples/Pack/readme.txt", Bytes { 'x' });
    stick.file ("Samples/Pack/A very long name that cannot fit on one line of the list whatever its letters are.WAV", wavFile (rough (4000)));
    Host h (f);
    auto* p = h.p;
    auto* ui = h.screen;
    ui->on_open (p, 780, 285);
    openWaves (h);
    h.dump (dir+"/wave-empty.ppm");
    const auto mix = voiceId (wd, V::waveMix);
    auto touch = [&] (int phase, int x, int y) { return ui->touch (p, phase, x, y); };
    const auto at = [] (int row) { return 101+40*row; };
    // A finger that leaves the key before it lifts changes its mind. One that drifts a little does not.
    CHECK (touch (0, 600, 105) && touch (1, 600, 200) && touch (2, 600, 200));
    std::vector<uint32_t> still = pixels (h);
    CHECK (touch (0, 600, 105) && touch (2, 605, 99));
    CHECK (pixels (h) != still); // the list is open, on Samples
    h.dump (dir+"/wave-list.ppm");
    // Folders first: Draw, Kits, Pack. The first tap moves the bar, the second opens the folder.
    h.tap (500, at (2));
    CHECK (fileOf (h, wd).empty());
    h.tap (500, at (2));
    h.dump (dir+"/wave-folder.ppm");
    // Deep, the long name, then Hit 00. A drag up three rows puts Hit 01 on top.
    CHECK (touch (0, 500, at (4)) && touch (1, 500, at (3)) && touch (1, 500, at (1)) && touch (2, 500, at (1)));
    CHECK (fileOf (h, wd).empty());
    h.dump (dir+"/wave-scrolled.ppm");
    // A drag that starts on the bar carries its row along. That is no second tap.
    h.tap (500, at (1));
    CHECK (touch (0, 500, at (1)) && touch (1, 500, at (2)) && touch (2, 500, at (2)) && fileOf (h, wd).empty());
    CHECK (touch (0, 500, at (3)) && touch (1, 500, at (2)) && touch (2, 500, at (2)) && fileOf (h, wd).empty());
    h.tap (500, at (0));
    const int dirty = marks;
    CHECK (h.get (mix) == 0);
    h.tap (500, at (0));
    CHECK (fileOf (h, wd) == "Samples/Pack/Hit 01.wav" && marks > dirty);
    CHECK (h.get (mix) == 1); // heard at once
    h.output.changes.clear();
    h.block();
    CHECK (h.output.changes == std::vector<clap_id> { mix } && h.output.open.empty()); // and the host knows
    h.set (voiceId (wd, V::waveStart), .25);
    h.block (64, { note (36, 1) });
    h.dump (dir+"/wave.ppm");
    h.set (voiceId (wd, V::waveReverse), 1);
    h.dump (dir+"/wave-reverse.ppm");
    // The list opens on the drum's file. Its bar follows the selector, whose push loads.
    h.set (mix, .3);
    h.tap (600, 105);
    const int unsaved = marks;
    CHECK (ui->selector_turn (p, 1) && ui->selector_turn (p, 1) && marks == unsaved && ui->selector_push (p) && marks > unsaved);
    CHECK (fileOf (h, wd) == "Samples/Pack/Hit 03.wav" && std::fabs (h.get (mix)-.3) < 1e-6); // Mix is the player's now
    // Another drum gets a file of its own while the list is open.
    h.tap (600, 105);
    h.tap (110, 248);
    // Saturate the full selector range before adding it to a nonzero row.
    CHECK (ui->selector_turn (p, INT32_MAX) && ui->selector_push (p));
    CHECK (fileOf (h, padVoice[1]) == "Samples/Pack/Hit 11.wav" && fileOf (h, wd) == "Samples/Pack/Hit 03.wav");
    // BACK goes up to Samples, then out of the list. CANCEL and the tabs leave it at once.
    h.tap (600, 105);
    h.tap (636, 60);
    h.dump (dir+"/wave-back.ppm");
    h.tap (636, 60);
    still = pixels (h);
    h.tap (600, 105);
    h.tap (730, 60);
    CHECK (pixels (h) == still);
    h.tap (600, 105);
    h.tap (410, 20);
    h.tap (350, 20);
    CHECK (pixels (h) == still);
    CHECK (pageId == 0x119);
    // A file that has gone says so and leaves the drum as it is.
    h.tap (35, 248);
    h.tap (600, 105);
    stick.erase ("Samples/Pack/Hit 05.wav");
    CHECK (ui->selector_turn (p, 2) && ui->selector_push (p));
    CHECK (fileOf (h, wd) == "Samples/Pack/Hit 03.wav");
    h.dump (dir+"/wave-gone.ppm");
    h.tap (730, 60);
    stick.erase ("Samples/Pack/Hit 03.wav");
    h.p->stop_processing (p);
    CHECK (loaded (h, saved (h)));
    h.p->start_processing (p);
    h.dump (dir+"/wave-missing.ppm");
    CHECK (fileOf (h, wd) == "Samples/Pack/Hit 03.wav");
    // On an empty drum, disabled CLEAR / PREV / NEXT ignore touches instead of lighting up.
    h.tap (245, 248);
    CHECK (fileOf (h, padVoice[3]).empty());
    CHECK (!touch (0, 718, 105) && !touch (0, 600, 157) && !touch (0, 718, 157));
    // Tapping the waveform card clears a notice and asks the host to redraw even when returning false.
    stick.folder ("Samples/SingleBad");
    stick.file ("Samples/SingleBad/bad.wav", Bytes { 'n', 'o' });
    Host miss (f, false);
    CHECK (loaded (miss, stateOf (plain (1), { { wd, "Samples/SingleBad/gone.wav" } })));
    miss.start();
    miss.screen->on_open (miss.p, 780, 285);
    openWaves (miss);
    miss.tap (718, 157); // NEXT: skips bad.wav once (not 16x) and leaves notice
    const auto withNotice = pixels (miss);
    const int paintsBefore = paints.load();
    CHECK (!miss.screen->touch (miss.p, 0, 400, 120));
    CHECK (paints.load() > paintsBefore);
    auto cleared = withNotice;
    sixteen_screen_surface_t surf { sizeof surf, 2, cleared.data(), 780, 285, 780, 0, 10000 };
    sixteen_screen_rect_t rects[16] {};
    CHECK (miss.screen->render (miss.p, &surf, false, rects, 16) >= 1 && cleared != withNotice);
    miss.screen->on_close (miss.p);
    ui->on_close (p);
}

// LOAD asks the host for its own sample menu, which closes the page, hands files over and opens the page again.
void waveMenu (const clap_plugin_factory* f, Stick& stick)
{
    Stick usb; // another drive
    const auto sound = rough (900, 21), far = rough (700, 22);
    stick.file ("Samples/near.wav", wavFile (sound));
    stick.file ("Samples/text.wav", Bytes { 'n', 'o' });
    usb.file ("Samples/far.wav", wavFile (far));
    menu = {};
    menu.offered = true;
    // With no room to report the first Mix gesture, a file must stay unassigned
    // so a retry still turns Mix up. Fill the queue with actual model taps.
    {
        Host busy (f, false);
        CHECK (loaded (busy, stateOf (plain (0), {})));
        busy.start();
        busy.screen->on_open (busy.p, 780, 285);
        busy.output.room = 0;
        for (unsigned i = 0; i < sp16::Edits::capacity / 3; ++i)
            busy.tap (i % 2 ? 580 : 734, 100);
        busy.block();
        const auto* browser = static_cast<const sixteen_plugin_sample_menu_t*> (busy.p->get_extension (busy.p, SIXTEEN_EXT_SAMPLE_MENU));
        CHECK (browser && browser->load);
        char reason[64] {};
        const auto path = stick.root + "/Samples/near.wav";
        const auto before = saved (busy);
        CHECK (!browser->load (busy.p, wd, path.c_str(), reason, sizeof reason));
        CHECK (*reason && saved (busy) == before);
        busy.output.room = 10000;
        busy.block();
        CHECK (browser->load (busy.p, wd, path.c_str(), reason, sizeof reason));
        busy.block();
        const auto mix = voiceId (wd, V::waveMix);
        CHECK (fileOf (busy, wd) == "Samples/near.wav" && busy.get (mix) == 1);
        CHECK (busy.output.open.empty() && !busy.output.changes.empty() && busy.output.changes.back() == mix);
        busy.screen->on_close (busy.p);
    }
    Host h (f, false);
    CHECK (loaded (h, stateOf (plain (0), {})));
    h.start();
    auto* p = h.p;
    auto* ui = h.screen;
    auto* files = static_cast<const sixteen_plugin_sample_menu_t*> (p->get_extension (p, SIXTEEN_EXT_SAMPLE_MENU));
    CHECK (files && files->struct_size >= sizeof *files && files->version == SIXTEEN_SAMPLE_MENU_VERSION && files->load);
    char why[64] = "";
    auto give = [&] (int voice, const std::string& path) { return files->load (p, uint32_t (voice), path.c_str(), why, sizeof why); };
    ui->on_open (p, 780, 285);
    openWaves (h);
    const auto still = pixels (h);
    h.tap (600, 105);
    CHECK (menu.asked == 1 && menu.target == uint32_t (wd) && menu.label == voiceSpecs[wd].name && menu.current.empty() && menu.types == "wav");
    CHECK (pixels (h) == still); // the page's own list stays out of it
    ui->on_close (p);
    int unsaved = marks;
    CHECK (give (wd, stick.root+"/Samples/near.wav") && marks > unsaved);
    CHECK (fileOf (h, wd) == "Samples/near.wav" && h.get (voiceId (wd, V::waveMix)) == 1);
    auto out = strike (h, 2048);
    for (size_t i = 0; i < sound.size(); ++i) CHECK (out[i] == sound[i]*(1.f/32768));
    // It stays open for the next try. What the drum cannot play is refused with a reason and changes nothing.
    unsaved = marks;
    const auto before = saved (h);
    CHECK (!give (wd, stick.root+"/Samples/text.wav") && std::strlen (why) > 4);
    CHECK (!give (wd, stick.root+"/Samples/gone.wav") && !give (wd, "Samples/near.wav") && !give (voiceCount, stick.root+"/Samples/near.wav"));
    char tight[4] = "abc";
    CHECK (!files->load (p, wd, (stick.root+"/Samples/gone.wav").c_str(), tight, 3) && tight[2] == 0);
    CHECK (!files->load (p, wd, (stick.root+"/Samples/gone.wav").c_str(), nullptr, 0));
    CHECK (saved (h) == before && marks == unsaved);
    // A file on another drive keeps its whole path, in the project too. The menu opens on it, NEXT walks its folder.
    const auto place = usb.root+"/Samples/far.wav";
    CHECK (give (wd, place) && fileOf (h, wd) == place);
    Host again (f, false);
    CHECK (loaded (again, saved (h)) && fileOf (again, wd) == place);
    again.start();
    out = strike (again, 2048);
    for (size_t i = 0; i < far.size(); ++i) CHECK (out[i] == far[i]*(1.f/32768));
    usb.file ("Samples/next.wav", wavFile (sound));
    ui->on_open (p, 780, 285);
    h.tap (600, 105);
    CHECK (menu.asked == 2 && menu.current == place);
    h.tap (718, 157);
    CHECK (fileOf (h, wd) == usb.root+"/Samples/next.wav");
    // The drum it was asked for gets the file, whatever the page shows by then.
    h.tap (110, 248);
    CHECK (give (wd, stick.root+"/Samples/near.wav") && fileOf (h, wd) == "Samples/near.wav" && fileOf (h, padVoice[1]).empty());
    // Mix stays where the player put it when another file follows, 0 % included.
    h.set (voiceId (wd, V::waveMix), 0);
    CHECK (give (wd, usb.root+"/Samples/next.wav") && fileOf (h, wd) == usb.root+"/Samples/next.wav");
    CHECK (h.get (voiceId (wd, V::waveMix)) == 0);
    CHECK (give (wd, stick.root+"/Samples/near.wav"));
    h.set (voiceId (wd, V::waveMix), 1);
    // PLAY is still on straight after the menu. It is off when the page opens afresh, or later once the menu has gone.
    CHECK (files->closed);
    enum { straight, reopened, afresh, later };
    for (int way : { straight, reopened, afresh, later })
    {
        const bool chosen = way == straight || way == reopened;
        ui->on_close (p);
        ui->on_open (p, 780, 285);
        h.tap (250, 60); // PLAY
        if (way != afresh) h.tap (600, 105);
        ui->on_close (p);
        if (way == straight || way == later) files->closed (p, wd);
        if (way == later) usleep (1100000);
        ui->on_open (p, 780, 285);
        if (way == reopened) files->closed (p, wd); // a host may show the page first
        p->reset (p);
        h.tap (35, 248);
        float peak = 0;
        for (int i = 0; i < 8; ++i) peak = std::max (peak, float (h.block()));
        CHECK ((peak > .01f) == chosen);
    }
    // A menu that never covered the page is over too: the next opening is a fresh one.
    ui->on_close (p);
    ui->on_open (p, 780, 285);
    h.tap (250, 60);
    h.tap (600, 105);
    files->closed (p, wd);
    ui->on_close (p);
    ui->on_open (p, 780, 285);
    p->reset (p);
    h.tap (35, 248);
    for (int i = 0; i < 8; ++i) CHECK (h.block() < 1e-4);
    // A host may load while the page shows: it draws what the drum has now, also when it starts again.
    auto draws = [&] { pixels (h); return paints.load(); };
    int drawn = draws();
    CHECK (give (wd, usb.root+"/Samples/next.wav") && paints > drawn);
    h.stop();
    drawn = draws();
    h.start();
    CHECK (paints > drawn);
    // A finger on another control does not keep a first file from being heard.
    const int other = padVoice[3];
    CHECK (h.get (voiceId (other, V::waveMix)) == 0 && ui->touch (p, 0, 420, 200));
    CHECK (give (other, usb.root+"/Samples/next.wav") && h.get (voiceId (other, V::waveMix)) == 1);
    ui->touch (p, 2, 420, 200);
    h.output.changes.clear();
    h.block();
    CHECK (h.output.open.empty());
    // Files at the root of the shared folder have neighbours there.
    stick.file ("one.wav", wavFile (sound));
    stick.file ("two.wav", wavFile (far));
    CHECK (give (wd, stick.root+"/one.wav") && fileOf (h, wd) == "one.wav");
    h.tap (35, 248);
    h.tap (718, 157);
    CHECK (fileOf (h, wd) == "two.wav");
    h.tap (600, 157);
    CHECK (fileOf (h, wd) == "one.wav");
    // A reset while a strike rings on in a tail: the drum still takes the files that follow.
    for (int i = 0; i < 40; ++i) h.block();
    h.block (64, { note (36, 1) });
    for (int i = 0; i < 3; ++i) h.block();
    h.block (64, { note (36, 2) });
    p->reset (p);
    for (const char* name : { "/two.wav", "/one.wav" })
    {
        CHECK (give (wd, stick.root+name));
        for (int i = 0; i < 40; ++i) h.block();
        p->on_main_thread (p);
    }
    p->reset (p);
    out = strike (h, 2048);
    for (size_t i = 0; i < sound.size(); ++i) CHECK (out[i] == sound[i]*(1.f/32768));
    // A menu that cannot open now leaves the page's own list.
    menu.opens = false;
    const auto page = pixels (h);
    h.tap (600, 105);
    CHECK (pixels (h) != page);
    ui->on_close (p);
    menu = {};
}
