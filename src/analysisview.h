// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "connectionanalysis.h"

#include <QWidget>

class QLabel;
class QVBoxLayout;
class ScoreCard;

// The Analysis page: an overall score for the current connection, the four
// partial scores and a list of remarks in plain language.
class AnalysisView : public QWidget
{
    Q_OBJECT
public:
    explicit AnalysisView(QWidget *parent = nullptr);

    void setResult(const ConnectionAnalysis::Result &result);
    const ConnectionAnalysis::Result &result() const;

    // Texts of the remarks as shown, for tests.
    QStringList remarkTexts() const;

Q_SIGNALS:
    // "How is this calculated?" was clicked.
    void explanationRequested();

private:
    ConnectionAnalysis::Result m_result;
    ScoreCard *m_card;
    QLabel *m_placeholder;
    QWidget *m_content;
    QVBoxLayout *m_remarks;
};
