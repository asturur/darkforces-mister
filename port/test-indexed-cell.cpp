// Exercise the shared desktop/Pinedra sprite packer without a GL context.
#include <TFE_RenderShared/packIndexedCell.h>
#include <cassert>
#include <cstring>

static void check(bool compressed)
{
    // Use different origins for the asset, cell, offset table and raw data.
    struct Asset {
        u8 prefix[3];
        WaxCell cell;
        u8 bytes[32];
    } asset{};
    auto& cell = asset.cell;
    cell.sizeX = 2;
    cell.sizeY = 3;
    cell.compressed = compressed;
    auto* offsets = asset.bytes + (compressed ? 0 : 6);
    cell.columnOffset = offsets - reinterpret_cast<u8*>(&asset);
    if (compressed) {
        const u32 first = sizeof(WaxCell) + 8;
        const u32 columns[] = {first, first + 5};
        const u8 runs[] = {1, 10, 0x81, 1, 30, 3, 11, 21, 31};
        std::memcpy(offsets, columns, sizeof(columns));
        std::memcpy(asset.bytes + 8, runs, sizeof(runs));
    } else {
        const u32 columns[] = {0, 3};
        const u8 raw[] = {10, 0, 30, 11, 21, 31};
        std::memcpy(offsets, columns, sizeof(columns));
        std::memcpy(asset.bytes, raw, sizeof(raw));
    }
    u8 output[12];
    std::memset(output, 99, sizeof(output));
    TFE_Jedi::packIndexedCell(&asset, &cell, output + 1, 4);
    const u8 expected[] = {99,10,11,99, 99,0,21,99, 99,30,31,99};
    assert(!std::memcmp(output, expected, sizeof(output)));
}

int main()
{
    check(false);
    check(true);
}
