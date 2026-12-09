// SPDX-License-Identifier: GPL-3.0-or-later
#include "analysisview.h"

#include <KColorScheme>
#include <KLocalizedString>

#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QScrollArea>
#include <QStyle>
#include <QVBoxLayout>

using namespace Qt::StringLiterals;

namespace
{
QColor scoreColor(int score, const QPalette &palette)
{
    const KColorScheme scheme(palette.currentColorGroup(), KColorScheme::View);
    if (score < 0) {
        return scheme.foreground(KColorScheme::InactiveText).color();
    }
    if (score >= 70) {
        return scheme.foreground(KColorScheme::PositiveText).color();
    }
    if (score >= 50) {
        return scheme.foreground(KColorScheme::NeutralText).color();
    }
    return scheme.foreground(KColorScheme::NegativeText).color();
}
} // namespace

// Ring with the overall score and a bar per partial score.
class ScoreCard : public QWidget
{
public:
    explicit ScoreCard(QWidget *parent)
        : QWidget(parent)
    {
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        setAccessibleName(i18nc("@info:accessible", "Connection score"));
    }

    void setResult(const ConnectionAnalysis::Result &result)
    {
        m_result = result;
        const auto text = [](int v) {
            return v < 0 ? i18nc("@info score not available", "not known") : QString::number(v);
        };
        setToolTip(i18n("Overall %1 of 100: signal %2, speed %3, channel %4, security %5.",
                        text(result.overall),
                        text(result.signal),
                        text(result.speed),
                        text(result.channel),
                        text(result.security)));
        setAccessibleDescription(toolTip());
        update();
    }

