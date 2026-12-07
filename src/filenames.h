// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QString>

#include <functional>

namespace FileNames
{
// Appends the extension when the name does not end in it ("survey v1.2" has
// a dot, but no .ssq). A save dialog checked the name without the extension
// for an existing file, so confirmReplace is asked when the full name exists;
// an empty result means the user declined.
QString withSuffix(const QString &path, const QString &suffix, const std::function<bool(const QString &existing)> &confirmReplace);
}
