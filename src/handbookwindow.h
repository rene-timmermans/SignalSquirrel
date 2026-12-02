// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QStringList>
#include <QWidget>

class QLabel;
class QLineEdit;
class QPushButton;
class QTextBrowser;

// The user manual in its own window, so it can stay open next to the work.
// A search field highlights every match, F3 and Shift+F3 step through them,
// and Contents, Previous and Next move between topics.
class HandbookWindow : public QWidget
{
    Q_OBJECT
public:
    explicit HandbookWindow(QWidget *parent = nullptr);
    ~HandbookWindow() override;

    // Resource path of the manual for a language ("en", "nl").
    static QString resourcePath(const QString &language);

    void showTopic(const QString &anchor);
    QString language() const;
    QStringList topics() const;
    int currentTopic() const;
    QTextBrowser *browser() const;
    QLineEdit *searchField() const;
    QString statusText() const;

public Q_SLOTS:
    void findNext();
    void findPrevious();
    void previousTopic();
    void nextTopic();

private:
    void load();
    void find(bool backwards);
    void highlightAll();
    void trackScroll();
    void updateButtons();

    QLineEdit *m_search;
    QPushButton *m_contents;
    QPushButton *m_previous;
    QPushButton *m_next;
    QTextBrowser *m_browser;
    QLabel *m_status;
    QString m_language;
    QStringList m_topics;
    QList<int> m_positions;
    int m_index = -1;
    bool m_jumping = false;
};
