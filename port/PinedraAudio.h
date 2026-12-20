#pragma once

// iMUSE produces 11025 Hz stereo plus two lookahead frames. MrAudio plays
// 48000 Hz stereo. Consume 147 input frames per 640 output frames, carrying
// the fractional source position between SDL callbacks, even during silence.
class PinedraEffects
{
    static constexpr unsigned step = 147;
    static constexpr unsigned denominator = 640;
    unsigned phase = 0;

public:
    using Mixer = void (*)(float*, unsigned, float);

    void reset() { phase = 0; }

    void render(float* out, unsigned frames, Mixer mix, float volume, bool linear, bool silent)
    {
        // iMUSE can mix at most 256 source frames at once.
        float source[2 * (256 + 2)];
        while (frames)
        {
            const unsigned count = frames > 1024 ? 1024 : frames;
            const unsigned end = phase + count * step;
            mix(source, end / denominator, volume);
            if (!silent)
            {
                unsigned pos = phase;
                for (unsigned i = 0; i < count; ++i, pos += step, out += 2)
                {
                    const float* sample = source + 2 * (pos / denominator);
                    const float fraction = (pos % denominator) * (1.0f / denominator);
                    for (unsigned ch = 0; ch < 2; ++ch)
                    {
                        const float value = sample[ch];
                        out[ch] = linear ? value + (sample[ch + 2] - value) * fraction : value;
                    }
                }
            }
            phase = end % denominator;
            frames -= count;
        }
    }
};
