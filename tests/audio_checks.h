// Behavioral tests through each platform's actual CLAP entry. Compare renders
// within a build so these checks also run on desktop and on different FPUs.
int audioChecks()
{
    int failures = 0, checks = 0;
    auto check = [&] (bool ok, const char* what) {
        ++checks;
        if (!ok) { ++failures; std::fprintf (stderr, "FAIL audio: %s\n", what); }
    };
    auto run = [] (const Scenario& s, bool reset = false) {
        std::vector<float> out;
        render (s, &out, reset);
        return out;
    };
    auto peak = [] (const std::vector<float>& out, size_t start, size_t end = SIZE_MAX) {
        float p = 0.0f;
        for (size_t i = start * 2; i < 2 * std::min (end, out.size() / 2); ++i) p = std::max (p, std::fabs (out[i]));
        return p;
    };
    auto note = [] (uint64_t t, int key, double velocity = 1.0) { return Event { t, Event::noteOn, "", double (key), velocity }; };
    auto val = [] (uint64_t t, const char* name, double x) { return Event { t, Event::param, name, x }; };
    Scenario base;
    base.rate = 44100;
    base.block = 64;
    base.seconds = 0.25;
    auto s = base;
    s.values = { { "BD Flt Type", 1 }, { "BD Cutoff", .2 }, { "BD Reso", 1 }, { "BD Decay", 0 }, { "Kit Decay", -1 } };
    s.events = { note (0, 36) };
    auto a = run (s);
    check (peak (a, 2544) > .1 && std::fabs (a[5088] - a[5086]) < .1, "resonant kick tail");
    s.values = { { "Kit Tune", -12 }, { "Kit Decay", -1 }, { "CL Tune", -24 }, { "CL Decay", 0 }, { "CL Attack", 0 },
                 { "CL Level", 0 }, { "CL Flt Type", 1 }, { "CL Cutoff", .44 }, { "CL Reso", 1 } };
    s.events = { note (0, 49) };
    a = run (s);
    check (peak (a, 528) > .1 && std::fabs (a[1056] - a[1054]) < .1, "resonant clave tail");
    s.values = { { "Analog Filter", -.6 } };
    s.events = { note (0, 36), val (512, "Analog Filter", 0), val (176400, "Analog Filter", -.6) };
    s.seconds = 4.2;
    a = run (s);
    check (peak (a, 0, 512) > .1 && peak (a, 176400) < 1e-6, "filter bypass clears history");
    s = base;
    for (bool off : { false, true })
    {
        s.values = { { "Analog Filter", off ? .8 : 0 }, { "Analog Reso", .8 } };
        s.events = { note (0, 36), val (768, "Analog Filter", off ? 0 : -.6) };
        a = run (s);
        s.block = 37;
        check (std::fabs (a[1536] - a[1534]) < .03 && a == run (s) && peak (a, 900) > .1,
               off ? "filter bypass during a hit" : "filter engagement during a hit");
        s.block = 64;
    }
    // HP to bypass to LP inside one 88-sample fade. A third path waits
    // for the first fade, unless its predecessor was never heard.
    for (unsigned gap : { 0u, 1u, 32u, 64u })
    {
        s = base;
        s.values = { { "Analog Filter", .8 }, { "Analog Reso", .8 } };
        s.events = { note (0, 36), val (768, "Analog Filter", 0), val (768 + gap, "Analog Filter", -.8) };
        a = run (s);
        s.block = 37;
        const bool same = a == run (s);
        if (gap)
            s.events.back().frame = 856;
        else
            s.events.erase (s.events.begin() + 1);
        float jump = 0;
        for (size_t i = 768 * 2; i < 960 * 2; ++i)
            jump = std::max (jump, std::fabs (a[i] - a[i - 2]));
        check (same && jump < .03 && peak (a, 960) > .1 && a == run (s), "three filter paths during one fade");
    }
    s = base;
    s.values = { { "Analog Filter", -1 }, { "Analog Reso", .93 } };
    s.events = { note (0, 36), val (768, "Analog Filter", 0) };
    a = run (s);
    s.events.insert (s.events.begin() + 1, val (768, "Analog Filter", -.015));
    check (a == run (s), "same-frame cutoff must not retune the outgoing path");

    s.events = { note (0, 36), val (768, "Analog Filter", 0), val (769, "Analog Filter", -.015) };
    a = run (s);
    s.events.back().frame = 856;
    check (a == run (s), "a changed cutoff is not a reversal to the previous path");

    s = base;
    s.events = { note (0, 36) };
    a = run (s);
    for (const char* drive : { "Analog Drive", "BD Drive" })
    {
        s.events = { note (0, 36), val (640, drive, .00001), val (1088, drive, 0) };
        const auto wet = run (s);
        float delta = 0;
        for (size_t i = 640 * 2; i < 1100 * 2; ++i)
            delta = std::max (delta, std::fabs (wet[i] - a[i]));
        s.events[1] = val (640, drive, .01);
        const auto driven = run (s);
        check (delta < .00001 && std::fabs (driven[1280] - a[1280]) > .03, drive);
    }

    // At long decay and high sample rates even a tiny excess in the
    // rotation radius can turn a release into a rising tone.
    for (bool rim : { false, true })
    {
        s = base;
        s.rate = rim ? 768000 : 192000;
        s.seconds = 1.5;
        s.block = 512;
        s.values = { { "Keys Voice", rim ? 2.0 : 1.0 }, { "Clip", 0 }, { "Kit Decay", 1 }, { "Kit Tune", rim ? 12.0 : 0.0 },
                     { "BD Tune", 23 }, { "BD Decay", 1 }, { "BD Body Depth", 0 }, { "BD LFO Target", 2 },
                     { "BD LFO Wave", 3 }, { "BD LFO Depth", 1 }, { "RS Model", 1 }, { "RS Tune", 24 },
                     { "RS Body", 1 }, { "RS Decay", 1 }, { "RS O1 Tune", .915 }, { "RS O1 Decay", 1 },
                     { "RS LFO Target", 2 }, { "RS LFO Wave", 3 }, { "RS LFO Depth", 1 } };
        s.events = { note (0, rim ? 120 : 127, .8) };
        a = run (s);
        auto energy = [&] (size_t start) {
            double sum = 0;
            for (size_t i = start * 2; i < (start + (size_t) s.rate / 4) * 2; ++i)
                sum += a[i] * a[i];
            return sum;
        };
        const double early = energy ((size_t) s.rate / 4);
        check (early > 1 && energy (5 * (size_t) s.rate / 4) < .95 * early, rim ? "high rim decay" : "high kick decay");
    }

    s = base;
    s.events = { note (0, 36), val (512, "Volume", -60) };
    a = run (s);
    check (std::fabs (a[1022]) > .1 && std::fabs (a[1024] - a[1022]) < .03 && peak (a, 640) == 0, "mute ramp");

    s.values = { { "LT Attack", 1 } };
    s.events = { note (0, 44), note (5000, 44) };
    a = run (s);
    for (unsigned block : { 1u, 37u, 128u })
    {
        s.block = block;
        check (peak (a, 5000) > .1 && run (s) == a, "tom noise independent of block size");
    }
    s.events.push_back (val (2802, "Kit Tune", 0));
    check (run (s) == a, "no-op event preserves next attack");
    s = base;
    s.seconds = .6;
    s.bpm = 187.5;
    s.values = { { "CL Decay", 0 }, { "Kit Decay", -1 }, { "CL Sub-Step", 5 }, { "Step", 0 }, { "CL Nudge", 80 } };
    for (int i = 0; i < 10; ++i) s.events.push_back (note (882 * i, 49));
    check (peak (run (s), 17640, 17790) > .1, "last sub-step of a nudged roll");

    s = base;
    s.values = { { "BD Vel Sens", 0 } };
    s.events = { note (0, 36, 0) };
    a = run (s);
    s.events = { note (0, 36, .01) };
    check (a == run (s) && peak (a, 0) > .1, "zero-velocity CLAP attack");
    s.events = { { 0, Event::midi, "", 36, 0, 0x90 } };
    check (peak (run (s), 0) == 0, "MIDI zero is note-off");
    s.values = { { "BD Nudge", 80 } };
    s.events = { note (0, 36), { 32, Event::midi, "", 120, 0, 0xb0 } };
    check (peak (run (s), 0) == 0, "MIDI panic cancels delayed notes");
    s.events = { { 0, Event::noteOn, "", 36, 1, 7 }, { 16, Event::noteOn, "", 36, 1, 8 },
                 { 32, Event::choke, "", -1, 0, 7 } };
    check (peak (run (s), 3544) > .1, "old note ID preserves later hit");
    s.values = { { "BD Cycle", 2 } };
    s.events = { { 32, Event::position, "", 4 }, note (33, 36) };
    check (peak (run (s), 33) > .1, "mid-block bar jump before Cycle note");
    s = base;
    s.rate = 48000;
    s.block = 37;
    s.values = { { "MA Reverb", 1 }, { "MA Delay", 1 }, { "Delay Mode", 2 } };
    s.events = { note (0, 50) };
    check (run (s) == run (s, true), "reset restores phases and random streams");
    s.values = { { "OH Model", 2 }, { "OH Decay", 0 }, { "OH LFO Target", 2 }, { "OH LFO Wave", 3 }, { "OH LFO Depth", -1 } };
    s.events = { note (0, 43) };
    check (peak (run (s), 1920, 2880) > .001, "606 hat burst survives the envelope knee");
    s.values = { { "B2 Model", 1 }, { "B2 Decay", 0 }, { "Kit Decay", -1 }, { "B2 LFO Target", 2 },
                 { "B2 LFO Wave", 3 }, { "B2 LFO Depth", -1 }, { "B2 Attack", 0 }, { "B2 Body Depth", 0 } };
    s.events = { note (0, 40) };
    check (peak (run (s), 1440, 1920) > .001, "909 kick coupling tail");

    s = base;
    s.seconds = 3.1;
    s.values = { { "CL Delay", 1 }, { "CL Decay", 0 }, { "Delay Mode", 1 }, { "Delay Level", 1 },
                 { "Delay Feedback", .6 }, { "Delay Time", 2 } };
    s.events = { note (0, 49), val (10600, "Delay Mode", 0), val (10600, "Delay Feedback", 0),
                 val (10600, "CL Delay", .000001), val (124000, "Delay Mode", 1) };
    for (int i = 13000; i < 122000; i += 9000) s.events.push_back (note (i, 49, .002));
    a = run (s);
    s.values[2].second = 0;
    auto b = run (s);
    check (peak (a, 0, 10000) > .1 && std::equal (a.begin() + 248000, a.end(), b.begin() + 248000), "delay right ring after mode switch");
    s.seconds = 15.3;
    s.values = { { "CL Reverb", 1 }, { "Reverb Time", 1 }, { "Reverb Level", 0 }, { "CL Decay", 0 } };
    s.events = { note (0, 49), val (661500, "Reverb Level", 1), note (661500, 49, .0001) };
    a = run (s);
    check (peak (a, 0) > .1 && peak (a, 661500) < .001, "muted return still decays");
    s.block = 37;
    check (a == run (s), "wet return independent of chunk boundaries");
    // Retrigger with a changed circuit knob. The new value applies to
    // the second hit, even when its pitch and decay are cached.
    for (int model = 0; model < 3; ++model)
    {
        s = base;
        s.values = { { "BD Model", double (model) } };
        s.events = { note (0, 36), note (4096, 36) };
        auto stock = run (s);
        for (const char* knob : { "BD Punch", "BD Snap Time", "BD Asymmetry" })
        {
            s.events = { note (0, 36), val (4096, knob, 1), note (4096, 36) };
            s.block = 128;
            const auto changed = run (s);
            s.block = 37;
            check (std::equal (changed.begin(), changed.begin() + 8192, stock.begin())
                   && changed != stock && changed == run (s), knob);
        }
    }
    std::printf ("Audio checks: %d, failed: %d\n", checks, failures);
    return failures;
}
