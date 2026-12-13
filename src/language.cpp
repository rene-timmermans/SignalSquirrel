// SPDX-License-Identifier: GPL-3.0-or-later
#include "language.h"

#include <KLocalizedString>

#include <QLocale>
#include <QSettings>
#include <QStandardPaths>

#include <clocale>
#include <cstring>

using namespace Qt::StringLiterals;

namespace
{
// Same file, group and key as KXmlGui's KSwitchLanguageDialog.
constexpr auto ConfigFile = "klanguageoverridesrc";
constexpr auto Group = "Language";
constexpr auto Key = "signalsquirrel";

struct SavedVariable {
    bool set = false;
    QByteArray value;
};
// The environment before apply(); a function-local static, so nothing is
// constructed before main().
// Every variable apply() may change.
constexpr const char *Touched[] = {"LANGUAGE",
                                   "LC_MESSAGES",
                                   "LC_ALL",
                                   "LC_CTYPE",
                                   "LC_NUMERIC",
                                   "LC_TIME",
                                   "LC_COLLATE",
                                   "LC_MONETARY",
                                   "LC_PAPER",
                                   "LC_NAME",
                                   "LC_ADDRESS",
                                   "LC_TELEPHONE",
                                   "LC_MEASUREMENT",
                                   "LC_IDENTIFICATION"};
struct SavedEnvironment {
    QList<std::pair<QString, SavedVariable>> variables;
};
SavedEnvironment &saved()
{
    static SavedEnvironment environment;
    return environment;
}
bool s_applied = false;

QString configPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + u'/' + QLatin1String(ConfigFile);
}

SavedVariable save(const char *name)
{
    return {qEnvironmentVariableIsSet(name), qgetenv(name)};
}

#ifdef Q_OS_WIN
// The C library of Windows has no message locale: gettext follows LANGUAGE.
bool messagesLocaleIsC()
{
    return false;
}

bool localeAvailable(const QString &)
{
    return false;
}
#else
bool isCLocale(const char *name)
{
    return !name || std::strcmp(name, "C") == 0 || std::strcmp(name, "POSIX") == 0 || std::strncmp(name, "C.", 2) == 0;
}

// The probes below change the process locale for a moment. They only run from
// apply(), before QApplication exists and before any other thread is started,
// so setlocale() is safe here (concurrency-mt-unsafe does not apply).

// Restores the "C" locale a process starts in; it always exists.
void resetMessagesLocale()
{
    if (!std::setlocale(LC_MESSAGES, "C")) { // NOLINT(concurrency-mt-unsafe)
        qWarning("cannot restore the C locale for messages");
    }
}

// Locale the C library would use for messages with the current environment.
bool messagesLocaleIsC()
{
    const bool c = isCLocale(std::setlocale(LC_MESSAGES, "")); // NOLINT(concurrency-mt-unsafe)
    resetMessagesLocale();
    return c;
}

bool localeAvailable(const QString &name)
{
    const bool ok = std::setlocale(LC_MESSAGES, name.toLocal8Bit().constData()) != nullptr; // NOLINT(concurrency-mt-unsafe)
    resetMessagesLocale();
    return ok;
}
#endif

void restore(QProcessEnvironment &env, const QString &name, const SavedVariable &saved)
{
    if (saved.set) {
        env.insert(name, QString::fromLocal8Bit(saved.value));
    } else {
        env.remove(name);
    }
}
} // namespace

QList<Language::Choice> Language::choices()
{
    return {
        {QString(), i18nc("@item:inmenu language", "System Default")},
        {u"en_US"_s, u"English"_s},
        {u"nl"_s, QLocale(QLocale::Dutch).nativeLanguageName()},
    };
}

QString Language::current()
{
    QSettings settings(configPath(), QSettings::IniFormat);
    settings.beginGroup(QLatin1String(Group));
    return settings.value(QLatin1String(Key)).toString();
}

void Language::setCurrent(const QString &code)
{
    QSettings settings(configPath(), QSettings::IniFormat);
    settings.beginGroup(QLatin1String(Group));
    if (code.isEmpty()) {
        settings.remove(QLatin1String(Key));
    } else {
        settings.setValue(QLatin1String(Key), code);
    }
}

void Language::apply()
{
    if (!s_applied) {
        for (const char *name : Touched) {
            saved().variables.append({QString::fromLatin1(name), save(name)});
        }
        s_applied = true;
    }
    const QString code = current();
    if (code.isEmpty()) {
        return;
    }
    // LANGUAGE alone is enough: gettext (this application and KDE Frameworks)
    // and Qt (QLocale::uiLanguages(), its own catalogs) all follow it, and the
    // chosen language does not need a generated system locale. Number and date
    // formats keep following the system.
    qputenv("LANGUAGE", code.toLocal8Bit());

    // Except in the C locale, where gettext ignores LANGUAGE. Use any real
    // locale for messages then, preferably one of the chosen language.
    if (messagesLocaleIsC()) {
        const QString native = (code.contains(u'_') ? code : QLocale(code).name()) + u".UTF-8"_s;
        for (const QString &candidate : {native, u"en_US.UTF-8"_s}) {
            if (localeAvailable(candidate)) {
                // LC_ALL=C overrides LC_MESSAGES. Spell it out per category
                // instead, so only the messages change.
                if (qEnvironmentVariableIsSet("LC_ALL")) {
                    const QByteArray all = qgetenv("LC_ALL");
                    for (const char *name : Touched) {
                        if (std::strncmp(name, "LC_", 3) == 0 && std::strcmp(name, "LC_ALL") != 0) {
                            qputenv(name, all);
                        }
                    }
                    qunsetenv("LC_ALL");
                }
                qputenv("LC_MESSAGES", candidate.toLocal8Bit());
                break;
            }
        }
    }
}

QProcessEnvironment Language::originalEnvironment()
{
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    if (s_applied) {
        for (const auto &[name, variable] : std::as_const(saved().variables)) {
            restore(env, name, variable);
        }
    }
    return env;
}

QString Language::handbookLanguage()
{
    const QStringList languages = KLocalizedString::languages();
    for (const QString &l : languages) {
        if (l.startsWith(u"nl"_s)) {
            return u"nl"_s;
        }
        if (l.startsWith(u"en"_s) || l == u"C"_s) {
            return u"en"_s;
        }
    }
    return u"en"_s;
}
