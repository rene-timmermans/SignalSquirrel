// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QList>
#include <QProcessEnvironment>
#include <QString>

// Application language override.
//
// The choice is stored where KDE's own "Switch Application Language" dialog
// keeps it (klanguageoverridesrc), so KXmlGui and the KDE file dialogs agree
// with it. It only takes effect at start-up: apply() must run before the
// QApplication is constructed, because KDE Frameworks and Qt load their
// catalogs while the application object is being created.
namespace Language
{
struct Choice {
    QString code; // empty: follow the system
    QString name; // shown in the menu, in the language itself
};

// System default first, then every language the application is translated to.
QList<Choice> choices();

QString current();
void setCurrent(const QString &code);

// Exports LANGUAGE for the stored choice (and LC_MESSAGES when the system runs
// in the C locale, where gettext ignores LANGUAGE). Call before QApplication.
void apply();

// Environment as it was before apply(), for restarting the application.
QProcessEnvironment originalEnvironment();

// Language of the user manual: "en" or "nl".
QString handbookLanguage();
}
