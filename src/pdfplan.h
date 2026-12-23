// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QImage>
#include <QString>

#include <memory>

namespace Poppler
{
class Document;
}

// A PDF file with one floor plan per page.
class PdfPlan
{
public:
    // Longest side of a rendered plan. Sharp enough for the room names on a
    // large sheet, and always below Survey::MaxFloorPlanPixels.
    static constexpr int MaxSide = 5000;

    PdfPlan();
    ~PdfPlan();
    PdfPlan(const PdfPlan &) = delete;
    PdfPlan &operator=(const PdfPlan &) = delete;

    // Looks at the content, so a PDF with another extension is recognised too.
    static bool isPdf(const QString &path);

    bool load(const QString &path, QString *error);
    int pageCount() const;
    // Page names such as "Ground floor" when the file has them, else empty.
    QString pageLabel(int page) const;
    // The page on white, at 200 dpi or less so that it fits in maxSide. Small
    // pages are enlarged. A null image when the page cannot be drawn.
    QImage render(int page, int maxSide = MaxSide) const;

private:
    std::unique_ptr<Poppler::Document> m_document;
};
