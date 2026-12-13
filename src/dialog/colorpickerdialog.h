/*==============================================================================
** Copyright (C) 2026-2029 WingSummer
**
** This program is free software: you can redistribute it and/or modify it under
** the terms of the GNU Affero General Public License as published by the Free
** Software Foundation, version 3.
**
** This program is distributed in the hope that it will be useful, but WITHOUT
** ANY WARRANTY; without even the implied warranty of MERCHANTABILITY or FITNESS
** FOR A PARTICULAR PURPOSE. See the GNU Affero General Public License for more
** details.
**
** You should have received a copy of the GNU Affero General Public License
** along with this program. If not, see <https://www.gnu.org/licenses/>.
** =============================================================================
*/

#ifndef COLORPICKERDIALOG_H
#define COLORPICKERDIALOG_H

#include <QColor>
#include <QColorDialog>
#include <QDialog>
#include <QString>
#include <QWidget>

namespace Ui {
class ColorPickerDialog;
}

class ColorPickerDialog : public QWidget {
    Q_OBJECT
    Q_PROPERTY(
        QColor color READ color WRITE setColor NOTIFY sigOnColorChanged FINAL)

public:
    explicit ColorPickerDialog(QWidget *parent = nullptr);
    virtual ~ColorPickerDialog() override;

    static QColor getColor(const QColor &initial = Qt::white,
                           QWidget *parent = nullptr, const QString &title = {},
                           QColorDialog::ColorDialogOptions options = {});

    QColor color() const;
    void setColor(const QColor &newColor);

public slots:
    int exec();

signals:
    void sigOnColorChanged();

private slots:

    void applyColorText();

    void resetColor();

private:
    void bindButtons(QDialog *window);
    void setOptions(QColorDialog::ColorDialogOptions options);
    void updateColor();
    void updateHueSlider();
    void updateColor(const QColor &color);

private:
    Ui::ColorPickerDialog *ui;

    QColor m_color;
    QColor m_oldColor;
    bool m_showAlpha = false;
    bool m_updatingColor = false;
};

#endif // COLORPICKERDIALOG_H
