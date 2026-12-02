// SPDX-License-Identifier: GPL-3.0-or-later
#include "handbookwindow.h"
#include "language.h"

#include <KConfigGroup>
#include <KLocalizedString>
#include <KSharedConfig>

#include <QApplication>
#include <QDebug>
#include <QDesktopServices>
#include <QDialogButtonBox>
#include <QFile>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QTextBlock>
#include <QTextBrowser>
#include <QVBoxLayout>

#include <algorithm>

using namespace Qt::StringLiterals;

namespace
{
constexpr int MinimumSearchLength = 2;
constexpr int MaximumHighlights = 2000;

// Headings carry anchors starting with this prefix; they are the topics for
// Previous and Next. Other anchors (one per menu command) are only link targets.
const auto TopicPrefix = u"ch-"_s;

QString statusHint()
{
    return i18nc("@info:status", "Ctrl+F: search · F3: next match · Shift+F3: previous match");
}
} // namespace

HandbookWindow::HandbookWindow(QWidget *parent)
    : QWidget(parent, Qt::Window)
    , m_search(new QLineEdit(this))
    , m_contents(new QPushButton(QIcon::fromTheme(u"go-home"_s), i18nc("@action:button table of contents", "Contents"), this))
    , m_previous(new QPushButton(QIcon::fromTheme(u"go-previous"_s), i18nc("@action:button previous topic", "Previous"), this))
    , m_next(new QPushButton(QIcon::fromTheme(u"go-next"_s), i18nc("@action:button next topic", "Next"), this))
    , m_browser(new QTextBrowser(this))
    , m_status(new QLabel(statusHint(), this))
{
    setWindowTitle(i18nc("@title:window", "SignalSquirrel Handbook"));
    setWindowIcon(QApplication::windowIcon());
    setObjectName(u"handbookWindow"_s);

    m_search->setPlaceholderText(i18nc("@info:placeholder", "Search the handbook…"));
    m_search->setClearButtonEnabled(true);
    m_contents->setToolTip(i18nc("@info:tooltip", "Back to the table of contents"));
    m_previous->setToolTip(i18nc("@info:tooltip", "Previous topic"));
    m_next->setToolTip(i18nc("@info:tooltip", "Next topic"));

    auto *bar = new QHBoxLayout;
    bar->addWidget(m_search, 1);
    bar->addWidget(m_contents);
    bar->addWidget(m_previous);
    bar->addWidget(m_next);

    m_browser->setOpenLinks(false);
    m_status->setWordWrap(true);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Close, this);
    connect(buttons, &QDialogButtonBox::rejected, this, &QWidget::close);

    auto *layout = new QVBoxLayout(this);
    layout->addLayout(bar);
    layout->addWidget(m_browser, 1);
    layout->addWidget(m_status);
    layout->addWidget(buttons);

    connect(m_search, &QLineEdit::returnPressed, this, &HandbookWindow::findNext);
    connect(m_search, &QLineEdit::textChanged, this, &HandbookWindow::highlightAll);
    connect(m_contents, &QPushButton::clicked, this, [this] {
        showTopic(u"contents"_s);
    });
    connect(m_previous, &QPushButton::clicked, this, &HandbookWindow::previousTopic);
    connect(m_next, &QPushButton::clicked, this, &HandbookWindow::nextTopic);
    connect(m_browser, &QTextBrowser::anchorClicked, this, [this](const QUrl &url) {
        if (url.isRelative() && url.hasFragment()) {
            showTopic(url.fragment());
        } else if (url.scheme() == u"https"_s || url.scheme() == u"http"_s) {
            QDesktopServices::openUrl(url);
        }
    });
    connect(m_browser->verticalScrollBar(), &QScrollBar::valueChanged, this, &HandbookWindow::trackScroll);

    auto *focusSearch = new QShortcut(QKeySequence::Find, this);
    connect(focusSearch, &QShortcut::activated, this, [this] {
        m_search->setFocus();
        m_search->selectAll();
    });
    auto *next = new QShortcut(QKeySequence::FindNext, this);
    connect(next, &QShortcut::activated, this, &HandbookWindow::findNext);
    auto *previous = new QShortcut(QKeySequence::FindPrevious, this);
    connect(previous, &QShortcut::activated, this, &HandbookWindow::findPrevious);

    resize(900, 800);
    const KConfigGroup group = KSharedConfig::openConfig()->group(u"Handbook"_s);
    restoreGeometry(group.readEntry("Geometry", QByteArray()));

    load();
}

HandbookWindow::~HandbookWindow()
{
    KConfigGroup group = KSharedConfig::openConfig()->group(u"Handbook"_s);
    group.writeEntry("Geometry", saveGeometry());
}

QString HandbookWindow::resourcePath(const QString &language)
{
    return u":/handbook/handbook-%1.html"_s.arg(language);
}

