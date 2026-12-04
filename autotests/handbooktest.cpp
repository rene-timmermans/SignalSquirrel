// SPDX-License-Identifier: GPL-3.0-or-later
// The handbook covers every command, in every language, and its window works:
// table of contents, Previous/Next and search.
#include "handbookwindow.h"
#include "mainwindow.h"

#include <KAboutData>
#include <KActionCollection>

#include <QFile>
#include <QLineEdit>
#include <QRegularExpression>
#include <QSet>
#include <QStandardPaths>
#include <QTest>
#include <QTextBrowser>

using namespace Qt::StringLiterals;

namespace
{
const QStringList Languages{u"en"_s, u"nl"_s};

QString read(const QString &language)
{
    QFile file(HandbookWindow::resourcePath(language));
    if (!file.open(QIODevice::ReadOnly)) {
        return {};
    }
    return QString::fromUtf8(file.readAll());
}

QSet<QString> matches(const QString &text, const QString &pattern)
{
    QSet<QString> out;
    static QHash<QString, QRegularExpression> cache;
    auto it = cache.find(pattern);
    if (it == cache.end()) {
        it = cache.insert(pattern, QRegularExpression(pattern));
    }
    for (auto m = it->globalMatch(text); m.hasNext();) {
        out.insert(m.next().captured(1));
    }
    return out;
}

QSet<QString> anchors(const QString &text)
{
    return matches(text, u"<a name=\"([^\"]+)\""_s);
}

QSet<QString> links(const QString &text)
{
    return matches(text, u"<a href=\"#([^\"]+)\""_s);
}
} // namespace

class HandbookTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        // MainWindow and HandbookWindow save their geometry: keep that out of
        // the developer's own configuration.
        QStandardPaths::setTestModeEnabled(true);
        KAboutData about(u"signalsquirrel"_s, u"SignalSquirrel"_s, u"0"_s);
        KAboutData::setApplicationData(about);
    }

    void everyLanguageHasTheSameTopics()
    {
        const QSet<QString> english = anchors(read(u"en"_s));
        QVERIFY(english.size() > 40);
        for (const QString &language : Languages) {
            const QString text = read(language);
            QVERIFY2(!text.isEmpty(), qPrintable(language));
            QCOMPARE(anchors(text), english);
        }
    }

    void linksPointToExistingAnchors()
    {
        for (const QString &language : Languages) {
            const QString text = read(language);
            const QSet<QString> missing = links(text) - anchors(text);
            QVERIFY2(missing.isEmpty(), qPrintable(language + u": "_s + QStringList(missing.cbegin(), missing.cend()).join(u", "_s)));
        }
    }

    // Every visible command of the main window has its own entry, so a new
    // command cannot ship without an explanation.
    void everyCommandIsDescribed()
    {
        MainWindow window;
        QStringList commands;
        const auto actions = window.actionCollection()->actions();
        for (const QAction *action : actions) {
            if (action->isVisible() && !action->objectName().isEmpty()) {
                commands << action->objectName();
            }
        }
        QVERIFY(commands.size() > 25);
        for (const QString &language : Languages) {
            const QSet<QString> documented = anchors(read(language));
            QStringList missing;
            for (const QString &name : std::as_const(commands)) {
                if (!documented.contains(u"action-"_s + name)) {
                    missing << name;
                }
            }
            QVERIFY2(missing.isEmpty(), qPrintable(language + u" misses: "_s + missing.join(u", "_s)));
        }
    }

    void navigation()
    {
        HandbookWindow window;
        window.show();
        const QStringList topics = window.topics();
        QVERIFY(topics.size() >= 20);
        QVERIFY(topics.contains(u"ch-intro"_s));
        QVERIFY(topics.contains(u"ch-trouble"_s));
        QCOMPARE(topics.indexOf(u"ch-intro"_s), 0);

        // From the start, Next walks through every topic in order.
        QCOMPARE(window.currentTopic(), -1);
        for (int i = 0; i < topics.size(); ++i) {
            window.nextTopic();
            QCOMPARE(window.currentTopic(), i);
        }
        window.nextTopic();
        QCOMPARE(window.currentTopic(), int(topics.size()) - 1);
        window.previousTopic();
        QCOMPARE(window.currentTopic(), int(topics.size()) - 2);

        window.showTopic(u"ch-channels"_s);
        QCOMPARE(window.topics().at(window.currentTopic()), u"ch-channels"_s);
    }

    void search()
    {
        HandbookWindow window;
        window.show();
        window.searchField()->setText(u"802.11r"_s);
        QVERIFY(window.browser()->extraSelections().size() > 5);
        window.findNext();
        QVERIFY(window.browser()->textCursor().hasSelection());
        QCOMPARE(window.browser()->textCursor().selectedText(), u"802.11r"_s);
        const int first = window.browser()->textCursor().position();
        window.findNext();
        QVERIFY(window.browser()->textCursor().position() > first);
        window.findPrevious();
        QCOMPARE(window.browser()->textCursor().position(), first);
        QVERIFY(window.statusText().contains(u"802.11r"_s));

        window.searchField()->setText(u"no such words anywhere"_s);
        QCOMPARE(window.browser()->extraSelections().size(), 0);
        window.findNext();
        QVERIFY(window.statusText().contains(u"no such words anywhere"_s));
    }
};

QTEST_MAIN(HandbookTest)
#include "handbooktest.moc"
