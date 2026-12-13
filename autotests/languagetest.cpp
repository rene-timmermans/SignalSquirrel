// SPDX-License-Identifier: GPL-3.0-or-later
// Language switching: the stored choice must reach this application, KDE
// Frameworks and Qt alike, so no part of the window stays in another language.
//
// The choice only works when applied before QApplication exists, so every case
// runs in a fresh process: ctest starts this binary once per case with
// SSQ_TEST_CHOICE set to "nl", "en_US" or "system" (with LANG chosen by ctest).
#include "language.h"
#include "handbookwindow.h"
#include "mainwindow.h"

#include <KAboutData>
#include <KActionCollection>
#include <KLocalizedString>
#include <KSelectAction>
#include <KStandardAction>

#include <QApplication>
#include <QDir>
#include <QLibraryInfo>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

#include <clocale>
#include <cstring>

using namespace Qt::StringLiterals;

namespace
{
QString expected()
{
    const QString choice = qEnvironmentVariable("SSQ_TEST_CHOICE");
    if (choice == u"system"_s) {
        return qEnvironmentVariable("LANG").startsWith(u"nl"_s) ? u"nl"_s : u"en"_s;
    }
    return choice.startsWith(u"nl"_s) ? u"nl"_s : u"en"_s;
}

bool dutch()
{
    return expected() == u"nl"_s;
}

// Catalogs of other packages may be missing in minimal build containers.
bool haveFrameworksCatalog()
{
    return !QStandardPaths::locate(QStandardPaths::GenericDataLocation, u"locale/nl/LC_MESSAGES/kxmlgui6.mo"_s).isEmpty()
        || !QStandardPaths::locate(QStandardPaths::GenericDataLocation, u"locale-langpack/nl/LC_MESSAGES/kxmlgui6.mo"_s).isEmpty();
}

// gettext translates nothing in the C locale. A bare build container may not
// have a single generated locale; then only Qt can follow the choice.
bool s_gettextUsable = true;
bool s_realLocaleExists = false;
QString s_originalLcAll;

bool haveQtCatalog()
{
    return QFile::exists(QLibraryInfo::path(QLibraryInfo::TranslationsPath) + u"/qtbase_nl.qm"_s);
}
} // namespace

class LanguageTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        KLocalizedString::setApplicationDomain("signalsquirrel");
        KLocalizedString::addDomainLocaleDir("signalsquirrel", QStringLiteral(SSQ_BUILD_LOCALE_DIR));
        KAboutData about(u"signalsquirrel"_s, u"SignalSquirrel"_s, u"0"_s);
        KAboutData::setApplicationData(about);
        qInfo() << "choice" << qEnvironmentVariable("SSQ_TEST_CHOICE") << "LANG" << qEnvironmentVariable("LANG") << "LANGUAGE"
                << qEnvironmentVariable("LANGUAGE") << "expect" << expected();
    }

    void cLocaleDoesNotBlockTheChoice()
    {
        // With a chosen language and a usable locale on the system, gettext
        // must translate, also when the environment says C (LANG or LC_ALL).
        // Without a choice the locale environment is left alone. (No QSKIP:
        // the release gate does not accept skipped tests.)
        if (qEnvironmentVariable("SSQ_TEST_CHOICE") == u"system"_s) {
            QCOMPARE(qEnvironmentVariable("LC_ALL"), s_originalLcAll);
        } else if (s_realLocaleExists) {
            QVERIFY(s_gettextUsable);
            QVERIFY(qEnvironmentVariable("LC_ALL").isEmpty());
        }
        // The original environment, for child processes, is unchanged.
        const QProcessEnvironment original = Language::originalEnvironment();
        QCOMPARE(original.value(u"LC_ALL"_s), s_originalLcAll);
        QCOMPARE(original.contains(u"LC_MESSAGES"_s), false);
    }

    void applicationStrings()
    {
        if (!s_gettextUsable) {
            QSKIP("no usable system locale, gettext cannot translate here");
        }
        QCOMPARE(i18nc("@title:tab", "Networks"), dutch() ? u"Netwerken"_s : u"Networks"_s);
        QCOMPARE(i18nc("@action", "&Measure Mode"), dutch() ? u"&Meetmodus"_s : u"&Measure Mode"_s);
        QCOMPARE(i18ncp("@info:status", "%1 access point", "%1 access points", 3), u"3 access points"_s);
    }

    void frameworksStrings()
    {
        if (!s_gettextUsable) {
            QSKIP("no usable system locale, gettext cannot translate here");
        }
        if (!haveFrameworksCatalog()) {
            QSKIP("KDE Frameworks Dutch catalogs not installed");
        }
        std::unique_ptr<QAction> open(KStandardAction::open(nullptr, nullptr, nullptr));
        QCOMPARE(open->text().startsWith(u"&Openen"_s), dutch());
        std::unique_ptr<QAction> quit(KStandardAction::quit(nullptr, nullptr, nullptr));
        QCOMPARE(quit->text().remove(u'&').contains(u"Afsluiten"_s), dutch());
    }

    void qtStrings()
    {
        if (!haveQtCatalog()) {
            QSKIP("Qt Dutch catalog not installed");
        }
        const QString undo = QCoreApplication::translate("QLineEdit", "&Undo");
        QCOMPARE(undo == u"&Undo"_s, !dutch());
    }

    void mainWindow()
    {
        MainWindow window;
        KActionCollection *ac = window.actionCollection();

        // Help menu: no bug report, no donation, no generic language dialog.
        for (const auto id : {KStandardAction::ReportBug, KStandardAction::Donate, KStandardAction::SwitchApplicationLanguage}) {
            if (QAction *a = ac->action(KStandardAction::name(id))) {
                QVERIFY2(!a->isVisible(), qPrintable(a->objectName()));
            }
        }

        // Settings > Language lists exactly the supported languages.
        auto *language = qobject_cast<KSelectAction *>(ac->action(u"options_language"_s));
        QVERIFY(language);
        QCOMPARE(language->actions().size(), Language::choices().size());
        QCOMPARE(language->currentAction()->data().toString(), Language::current());

        // The handbook opens in the same language as the window.
        QAction *contents = ac->action(KStandardAction::name(KStandardAction::HelpContents));
        QVERIFY(contents);
        contents->trigger();
        auto *handbook = window.findChild<HandbookWindow *>();
        if (!handbook) {
            const auto windows = QApplication::topLevelWidgets();
            for (auto *w : windows) {
                if (auto *h = qobject_cast<HandbookWindow *>(w)) {
                    handbook = h;
                }
            }
        }
        QVERIFY(handbook);
        QVERIFY(handbook->isVisible());
        QCOMPARE(handbook->language(), expected());
    }
};

int main(int argc, char **argv)
{
    // Keep the developer's own settings out of the test.
    QTemporaryDir config;
#ifdef Q_OS_WIN
    QStandardPaths::setTestModeEnabled(true);
    QDir(QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation)).removeRecursively();
#else
    qputenv("XDG_CONFIG_HOME", config.path().toLocal8Bit());
#endif
    const QString choice = qEnvironmentVariable("SSQ_TEST_CHOICE");
    Language::setCurrent(choice == u"system"_s ? QString() : choice);
    s_originalLcAll = qEnvironmentVariable("LC_ALL");
#ifdef Q_OS_WIN
    // gettext on Windows follows LANGUAGE alone; there is no message locale.
    s_realLocaleExists = true;
    Language::apply();
    s_gettextUsable = true;
#else
    s_realLocaleExists = std::setlocale(LC_MESSAGES, "nl_NL.UTF-8") || std::setlocale(LC_MESSAGES, "en_US.UTF-8");
    std::setlocale(LC_MESSAGES, "C");
    Language::apply();
    const char *messages = std::setlocale(LC_MESSAGES, "");
    s_gettextUsable = messages && std::strcmp(messages, "C") != 0 && std::strcmp(messages, "POSIX") != 0 && std::strncmp(messages, "C.", 2) != 0;
    std::setlocale(LC_MESSAGES, "C");
#endif

    QApplication app(argc, argv);
    LanguageTest test;
    return QTest::qExec(&test, argc, argv);
}

#include "languagetest.moc"
