// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QDialog>

class QLabel;

// About SignalSquirrel: the mascot next to version, description, makers,
// licence, website and the components it is built with. The same layout as
// the About windows of the sister applications.
class AboutDialog : public QDialog
{
    Q_OBJECT
public:
    explicit AboutDialog(QWidget *parent = nullptr);

    static QString homepage();
    QLabel *textLabel() const;

private:
    QLabel *m_text = nullptr;
};