    QSize sizeHint() const override
    {
        return {560, ringSize() + 2 * margin()};
    }
    QSize minimumSizeHint() const override
    {
        return {360, ringSize() + 2 * margin()};
    }

protected:
    void paintEvent(QPaintEvent *) override
    {
        QPainter p(this);
        p.setRenderHint(QPainter::Antialiasing);
        const QPalette pal = palette();
        const KColorScheme scheme(pal.currentColorGroup(), KColorScheme::View);
        const QColor track = scheme.background(KColorScheme::AlternateBackground).color().darker(115);

        // Card background, like a Kirigami card.
        p.setPen(QPen(scheme.foreground(KColorScheme::InactiveText).color().lighter(100), 0.5));
        QColor cardBackground = scheme.background(KColorScheme::NormalBackground).color();
        p.setBrush(cardBackground);
        p.drawRoundedRect(QRectF(rect()).adjusted(0.5, 0.5, -0.5, -0.5), 8, 8);

        // Ring
        const int ring = ringSize();
        const QRectF ringRect(margin() + 8, margin(), ring, ring);
        const qreal thickness = ring / 11.0;
        const QRectF arcRect = ringRect.adjusted(thickness / 2, thickness / 2, -thickness / 2, -thickness / 2);
        p.setPen(QPen(track, thickness, Qt::SolidLine, Qt::FlatCap));
        p.setBrush(Qt::NoBrush);
        p.drawEllipse(arcRect);
        if (m_result.overall > 0) {
            p.setPen(QPen(scoreColor(m_result.overall, pal), thickness, Qt::SolidLine, Qt::RoundCap));
            p.drawArc(arcRect, 90 * 16, -m_result.overall * 360 * 16 / 100);
        }
        QFont big = font();
        big.setPixelSize(int(ring * 0.3));
        big.setWeight(QFont::DemiBold);
        p.setFont(big);
        p.setPen(pal.color(QPalette::Text));
        const QString value = m_result.overall < 0 ? u"–"_s : QString::number(m_result.overall);
        const QRectF valueRect = ringRect.adjusted(0, 0, 0, -ring * 0.12);
        p.drawText(valueRect, Qt::AlignCenter, value);
        QFont small = font();
        p.setFont(small);
        p.setPen(scheme.foreground(KColorScheme::InactiveText).color());
        p.drawText(ringRect.adjusted(0, ring * 0.38, 0, 0), Qt::AlignCenter, i18nc("@label out of a hundred", "/100"));

        // Bars
        const struct {
            const char *icon = nullptr;
            QString label;
            int value = -1;
        } rows[] = {
            {"network-wireless-signal-good", i18nc("@label score", "Signal"), m_result.signal},
            {"speedometer", i18nc("@label score", "Speed"), m_result.speed},
            {"office-chart-area", i18nc("@label score", "Channel"), m_result.channel},
            {"object-locked", i18nc("@label score", "Security"), m_result.security},
        };
        const int left = int(ringRect.right()) + 32;
        const int right = width() - margin() - 8;
        const QFontMetrics fm(font());
        int labelWidth = 0;
        for (const auto &row : rows) {
            labelWidth = std::max(labelWidth, fm.horizontalAdvance(row.label));
        }
        const int iconSize = style()->pixelMetric(QStyle::PM_SmallIconSize);
        const int valueWidth = fm.horizontalAdvance(u"100"_s) + 8;
        const int rowHeight = ring / 4;
        for (int i = 0; i < 4; ++i) {
            const auto &row = rows[i];
            const int y = margin() + i * rowHeight;
            const int cy = y + rowHeight / 2;
            QIcon::fromTheme(QString::fromLatin1(row.icon)).paint(&p, QRect(left, cy - iconSize / 2, iconSize, iconSize));
            p.setPen(pal.color(QPalette::Text));
            p.setFont(font());
            const int labelLeft = left + iconSize + 8;
            p.drawText(QRect(labelLeft, y, labelWidth, rowHeight), Qt::AlignVCenter | Qt::AlignLeft, row.label);

            const int barLeft = labelLeft + labelWidth + 12;
            const int barRight = right - valueWidth;
            const qreal barHeight = std::max(6.0, rowHeight / 6.0);
            const QRectF bar(barLeft, cy - barHeight / 2, std::max(0, barRight - barLeft), barHeight);
            p.setPen(Qt::NoPen);
            p.setBrush(track);
            p.drawRoundedRect(bar, barHeight / 2, barHeight / 2);
            if (row.value > 0) {
                p.setBrush(scoreColor(row.value, pal));
                p.drawRoundedRect(QRectF(bar.left(), bar.top(), bar.width() * row.value / 100.0, bar.height()), barHeight / 2, barHeight / 2);
            }
            p.setPen(scoreColor(row.value, pal));
            QFont bold = font();
            bold.setWeight(QFont::DemiBold);
            p.setFont(bold);
            p.drawText(QRect(barRight, y, valueWidth, rowHeight), Qt::AlignVCenter | Qt::AlignRight, row.value < 0 ? u"–"_s : QString::number(row.value));
        }
    }

private:
    int ringSize() const
    {
        return std::max(150, fontMetrics().height() * 9);
    }
    int margin() const
    {
        return 16;
    }

    ConnectionAnalysis::Result m_result;
};

