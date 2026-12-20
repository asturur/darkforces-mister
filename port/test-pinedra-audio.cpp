#include "PinedraAudio.h"
#include <cassert>
#include <cmath>
#include <cstdio>

static unsigned consumed;

static void mix(float* out, unsigned count, float volume)
{
    assert(count <= 256);
    // iMUSE supplies two lookahead frames without advancing its read pointer.
    for (unsigned i = 0; i < count + 2; ++i)
    {
        const float value = float((consumed + i) % 17) * volume;
        out[2 * i] = value;
        out[2 * i + 1] = -value;
    }
    consumed += count;
}

int main()
{
    PinedraEffects fx;
    for (int linear = 0; linear <= 1; ++linear)
    {
        fx.reset();
        consumed = 0;
        unsigned written = 0;
        const unsigned sizes[] = {512, 512, 1024, 637, 511, 4096, 65, 777};
        for (unsigned n = 0; written < 48000; ++n)
        {
            unsigned frames = sizes[n % 8];
            if (frames > 48000 - written) frames = 48000 - written;
            const bool silent = n == 4;
            float out[8194] = {};
            out[2 * frames] = 123;
            fx.render(out, frames, mix, 0.5f, linear, silent);
            assert(out[2 * frames] == 123);
            for (unsigned i = 0; i < frames; ++i)
            {
                const double position = (written + i) * 11025.0 / 48000.0;
                const unsigned index = unsigned(position);
                const double a = index % 17, b = (index + 1) % 17;
                const double weight = linear ? position - index : 0;
                const double expected = silent ? 0 : (a + (b - a) * weight) / 2;
                assert(std::abs(out[2 * i] - expected) < 1e-6);
                assert(std::abs(out[2 * i + 1] + expected) < 1e-6);
            }
            written += frames;
            assert(consumed == written * 11025 / 48000);
        }
        assert(consumed == 11025);
    }
    puts("iMUSE stereo timing, interpolation and silence passed at 48 kHz");
}
