// SPDX-License-Identifier: GPL-3.0-or-later
#include "filenames.h"

#include <QFileInfo>

QString FileNames::withSuffix(const QString &path, const QString &suffix, const std::function<bool(const QString &existing)> &confirmReplace)
{
    if (path.isEmpty() || path.endsWith(QLatin1Char('.') + suffix, Qt::CaseInsensitive)) {
        return path;
    }
    QString full = path + QLatin1Char('.') + suffix;
    if (QFileInfo::exists(full) && !confirmReplace(full)) {
        return {};
    }
    return full;
}
