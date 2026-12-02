// SPDX-License-Identifier: GPL-3.0-or-later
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
#include <QIcon>

using namespace Qt::StringLiterals;

int main(int argc, char **argv)
{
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
    parser.addPositionalArgument(u"survey"_s, i18n("Survey file to open"), u"[survey.ssq]"_s);
    about.setupCommandLine(&parser);
    parser.process(app);
    about.processCommandLine(&parser);

    auto *window = new MainWindow;
    window->show();
    if (!parser.positionalArguments().isEmpty()) {
        window->openFile(parser.positionalArguments().constFirst());
    }
    return app.exec();
}
