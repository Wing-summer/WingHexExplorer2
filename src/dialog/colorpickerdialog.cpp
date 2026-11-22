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

#include <QPushButton>
#include <QScopedValueRollback>

#include "class/settings/thememanager.h"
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
    connect(ui->buttonBox, &QDialogButtonBox::clicked, this,
            &ColorPickerDialog::handleButtonClick);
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

void ColorPickerDialog::updateColor() {
    if (!m_updatingColor) {
        updateColor(QColor::fromHsv(ui->hueSlider->value(),
                                    ui->saturationSlider->value(),
                                    ui->brightnessSlider->value()));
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
        const auto name = color.name();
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
    m_dialog = &dialog;
    const auto result = dialog.exec();
    m_dialog = nullptr;
    setParent(parent);
    return result;
}

void ColorPickerDialog::applyColorText() {
    QColor color(ui->leColor->text());
    if (color.isValid()) {
        updateColor(color);
    }
}

void ColorPickerDialog::handleButtonClick(QAbstractButton *button) {
    if (button == ui->buttonBox->button(QDialogButtonBox::Ok)) {
        m_dialog->done(1);
    } else if (button == ui->buttonBox->button(QDialogButtonBox::Cancel)) {
        m_dialog->done(0);
    } else if (button == ui->buttonBox->button(QDialogButtonBox::Reset)) {
        updateColor(m_oldColor);
    } else {
        Q_ASSERT(false);
    }
}
