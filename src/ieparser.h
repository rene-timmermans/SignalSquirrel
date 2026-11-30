// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "wifitypes.h"

#include <QByteArray>

// Parses 802.11 information elements (beacon / probe response body) into BssInfo.
void parseInformationElements(const QByteArray &ies, BssInfo &bss);
