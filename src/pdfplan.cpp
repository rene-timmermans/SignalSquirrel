// SPDX-License-Identifier: GPL-3.0-or-later
#include "pdfplan.h"

#include <KLocalizedString>

#include <QFile>

#include <poppler-qt6.h>

#include <algorithm>
#include <cmath>

PdfPlan::PdfPlan() = default;
PdfPlan::~PdfPlan() = default;

bool PdfPlan::isPdf(const QString &path)
{
    QFile file(path);
    // Readers accept some bytes before the header.
    return file.open(QIODevice::ReadOnly) && file.read(1024).contains("%PDF-");
}

bool PdfPlan::load(const QString &path, QString *error)
{
    m_document.reset();
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        *error = file.errorString();
        return false;
    }
    auto document = Poppler::Document::loadFromData(file.readAll());
    if (!document) {
        *error = i18n("The PDF file is damaged.");
        return false;
    }
    if (document->isLocked()) {
        *error = i18n("The PDF file is protected with a password. Save a copy without a password and load that one.");
        return false;
    }
    if (document->numPages() < 1) {
        *error = i18n("The PDF file has no pages.");
        return false;
    }
    document->setRenderHint(Poppler::Document::Antialiasing);
    document->setRenderHint(Poppler::Document::TextAntialiasing);
    m_document = std::move(document);
    return true;
}

int PdfPlan::pageCount() const
{
    return m_document ? m_document->numPages() : 0;
}

QString PdfPlan::pageLabel(int page) const
{
    const auto source = m_document ? m_document->page(page) : nullptr;
    return source ? source->label() : QString();
}

QImage PdfPlan::render(int page, int maxSide) const
{
    const auto source = m_document ? m_document->page(page) : nullptr;
    if (!source) {
        return {};
    }
    const QSizeF points = source->pageSizeF(); // 72 per inch
    const double longest = std::max(points.width(), points.height());
    if (!std::isfinite(longest) || longest <= 0 || points.width() <= 0 || points.height() <= 0) {
        return {};
    }
    // Drawings on a small page still need room for the measurement points.
    constexpr double PreferredDpi = 200;
    constexpr double MinSide = 2000;
    const double wanted = std::clamp(longest / 72 * PreferredDpi, std::min<double>(MinSide, maxSide), double(maxSide));
    const double dpi = wanted / longest * 72;
    return source->renderToImage(dpi, dpi);
}
