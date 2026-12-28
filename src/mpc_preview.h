// A short dry listen, independent of every drum, the kit effects and the SC Key output.
#pragma once

#include "wave_file.h"
#include <atomic>

namespace foundry
{
struct WavePreview
{
    // Only the main thread fills or frees a buffer. The audio thread swaps
    // its own index for the newest published one at a block boundary.
    struct Buffer
    {
        wavefile::Block<int16_t> data;
        uint32_t frames = 0, capacity = 0;
    };
    Buffer buffers[3];
    static constexpr int fresh = 4;
    int writer = 0, reader = 1;
    std::atomic<int> middle { 2 };
    uint32_t at = 0;
    float last = 0, fade = 0;
    bool sent = false;

    void publish()
    {
        writer = middle.exchange (writer | fresh, std::memory_order_acq_rel) & ~fresh;
    }
    bool start (const Wave& wave, double rate)
    {
        auto& b = buffers[writer];
        const auto frames = std::min (wave.frames, uint32_t (rate * 2));
        if (frames > b.capacity)
        {
            auto data = wavefile::block<int16_t> (frames);
            if (!data) return false;
            b.data = std::move (data);
            b.capacity = frames;
        }
        std::copy_n (wave.data, frames, b.data.get());
        b.frames = frames;
        publish();
        sent = true;
        return true;
    }
    void cancel()
    {
        if (!sent) return;
        buffers[writer].frames = 0;
        publish();
        sent = false;
    }
    // Audio thread, including panic and reset. Never wait for the browser.
    void take()
    {
        reader = middle.exchange (reader, std::memory_order_acq_rel) & ~fresh;
        at = 0;
        fade = last * 0.9f;
    }
    void reset()
    {
        if (middle.load (std::memory_order_acquire) & fresh) take();
        at = buffers[reader].frames;
        last = fade = 0;
    }
    bool render (float* left, float* right, uint32_t frames)
    {
        if (middle.load (std::memory_order_acquire) & fresh) take();
        const auto& b = buffers[reader];
        if (at == b.frames && !fade) return false;
        for (uint32_t i = 0; i < frames && (at < b.frames || fade); ++i)
        {
            // Ramp out on a new selection or the end of a long recording.
            last = fade;
            if (at < b.frames)
            {
                last += b.data[at++] * (0.25f / 32768.f);
                if (at == b.frames) fade = last;
            }
            fade = std::fabs (fade) > 0.00001f ? fade * 0.9f : 0.f;
            // Limit only the audition. With Clip off the kit can exceed unity.
            auto mix = [this] (float sample) {
                return sample + std::clamp (last, std::min (0.f, -1.f - sample), std::max (0.f, 1.f - sample));
            };
            left[i] = mix (left[i]);
            if (right) right[i] = mix (right[i]);
        }
        if (at < b.frames || fade) return true;
        last = 0;
        return false;
    }
};
}
