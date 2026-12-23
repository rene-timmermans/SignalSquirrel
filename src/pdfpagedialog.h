// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDialog>

class PdfPlan;
class QListWidget;

// Asks which page of a PDF file is the floor plan, with a preview of each.
class PdfPageDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PdfPageDialog(const PdfPlan &pdf, QWidget *parent = nullptr);

    int page() const;

private:
    void renderNextPreview();

    const PdfPlan &m_pdf;
    QListWidget *m_pages;
    int m_nextPreview = 0;
};
