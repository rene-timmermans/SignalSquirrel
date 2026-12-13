// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <KConfigBase>
#include <kconfig_version.h>

// Writes pending settings to disk now. KDE Frameworks 6.33 renamed sync() to
// syncNow(); older Frameworks (the SteamOS baseline) only have sync().
inline bool writeConfigNow(KConfigBase &config)
{
#if KCONFIG_VERSION >= QT_VERSION_CHECK(6, 33, 0)
    return config.syncNow();
#else
    return config.sync();
#endif
}
