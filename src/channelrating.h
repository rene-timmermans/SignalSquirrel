// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "channelplan.h"

#include <QTreeWidget>

// The ranked channels as a table: a star rating, the channel (block), the
// number of access points that overlap it and the interference on it.
class ChannelRatingView : public QTreeWidget
{
    Q_OBJECT
public:
    enum Column {
        RatingColumn,
        ChannelColumn,
        CountColumn,
        InterferenceColumn
    };
    // Item data roles of the rating column.
    static constexpr int StarsRole = Qt::UserRole;
    static constexpr int RecommendedRole = Qt::UserRole + 1;

    explicit ChannelRatingView(QWidget *parent = nullptr);

    // ranked as returned by ChannelPlan::rank(); shown in channel order.
    void setCandidates(const QList<ChannelPlan::Candidate> &ranked, Band band, int widthMhz);

    QSize sizeHint() const override;

private:
    int m_columnsWidth = 0;
};
