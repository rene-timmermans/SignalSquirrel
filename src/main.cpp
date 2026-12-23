// SPDX-License-Identifier: GPL-3.0-or-later
#include "installationcheck.h"
#include "language.h"
#include "mainwindow.h"
#include "signalsquirrel_version.h"

#include <KAboutData>
#include <KCrash>
#include <KIconTheme>
#include <KLocalizedString>
#include <KStyleManager>

#include <QApplication>
#include <QCommandLineParser>
#include <QDir>
#include <QFile>
#include <QIcon>
#include <QStandardPaths>
#include <QTemporaryDir>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
    // The installed-package probe uses the real executable and its resources,
    // with temporary settings and synthetic measurements only.
    bool checkInstallation = false;
    for (int i = 1; i < argc; ++i) {
        checkInstallation |= QByteArray(argv[i]) == "--check-installation";
    }
    QTemporaryDir checkConfig;
    if (checkInstallation) {
        if (!checkConfig.isValid()) {
            return 1;
        }
        // The settings probe of the upgrade acceptance reads the throwaway
        // profile it was given; every other check starts from empty settings.
        if (!qEnvironmentVariableIsSet("SSQ_CHECK_SETTINGS")) {
#ifdef Q_OS_WIN
            // Windows has no XDG_CONFIG_HOME: the test mode of QStandardPaths
            // moves every settings file to a folder of its own, emptied first.
            // Only our own files: other Qt programs in test mode use the same folder.
            QStandardPaths::setTestModeEnabled(true);
            for (const auto location : {QStandardPaths::GenericConfigLocation, QStandardPaths::GenericStateLocation}) {
                const QString folder = QStandardPaths::writableLocation(location);
                if (folder.isEmpty()) {
                    continue;
                }
                for (const auto &name : {u"signalsquirrelrc"_s, u"signalsquirrelstaterc"_s, u"klanguageoverridesrc"_s}) {
                    QFile::remove(folder + u'/' + name);
                }
            }
#else
            qputenv("XDG_CONFIG_HOME", checkConfig.path().toLocal8Bit());
            qputenv("XDG_STATE_HOME", checkConfig.path().toLocal8Bit());
#endif
        }
        qputenv("SSQ_DEVICE_SCAN", "manual");
        const QString checkLanguage = qEnvironmentVariable("SSQ_CHECK_LANGUAGE");
        if (checkLanguage == QStringLiteral("nl") || checkLanguage == QStringLiteral("en_US")) {
            Language::setCurrent(checkLanguage);
        }
    }
    // The language choice must be in the environment before KDE Frameworks and
    // Qt load their catalogs, which happens while QApplication is constructed.
    Language::apply();
    // Breeze icons and style also when running outside a Plasma session.
    KIconTheme::initTheme();
    QApplication app(argc, argv);
    KStyleManager::initStyle();
    KLocalizedString::setApplicationDomain("signalsquirrel");
    // Running from the build tree: use the catalogs compiled next to the binary.
    const QString buildLocale = QCoreApplication::applicationDirPath() + u"/../locale"_s;
    if (QDir(buildLocale).exists()) {
        KLocalizedString::addDomainLocaleDir("signalsquirrel", QDir(buildLocale).canonicalPath());
    }

    KAboutData about(u"signalsquirrel"_s,
                     i18n("SignalSquirrel"),
                     QStringLiteral(SIGNALSQUIRREL_VERSION_STRING),
                     i18n("Wi-Fi site survey, heatmaps and 802.11k/v/r roaming diagnostics"),
                     KAboutLicense::GPL_V3,
                     i18n("© 2026 Infodatek"));
    about.setDesktopFileName(u"com.infodatek.signalsquirrel"_s);
    // Installed hicolor icon first; the bundled copy covers running from the build tree.
    const QIcon appIcon = QIcon::fromTheme(u"com.infodatek.signalsquirrel"_s, QIcon(u":/icons/signalsquirrel.png"_s));
    about.setProgramLogo(appIcon);
    KAboutData::setApplicationData(about);
    QApplication::setWindowIcon(appIcon);
    KCrash::initialize();

    QCommandLineParser parser;
    QCommandLineOption installationOption(QStringLiteral("check-installation"));
    installationOption.setFlags(QCommandLineOption::HiddenFromHelp);
    parser.addOption(installationOption);
    parser.addPositionalArgument(u"survey"_s, i18n("Survey file to open"), u"[survey.ssq]"_s);
    about.setupCommandLine(&parser);
    parser.process(app);
    about.processCommandLine(&parser);

    if (parser.isSet(installationOption)) {
        return checkInstalledApplication(app);
    }

    auto *window = new MainWindow;
    window->show();
    if (!parser.positionalArguments().isEmpty()) {
        window->openFile(parser.positionalArguments().constFirst());
    }
    return app.exec();
}
