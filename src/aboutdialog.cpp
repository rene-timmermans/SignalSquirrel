// SPDX-License-Identifier: GPL-3.0-or-later
#include "aboutdialog.h"

#include <KAboutData>
#include <KCoreAddons>
#include <KLocalizedString>

#include <QApplication>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPalette>
#include <QVBoxLayout>

using namespace Qt::Literals::StringLiterals;

namespace
{
constexpr int MascotSize = 96;
constexpr int TextMinimumWidth = 420;
}

AboutDialog::AboutDialog(QWidget *parent)
    : QDialog(parent)
{
    const KAboutData about = KAboutData::applicationData();
    setObjectName(u"aboutDialog"_s);
    setWindowTitle(i18nc("@title:window", "About %1", about.displayName()));

    auto *layout = new QVBoxLayout(this);
    auto *top = new QHBoxLayout;
    auto *mascot = new QLabel(this);
    mascot->setObjectName(u"aboutMascot"_s);
    // main() sets the application icon as the program logo.
    const QIcon logo = about.programLogo().canConvert<QIcon>() ? about.programLogo().value<QIcon>() : QApplication::windowIcon();
    mascot->setPixmap(logo.pixmap(MascotSize, MascotSize));
    mascot->setAlignment(Qt::AlignTop);
    top->addWidget(mascot);

    const QString url = homepage();
    const QString muted = palette().color(QPalette::Disabled, QPalette::WindowText).name();
    const QString builtWith = i18nc("@info", "Built with Qt %1 and KDE Frameworks %2.", QString::fromLatin1(qVersion()), KCoreAddons::versionString());
    m_text = new QLabel(this);
    m_text->setObjectName(u"aboutText"_s);
    m_text->setText(
        u"<h2 style='margin:0'>%1 %2</h2><p>%3</p>"
        "<p><b>%4</b><br>Infodatek<br>%5</p>"
        "<p><b>%6</b><br>%7</p>"
        "<p><b>%8</b><br><a href='%9'>%9</a></p>"
        "<p style='color:%10'>%11</p>"_s.arg(about.displayName().toHtmlEscaped(),
                                             about.version().toHtmlEscaped(),
                                             about.shortDescription().toHtmlEscaped(),
                                             i18nc("@title who made the application", "Made by").toHtmlEscaped(),
                                             i18nc("@info", "with Claude (Anthropic)").toHtmlEscaped(),
                                             i18nc("@title", "License").toHtmlEscaped(),
                                             i18nc("@info", "Free software under the GNU General Public License, version 3 or later.").toHtmlEscaped(),
                                             i18nc("@title", "Website").toHtmlEscaped(),
                                             url,
                                             muted,
                                             builtWith.toHtmlEscaped()));
    m_text->setWordWrap(true);
    m_text->setOpenExternalLinks(true);
    m_text->setTextInteractionFlags(Qt::TextBrowserInteraction);
    m_text->setMinimumWidth(TextMinimumWidth);
    top->addWidget(m_text, 1);
    layout->addLayout(top);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    layout->addWidget(buttons);
}

QString AboutDialog::homepage()
{
    return u"https://github.com/rene-timmermans/SignalSquirrel"_s;
}

QLabel *AboutDialog::textLabel() const
{
    return m_text;
}
