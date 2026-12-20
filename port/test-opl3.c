// Feed identical synthetic register changes to the stock and Pinedra paths.
#include "opl3.h"
#include <stdio.h>

static void render(opl3_chip *chip, unsigned frames)
{
    for (unsigned i = 0; i < frames; ++i)
    {
        int16_t samples[4];
        if (i % 17)
        {
            OPL3_GenerateResampled(chip, samples);
            fwrite(samples, sizeof(int16_t), 2, stdout);
        }
        else
        {
            OPL3_Generate4ChResampled(chip, samples);
            fwrite(samples, sizeof(int16_t), 4, stdout);
        }
    }
}

int main(void)
{
    static const unsigned offsets[] = {0, 1, 2, 8, 9, 10, 16, 17, 18};
    static const unsigned rates[] = {44100, 48000};
    opl3_chip chip;
    for (unsigned r = 0; r < 2; ++r)
    {
        OPL3_Reset(&chip, rates[r]);
        render(&chip, 64);
        OPL3_WriteReg(&chip, 0x105, 3);
        for (unsigned pass = 0; pass < 16; ++pass)
        {
            // Exercise paired channels, percussion transitions and vibrato depth.
            OPL3_WriteReg(&chip, 0x104, (pass & 2) ? 0x3f : 0);
            OPL3_WriteReg(&chip, 0xbd, (pass & 1 ? 0x3f : 0) | ((pass & 6) << 5));
            for (unsigned c = 0; c < 18; ++c)
            {
                unsigned bank = c >= 9 ? 0x100 : 0;
                unsigned ch = bank + c % 9;
                for (unsigned op = 0; op < 2; ++op)
                {
                    unsigned slot = bank + offsets[c % 9] + op * 3;
                    unsigned n = 2 * c + op + pass;
                    OPL3_WriteRegBuffered(&chip, 0x20 + slot, 0xc1 | ((n & 3) << 4));
                    OPL3_WriteRegBuffered(&chip, 0x40 + slot, (n << 6) | (n & 7));
                    OPL3_WriteRegBuffered(&chip, 0x60 + slot, ((n & 3 ? 15 : pass) << 4) | pass);
                    OPL3_WriteRegBuffered(&chip, 0x80 + slot, (pass << 4) | (n & 15));
                    OPL3_WriteRegBuffered(&chip, 0xe0 + slot, n & 7);
                }
                OPL3_WriteRegBuffered(&chip, 0xc0 + ch, 0xf0 | (c & 15));
                OPL3_WriteRegBuffered(&chip, 0xd0 + ch, c * 15);
                OPL3_WriteRegBuffered(&chip, 0xa0 + ch, c * 13 + pass);
                OPL3_WriteRegBuffered(&chip, 0xb0 + ch, 0x23 | ((c & 7) << 2));
            }
            render(&chip, 9231);
            for (unsigned c = 0; c < 18; ++c)
            {
                OPL3_WriteReg(&chip, 0xb0 + (c >= 9 ? 0x100 : 0) + c % 9, 0x13);
            }
            render(&chip, 1025);
        }
    }
    return fflush(stdout) || ferror(stdout);
}
