// SPDX-License-Identifier: GPL-3.0-or-later
// Information elements arrive in beacons and probe responses from anyone in
// radio range: the most exposed input of the application.
#include "ieparser.h"

#include <cstddef>
#include <cstdint>

extern "C" int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
    if (size < 1) {
        return 0;
    }
    BssInfo bss;
    // First byte selects the band so band dependent code paths are reached.
    static const int freqs[] = {2437, 5200, 6135, 0};
    bss.freqMhz = freqs[data[0] % 4];
    // Deep copy into an exactly sized heap buffer so ASan sees overreads.
    const QByteArray ies(reinterpret_cast<const char *>(data + 1), qsizetype(size - 1));
    parseInformationElements(ies, bss);

    // Exercise the derived accessors too.
    (void)bss.securityLabel();
    (void)bss.bandName();
    (void)bss.ft();
    return 0;
}
