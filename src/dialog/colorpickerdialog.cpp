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

#include "colorpickerdialog.h"
#include "ui_colorpickerdialog.h"

#include <QDialogButtonBox>
#include <QLineEdit>
#include <QPushButton>
#include <QScopedValueRollback>

#include "class/settings/thememanager.h"
#include "framelessdialogbase.h"
#include "utilities.h"

ColorPickerDialog::ColorPickerDialog(QWidget *parent)
    : QWidget(parent), ui(new Ui::ColorPickerDialog) {
    ui->setupUi(this);
    for (auto *slider :
         {ui->hueSlider, ui->saturationSlider, ui->brightnessSlider}) {
        connect(slider, &QColorPickerSlider::valueChanged, this,
                qOverload<>(&ColorPickerDialog::updateColor));
    }
    connect(ui->leColor, &QLineEdit::editingFinished, this,
            &ColorPickerDialog::applyColorText);
    connect(ui->buttonBox->button(QDialogButtonBox::Reset),
            &QPushButton::clicked, this, &ColorPickerDialog::resetColor);
    setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::ColorPalette));

    ui->hueSlider->setGradientStops({{0.0 / 360.0, Qt::red},
                                     {60.0 / 360.0, Qt::yellow},
                                     {120.0 / 360.0, Qt::green},
                                     {180.0 / 360.0, Qt::cyan},
                                     {240.0 / 360.0, Qt::blue},
                                     {300.0 / 360.0, Qt::magenta},
                                     {359.0 / 360.0, Qt::red}});

    m_oldColor.setHsv(180, 255, 255);
    updateColor(m_oldColor);
}

ColorPickerDialog::~ColorPickerDialog() { delete ui; }

QColor ColorPickerDialog::getColor(const QColor &initial, QWidget *parent,
                                   const QString &title,
                                   QColorDialog::ColorDialogOptions options) {
    ColorPickerDialog picker(parent);
    if (!title.isEmpty()) {
        picker.setWindowTitle(title);
    }
    picker.setOptions(options);
    picker.m_oldColor = initial.isValid() ? initial : QColor(Qt::white);
    if (!picker.m_showAlpha) {
        picker.m_oldColor.setAlpha(255);
    }
    picker.updateColor(picker.m_oldColor);
    return picker.exec() == FramelessDialogBase::Accepted ? picker.color()
                                                          : QColor();
}

void ColorPickerDialog::updateColor() {
    if (!m_updatingColor) {
        updateColor(QColor::fromHsv(ui->hueSlider->value(),
                                    ui->saturationSlider->value(),
                                    ui->brightnessSlider->value(),
                                    m_showAlpha ? m_color.alpha() : 255));
    }
}

void ColorPickerDialog::updateHueSlider() {
    ui->saturationSlider->setGradientStops(
        {{0.0 / 255.0, QColor::fromHsv(ui->hueSlider->value(), 0, 255)},
         {255.0 / 255.0, QColor::fromHsv(ui->hueSlider->value(), 255, 255)}});
    ui->brightnessSlider->setGradientStops(
        {{0.0 / 255.0, QColor::fromHsv(ui->hueSlider->value(), 255, 0)},
         {255.0 / 255.0, QColor::fromHsv(ui->hueSlider->value(), 255, 255)}});
}

void ColorPickerDialog::updateColor(const QColor &color) {
    {
        const QScopedValueRollback updating(m_updatingColor, true);
        m_color = color;
        if (color.hsvHue() >= 0) {
            ui->hueSlider->setValue(color.hsvHue());
        }
        ui->saturationSlider->setValue(color.hsvSaturation());
        ui->brightnessSlider->setValue(color.value());
        updateHueSlider();
        const auto name =
            color.name(m_showAlpha ? QColor::HexArgb : QColor::HexRgb);
        ui->leColor->setText(name);
        ui->wcolor->setStyleSheet(QStringLiteral("background-color: ") + name);
    }
    Q_EMIT sigOnColorChanged();
}

QColor ColorPickerDialog::color() const { return m_color; }

void ColorPickerDialog::setColor(const QColor &newColor) {
    if (m_color == newColor) {
        return;
    }
    m_oldColor = newColor;
    updateColor(newColor);
}

int ColorPickerDialog::exec() {
    auto *parent = parentWidget();
    FramelessDialogBase dialog(parent);
    dialog.buildUpContent(this);
    Utilities::moveToCenter(&dialog);
    bindButtons(&dialog);
    const auto result = dialog.exec();
    setParent(parent);
    return result;
}

void ColorPickerDialog::setOptions(QColorDialog::ColorDialogOptions options) {
    ui->buttonBox->setHidden(options.testFlag(QColorDialog::NoButtons));
    const bool showAlpha = options.testFlag(QColorDialog::ShowAlphaChannel);
    if (m_showAlpha != showAlpha) {
        m_showAlpha = showAlpha;
        updateColor(m_color);
    }
}

void ColorPickerDialog::bindButtons(QDialog *window) {
    Q_ASSERT(window);
    connect(ui->buttonBox, &QDialogButtonBox::accepted, window,
            &QDialog::accept);
    connect(ui->buttonBox, &QDialogButtonBox::rejected, window,
            &QDialog::reject);
    connect(ui->leColor, &QLineEdit::returnPressed, window, [this, window] {
        if (ui->buttonBox->isHidden()) {
            applyColorText();
            window->accept();
        }
    });
}

void ColorPickerDialog::applyColorText() {
    QColor color(ui->leColor->text());
    if (color.isValid()) {
        updateColor(color);
    }
}

void ColorPickerDialog::resetColor() { updateColor(m_oldColor); }
