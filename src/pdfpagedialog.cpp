// SPDX-License-Identifier: GPL-3.0-or-later
#include "pdfpagedialog.h"
#include "pdfplan.h"

#include <KLocalizedString>

#include <QDialogButtonBox>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

namespace
{
constexpr int PreviewSide = 200;

// Every preview has the same size, so the grid stays put while they appear.
QIcon preview(const QImage &page)
{
    QPixmap pixmap(PreviewSide, PreviewSide);
    pixmap.fill(Qt::transparent);
    if (!page.isNull()) {
        QPainter painter(&pixmap);
        QRect frame(QPoint(), page.size());
        frame.moveCenter(pixmap.rect().center());
        painter.drawImage(frame.topLeft(), page);
        painter.setPen(Qt::gray);
        painter.drawRect(frame.intersected(pixmap.rect()).adjusted(0, 0, -1, -1));
    }
    return QIcon(pixmap);
}
}

PdfPageDialog::PdfPageDialog(const PdfPlan &pdf, QWidget *parent)
    : QDialog(parent)
    , m_pdf(pdf)
    , m_pages(new QListWidget(this))
{
    setWindowTitle(i18nc("@title:window", "Choose a Page"));
    m_pages->setObjectName(QStringLiteral("pdfPages"));
    m_pages->setViewMode(QListView::IconMode);
    m_pages->setMovement(QListView::Static);
    m_pages->setResizeMode(QListView::Adjust);
    m_pages->setIconSize(QSize(PreviewSide, PreviewSide));
    m_pages->setUniformItemSizes(true);
    m_pages->setSpacing(8);
    const QIcon empty = preview({});
    for (int page = 0; page < pdf.pageCount(); ++page) {
        const QString number = QString::number(page + 1);
        const QString label = pdf.pageLabel(page).simplified().left(40);
        auto *item = new QListWidgetItem(empty, label.isEmpty() || label == number ? i18n("Page %1", number) : i18n("Page %1: %2", number, label), m_pages);
        item->setTextAlignment(Qt::AlignHCenter);
    }
    m_pages->setCurrentRow(0);

    auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_pages, &QListWidget::itemDoubleClicked, this, &QDialog::accept);
    connect(m_pages, &QListWidget::currentRowChanged, this, [buttons](int row) {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(row >= 0);
    });

    auto *layout = new QVBoxLayout(this);
    layout->addWidget(new QLabel(i18n("This PDF file has more than one page. Which one is the floor plan?"), this));
    layout->addWidget(m_pages);
    layout->addWidget(buttons);
    resize(740, 560);

    // One page per round of the event loop: a large file opens right away and
    // a page can be chosen before all previews are there.
    auto *timer = new QTimer(this);
    connect(timer, &QTimer::timeout, this, [this, timer] {
        renderNextPreview();
        if (m_nextPreview >= m_pages->count()) {
            timer->stop();
        }
    });
    timer->start(0);
}

int PdfPageDialog::page() const
{
    return m_pages->currentRow();
}

void PdfPageDialog::renderNextPreview()
{
    m_pages->item(m_nextPreview)->setIcon(preview(m_pdf.render(m_nextPreview, PreviewSide)));
    ++m_nextPreview;
}