void HandbookWindow::load()
{
    m_language = Language::handbookLanguage();
    QFile file(resourcePath(m_language));
    if (!file.open(QIODevice::ReadOnly)) {
        m_language = u"en"_s;
        file.setFileName(resourcePath(m_language));
        if (!file.open(QIODevice::ReadOnly)) {
            qWarning() << "handbook resource missing:" << file.fileName();
        }
    }
    m_jumping = true;
    m_browser->setHtml(QString::fromUtf8(file.readAll()));

    // Topic positions in reading order, for Previous and Next.
    QList<QPair<int, QString>> found;
    for (QTextBlock block = m_browser->document()->begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment fragment = it.fragment();
            if (!fragment.isValid()) {
                continue;
            }
            const QStringList names = fragment.charFormat().anchorNames();
            for (const QString &name : names) {
                if (name.startsWith(TopicPrefix)) {
                    found.append({block.position(), name});
                }
            }
        }
    }
    std::stable_sort(found.begin(), found.end(), [](const auto &a, const auto &b) {
        return a.first < b.first;
    });
    m_topics.clear();
    m_positions.clear();
    for (const auto &[position, name] : std::as_const(found)) {
        if (!m_topics.contains(name)) {
            m_topics << name;
            m_positions << position;
        }
    }
    m_jumping = false;
    m_index = -1;
    updateButtons();
}

void HandbookWindow::showTopic(const QString &anchor)
{
    m_jumping = true;
    m_browser->scrollToAnchor(anchor);
    m_jumping = false;
    m_index = int(m_topics.indexOf(anchor));
    if (m_index < 0 && anchor != u"contents"_s) {
        trackScroll();
    }
    updateButtons();
}

QString HandbookWindow::language() const
{
    return m_language;
}

QStringList HandbookWindow::topics() const
{
    return m_topics;
}

int HandbookWindow::currentTopic() const
{
    return m_index;
}

QTextBrowser *HandbookWindow::browser() const
{
    return m_browser;
}

QLineEdit *HandbookWindow::searchField() const
{
    return m_search;
}

QString HandbookWindow::statusText() const
{
    return m_status->text();
}

void HandbookWindow::previousTopic()
{
    if (m_index > 0) {
        showTopic(m_topics.at(m_index - 1));
    }
}

void HandbookWindow::nextTopic()
{
    if (m_index + 1 < m_topics.size()) {
        showTopic(m_topics.at(m_index + 1));
    }
}

void HandbookWindow::findNext()
{
    find(false);
}

void HandbookWindow::findPrevious()
{
    find(true);
}

void HandbookWindow::find(bool backwards)
{
    const QString term = m_search->text().trimmed();
    if (term.isEmpty()) {
        m_search->setFocus();
        return;
    }
    const QTextDocument::FindFlags flags = backwards ? QTextDocument::FindBackward : QTextDocument::FindFlags();
    bool found = m_browser->find(term, flags);
    if (!found) {
        // Wrap around to the other end of the manual.
        m_browser->moveCursor(backwards ? QTextCursor::End : QTextCursor::Start);
        found = m_browser->find(term, flags);
    }
    const int count = int(m_browser->extraSelections().size());
    if (!found) {
        m_status->setText(i18nc("@info:status", "Not found: %1", term));
    } else if (count > 1) {
        m_status->setText(i18ncp("@info:status", "Found: %2 (%1 match)", "Found: %2 (%1 matches)", count, term));
    } else {
        m_status->setText(i18nc("@info:status", "Found: %1", term));
    }
}

void HandbookWindow::highlightAll()
{
    const QString term = m_search->text().trimmed();
    QList<QTextEdit::ExtraSelection> selections;
    if (term.size() >= MinimumSearchLength) {
        QTextCharFormat format;
        QColor color = palette().color(QPalette::Highlight);
        color.setAlpha(90);
        format.setBackground(color);
        QTextDocument *doc = m_browser->document();
        QTextCursor cursor = doc->find(term, 0);
        while (!cursor.isNull() && selections.size() < MaximumHighlights) {
            QTextEdit::ExtraSelection selection;
            selection.cursor = cursor;
            selection.format = format;
            selections << selection;
            cursor = doc->find(term, cursor);
        }
    }
    m_browser->setExtraSelections(selections);
    if (term.isEmpty()) {
        m_status->setText(statusHint());
    }
}

void HandbookWindow::trackScroll()
{
    if (m_jumping) {
        return;
    }
    const int position = m_browser->cursorForPosition(QPoint(0, 0)).position();
    m_index = int(std::upper_bound(m_positions.cbegin(), m_positions.cend(), position) - m_positions.cbegin()) - 1;
    const QScrollBar *bar = m_browser->verticalScrollBar();
    if (bar->maximum() > 0 && bar->value() >= bar->maximum()) {
        m_index = int(m_topics.size()) - 1;
    }
    updateButtons();
}

void HandbookWindow::updateButtons()
{
    m_previous->setEnabled(m_index > 0);
    m_next->setEnabled(m_index + 1 < m_topics.size());
}
