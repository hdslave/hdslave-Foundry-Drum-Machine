// Random patches for the SP-16 edition: any control anywhere in its range, moved while the drums play, at odd block
// sizes. tests/fingerprint-sp16-patches.txt holds what the 0.8.0-sp16.1 build renders. A fast path that is
// only right for the usual settings fails here. Included by fingerprint.cpp.
#pragma once

std::vector<Scenario> randomPatches()
{
    struct Row { std::string name; double lo, hi, def; bool stepped; };
    std::vector<Row> rows;
    {
        const auto* plugin = factory->create_plugin (factory, &host, factory->get_plugin_descriptor (factory, 0)->id);
        plugin->init (plugin);
        const auto* params = static_cast<const clap_plugin_params*> (plugin->get_extension (plugin, CLAP_EXT_PARAMS));
        for (uint32_t i = 0; i < params->count (plugin); ++i)
        {
            clap_param_info info {};
            params->get_info (plugin, i, &info);
            rows.push_back ({ info.name, info.min_value, info.max_value, info.default_value, (info.flags & CLAP_PARAM_IS_STEPPED) != 0 });
        }
        plugin->destroy (plugin);
    }
    static const char* const presets[] = { "", "808-kit", "909-kit", "606-kit", "606-mods", "bent-808", "techno-909", "808-bass", "big-room" };
    static const double rates[] = { 44100, 44100, 44100, 48000, 96000, 32000, 8000, 192000 };
    static const uint32_t blocks[] = { 64, 64, 1, 7, 37, 128 };
    std::vector<Scenario> all;
    for (unsigned p = 0; p < 64; ++p)
    {
        std::mt19937 rnd (9176 * p + 5); // its numbers are the same everywhere; the standard distributions are not
        auto below = [&] (unsigned n) { return (unsigned) (rnd() % n); };
        auto any = [&] (const Row& r) {
            const unsigned how = below (4);
            const double v = how == 0 ? r.def : how == 1 ? (below (2) ? r.lo : r.hi) : r.lo + (r.hi - r.lo) * below (10001) / 10000.0;
            return r.stepped ? std::floor (v + 0.5) : v;
        };
        Scenario s {};
        s.name = "patch-" + std::to_string (p);
        s.preset = presets[below (9)];
        s.rate = rates[below (8)];
        s.block = blocks[below (6)];
        s.bpm = 90 + below (90);
        s.seconds = s.rate > 90000 ? 0.25 : 0.5;
        const unsigned share[] = { 5, 30, 100 }; // per cent of the controls that move
        for (const auto& r : rows)
            if (below (100) < share[p % 3]) s.values.push_back ({ r.name, any (r) });
        const unsigned frames = (unsigned) (s.seconds * s.rate);
        for (unsigned at = 0; at < frames * 3 / 4; at += 1 + below (900))
        {
            const unsigned kind = below (12);
            if (kind < 9)
                for (unsigned k = 0, n = 1 + (below (8) == 0 ? 15 : below (2)); k < n; ++k)
                {
                    // Mostly the pads, now and then any key, and now and then a strike of no strength.
                    const unsigned key = n == 16 ? 36 + k : below (6) == 0 ? below (128) : 36 + below (16);
                    const double strength = below (12) == 0 ? 0.0 : 0.05 + 0.95 * below (128) / 127.0;
                    s.events.push_back ({ at, Event::noteOn, "", (double) key, strength });
                }
            else if (kind == 9)
                s.events.push_back ({ at, Event::choke, "", (double) (36 + below (16)) });
            else
            {
                const auto& r = rows[below ((unsigned) rows.size())];
                s.events.push_back ({ at, Event::param, r.name, any (r) });
            }
        }
        all.push_back (std::move (s));
    }
    return all;
}