AnalysisView::AnalysisView(QWidget *parent)
    : QWidget(parent)
{
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);

    m_placeholder = new QLabel(i18n("Not connected. Connect to a Wi-Fi network to see an analysis of the connection."), this);
    m_placeholder->setAlignment(Qt::AlignCenter);
    m_placeholder->setWordWrap(true);
    QFont placeholderFont = m_placeholder->font();
    placeholderFont.setPointSizeF(placeholderFont.pointSizeF() * 1.2);
    m_placeholder->setFont(placeholderFont);
    m_placeholder->setForegroundRole(QPalette::PlaceholderText);
    outer->addWidget(m_placeholder);

    auto *scroll = new QScrollArea(this);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    m_content = scroll;
    outer->addWidget(scroll);

    auto *page = new QWidget(scroll);
    auto *layout = new QVBoxLayout(page);
    layout->setContentsMargins(24, 24, 24, 24);
    layout->setSpacing(12);

    auto *cardRow = new QHBoxLayout;
    m_card = new ScoreCard(page);
    m_card->setMaximumWidth(720);
    cardRow->addWidget(m_card, 1);
    cardRow->addStretch(0);
    layout->addLayout(cardRow);

    auto *header = new QHBoxLayout;
    auto *icon = new QLabel(page);
    icon->setPixmap(QIcon::fromTheme(u"network-wireless"_s).pixmap(style()->pixelMetric(QStyle::PM_SmallIconSize)));
    header->addWidget(icon);
    auto *title = new QLabel(i18nc("@title", "Analysis of the current connection"), page);
    QFont titleFont = title->font();
    titleFont.setPointSizeF(titleFont.pointSizeF() * 1.25);
    titleFont.setWeight(QFont::DemiBold);
    title->setFont(titleFont);
    header->addWidget(title);
    header->addStretch(1);
    auto *how = new QLabel(u"<a href=\"#\">%1</a>"_s.arg(i18n("How is this calculated?")), page);
    connect(how, &QLabel::linkActivated, this, &AnalysisView::explanationRequested);
    header->addWidget(how);
    layout->addSpacing(8);
    layout->addLayout(header);

    m_remarks = new QVBoxLayout;
    m_remarks->setSpacing(8);
    layout->addLayout(m_remarks);
    layout->addStretch(1);
    scroll->setWidget(page);

    setResult({});
}

void AnalysisView::setResult(const ConnectionAnalysis::Result &result)
{
    m_result = result;
    m_placeholder->setVisible(!result.connected);
    m_content->setVisible(result.connected);
    m_card->setResult(result);

    // The link is polled twice a second: reuse the rows, so the page does not
    // flicker and a selection survives as long as its text does not change.
    const int iconSize = style()->pixelMetric(QStyle::PM_SmallIconSize);
    while (m_remarks->count() > result.remarks.size()) {
        QLayoutItem *item = m_remarks->takeAt(m_remarks->count() - 1);
        if (QLayout *row = item->layout()) {
            while (QLayoutItem *child = row->takeAt(0)) {
                delete child->widget();
                delete child;
            }
        }
        delete item;
    }
    for (int i = 0; i < result.remarks.size(); ++i) {
        const auto &remark = result.remarks.at(i);
        if (i >= m_remarks->count()) {
            auto *row = new QHBoxLayout;
            row->setSpacing(10);
            auto *icon = new QLabel;
            icon->setContentsMargins(0, 2, 0, 0);
            row->addWidget(icon, 0, Qt::AlignTop);
            auto *text = new QLabel;
            text->setTextFormat(Qt::RichText);
            text->setWordWrap(true);
            text->setTextInteractionFlags(Qt::TextSelectableByMouse);
            row->addWidget(text, 1);
            m_remarks->addLayout(row);
        }
        QLayout *row = m_remarks->itemAt(i)->layout();
        auto *icon = static_cast<QLabel *>(row->itemAt(0)->widget());
        auto *text = static_cast<QLabel *>(row->itemAt(1)->widget());
        const char *name = remark.level == ConnectionAnalysis::Remark::Good ? "data-success"
            : remark.level == ConnectionAnalysis::Remark::Attention         ? "data-warning"
                                                                            : "data-information";
        if (icon->property("iconName").toString() != QLatin1String(name)) {
            icon->setPixmap(QIcon::fromTheme(QString::fromLatin1(name)).pixmap(iconSize));
            icon->setProperty("iconName", QString::fromLatin1(name));
        }
        if (text->text() != remark.text) {
            text->setText(remark.text);
        }
    }
}

const ConnectionAnalysis::Result &AnalysisView::result() const
{
    return m_result;
}

QStringList AnalysisView::remarkTexts() const
{
    QStringList texts;
    for (const auto &remark : m_result.remarks) {
        texts << remark.text;
    }
    return texts;
}
