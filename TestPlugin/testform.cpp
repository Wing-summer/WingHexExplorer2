/*==============================================================================
** Copyright (C) 2024-2027 WingSummer
**
** Permission is hereby granted, free of charge, to any person obtaining a copy
** of this software and associated documentation files (the "Software"), to deal
** in the Software without restriction, including without limitation the rights
** to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
** copies of the Software, and to permit persons to whom the Software is
** furnished to do so.
**
** THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
** IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
** FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
** AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
** LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
** OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN
** THE SOFTWARE.
** =============================================================================
*/

#include "testform.h"
#include "ui_testform.h"

#include <QAbstractTableModel>
#include <QFileSystemModel>
#include <QMetaEnum>
#include <QScrollArea>
#include <QStandardItemModel>
#include <QStringListModel>

#include "WingPlugin/iwingpluginbase.h"

#include "ctltestform.h"
#include "readertestform.h"

TestForm::TestForm(WingHex::IWingPlugin *plg, QWidget *parent)
    : WingHex::WingPluginWidget(plg, parent), ui(new Ui::TestForm) {
    ui->setupUi(this);
    connect(ui->btnSendLog, &QPushButton::clicked, this, &TestForm::sendLog);
    connect(ui->btnSendToast, &QPushButton::clicked, this,
            &TestForm::sendToast);
    connect(ui->btnAboutQt, &QPushButton::clicked, this,
            &TestForm::showAboutQt);
    connect(ui->btnQuestion, &QPushButton::clicked, this,
            &TestForm::showQuestion);
    connect(ui->btnWarning, &QPushButton::clicked, this,
            &TestForm::showWarning);
    connect(ui->btnCritical, &QPushButton::clicked, this,
            &TestForm::showCritical);
    connect(ui->btnAbout, &QPushButton::clicked, this, &TestForm::showAbout);
    connect(ui->btnMsgBox, &QPushButton::clicked, this, &TestForm::showMsgBox);
    connect(ui->btnText, &QPushButton::clicked, this, &TestForm::showText);
    connect(ui->btnMultiLineText, &QPushButton::clicked, this,
            &TestForm::showMultiLineText);
    connect(ui->btnItem, &QPushButton::clicked, this, &TestForm::showItem);
    connect(ui->btnInt, &QPushButton::clicked, this, &TestForm::showInt);
    connect(ui->btnDouble, &QPushButton::clicked, this, &TestForm::showDouble);
    connect(ui->btnExistingDirectory, &QPushButton::clicked, this,
            &TestForm::showExistingDirectory);
    connect(ui->btnOpenFileName, &QPushButton::clicked, this,
            &TestForm::showOpenFileName);
    connect(ui->btnOpenFileNames, &QPushButton::clicked, this,
            &TestForm::showOpenFileNames);
    connect(ui->btnSaveFileName, &QPushButton::clicked, this,
            &TestForm::showSaveFileName);
    connect(ui->btnGetColor, &QPushButton::clicked, this,
            &TestForm::showGetColor);
    connect(ui->btnStatusVisible, &QPushButton::clicked, this,
            &TestForm::showStatusVisible);
    connect(ui->btnStatusInvisible, &QPushButton::clicked, this,
            &TestForm::showStatusInvisible);

    ui->saReader->widget()->layout()->addWidget(
        new ReaderTestForm(plg, ui->tbReaderLogger, this));
    ui->saCtl->widget()->layout()->addWidget(
        new CtlTestForm(plg, ui->tbCtlLogger, this));

    ui->spltReader->setSizes({300, 150});
    ui->spltCtl->setSizes({300, 150});

    initLogCombo();
    initStyleCombo();
    initMsgBoxBtnCombo();
    initMsgBoxCheckedBtnCombo();
    initMsgBoxIconCombo();
    initFileDialogOps();

    ui->lblauthor->setPixmap(appAuthorPixmap());
}

TestForm::~TestForm() { delete ui; }

void TestForm::initLogCombo() {
    auto e = QMetaEnum::fromType<Level>();
    for (int i = LEVEL_BEGIN; i < LEVEL_END; ++i) {
        ui->cbLogLevel->addItem(e.key(i));
    }
}

void TestForm::initStyleCombo() {
    auto style = this->style();
    auto e = QMetaEnum::fromType<QStyle::StandardPixmap>();
    for (int i = 0; i < QStyle::StandardPixmap::NStandardPixmap; ++i) {
        auto ee = QStyle::StandardPixmap(i);
        auto icon = style->standardIcon(ee);
        if (!icon.isNull()) {
            ui->cbToastIcon->addItem(icon, e.key(i), style->standardPixmap(ee));
        } else {
            qWarning("cbToastIcon: standardIcon(%s, %d) is null", e.key(i), i);
        }
    }
}

void TestForm::initMsgBoxCheckedBtnCombo() {
    // Qt declared that QMessageBox::StandardButton and
    // QDialogButtonBox::StandardButton shoud be kept in sync
    auto e = QMetaEnum::fromType<QDialogButtonBox::StandardButtons>();
    ui->cbMsgButtons->setNoneCheckedText(
        e.valueToKey(QDialogButtonBox::StandardButton::NoButton));
    ui->cbMsgButtons->setAllCheckedText(QStringLiteral("ALL_BUTTONS"));
    ui->cbMsgButtons->setUnknownlyCheckedText(
        QStringLiteral("UNKNOWN_BUTTONS"));
    for (int i = 0; i < e.keyCount(); ++i) {
        if (e.value(i) != QDialogButtonBox::StandardButton::NoButton) {
            ui->cbMsgButtons->addCheckItem(e.key(i), e.value(i), Qt::Unchecked);
        }
    }
}

void TestForm::initMsgBoxBtnCombo() {
    // Qt declared that QMessageBox::StandardButton and
    // QDialogButtonBox::StandardButton shoud be kept in sync
    auto e = QMetaEnum::fromType<QDialogButtonBox::StandardButtons>();
    for (int i = 0; i < e.keyCount(); ++i) {
        ui->cbMsgDefButton->addItem(e.key(i), e.value(i));
    }
}

void TestForm::initMsgBoxIconCombo() {
    auto e = QMetaEnum::fromType<QMessageBox::Icon>();
    for (int i = 0; i < e.keyCount(); ++i) {
        ui->cbMsgIcon->addItem(e.key(i), e.value(i));
    }
}

void TestForm::initFileDialogOps() {
    auto e = QMetaEnum::fromType<QFileDialog::Option>();
    ui->cbFileDialogOptions->setNoneCheckedText(QStringLiteral("NO_OPTION"));
    ui->cbFileDialogOptions->setAllCheckedText(QStringLiteral("ALL_OPTIONS"));
    ui->cbFileDialogOptions->setUnknownlyCheckedText(
        QStringLiteral("UNKNOWN_OPTIONS"));

    for (int i = 0; i < e.keyCount(); ++i) {
        ui->cbFileDialogOptions->addCheckItem(e.key(i), e.value(i),
                                              Qt::Unchecked);
    }
}

QMessageBox::StandardButtons TestForm::getMsgButtons() const {
    QMessageBox::StandardButtons buttons =
        QMessageBox::StandardButton::NoButton;
    for (int i = 0; i < ui->cbMsgButtons->count(); ++i) {
        if (ui->cbMsgButtons->itemData(i, Qt::CheckStateRole)
                .value<Qt::CheckState>() == Qt::Checked) {
            buttons.setFlag(QMessageBox::StandardButton(
                ui->cbMsgButtons->itemData(i, Qt::UserRole + 1).toInt()));
        }
    }
    return buttons;
}

QFileDialog::Options TestForm::getFileDialogOptions() const {
    QFileDialog::Options options;
    for (int i = 0; i < ui->cbFileDialogOptions->count(); ++i) {
        if (ui->cbFileDialogOptions->itemData(i, Qt::CheckStateRole)
                .value<Qt::CheckState>() == Qt::Checked) {
            options.setFlag(QFileDialog::Option(
                ui->cbMsgButtons->itemData(i, Qt::UserRole + 1).toInt()));
        }
    }
    return options;
}

void TestForm::sendLog() {
    auto txt = ui->leLogText->text();
    switch (Level(ui->cbLogLevel->currentIndex())) {
    case q1ERROR:
        logError(txt);
        break;
    case q2WARN:
        logWarn(txt);
        break;
    case q3INFO:
        logInfo(txt);
        break;
    case q4DEBUG:
        logDebug(txt);
        break;
    case q5TRACE:
        logTrace(txt);
        break;
    default:
        break;
    }
}

void TestForm::sendToast() {
    auto idx = ui->cbToastIcon->currentIndex();
    Q_ASSERT(idx >= 0);
    auto icon = ui->cbToastIcon->itemData(idx).value<QPixmap>();
    toast(icon, ui->leToastText->text());
}

void TestForm::showAboutQt() { msgAboutQt(this, ui->leAboutTitle->text()); }

void TestForm::showQuestion() {
    msgQuestion(
        this, ui->leMsgTitle->text(), ui->leMsgText->text(), getMsgButtons(),
        QMessageBox::StandardButton(ui->cbMsgDefButton->currentData().toInt()));
}

void TestForm::showWarning() {
    msgWarning(
        this, ui->leMsgTitle->text(), ui->leMsgText->text(), getMsgButtons(),
        QMessageBox::StandardButton(ui->cbMsgDefButton->currentData().toInt()));
}

void TestForm::showCritical() {
    msgCritical(
        this, ui->leMsgTitle->text(), ui->leMsgText->text(), getMsgButtons(),
        QMessageBox::StandardButton(ui->cbMsgDefButton->currentData().toInt()));
}

void TestForm::showAbout() {
    msgAbout(this, ui->leMsgTitle->text(), ui->leMsgText->text());
}

void TestForm::showMsgBox() {
    msgbox(
        this, ui->cbMsgIcon->currentData().value<QMessageBox::Icon>(),
        ui->leMsgTitle->text(), ui->leMsgText->text(), getMsgButtons(),
        QMessageBox::StandardButton(ui->cbMsgDefButton->currentData().toInt()));
}

void TestForm::showText() {
    bool ok = false;
    auto ret =
        dlgGetText(this, ui->leInputTitle->text(), ui->leInputLabel->text(),
                   QLineEdit::Normal, __FUNCTION__, &ok);
    ui->tbInputLogger->append(
        QStringLiteral("[getText] ( ") %
        (ok ? QStringLiteral("true") : QStringLiteral("false")) %
        QStringLiteral(" ) ") % ret);
}

void TestForm::showMultiLineText() {
    bool ok = false;
    auto ret = dlgGetMultiLineText(this, ui->leInputTitle->text(),
                                   ui->leInputLabel->text(), __FUNCTION__, &ok);
    ui->tbInputLogger->append(
        QStringLiteral("[getText] ( ") %
        (ok ? QStringLiteral("true") : QStringLiteral("false")) %
        QStringLiteral(" ) ") % ret);
}

void TestForm::showItem() {
    QStringList l;
    for (int i = 0; i < WingHex::SDKVERSION; ++i) {
        l.append(QStringLiteral("WingSummer WingHex2 - %1").arg(i));
    }
    bool ok = false;
    auto ret = dlgGetItem(this, ui->leInputTitle->text(),
                          ui->leInputLabel->text(), l, 0, true, &ok);
    ui->tbInputLogger->append(
        QStringLiteral("[getItem] ( ") %
        (ok ? QStringLiteral("true") : QStringLiteral("false")) %
        QStringLiteral(" ) ") % ret);
}

void TestForm::showInt() {
    bool ok = false;
    auto ret =
        dlgGetInt(this, ui->leInputTitle->text(), ui->leInputLabel->text(), 0,
                  0, WingHex::SDKVERSION, 1, &ok);
    ui->tbInputLogger->append(
        QStringLiteral("[getInt] ( ") %
        (ok ? QStringLiteral("true") : QStringLiteral("false")) %
        QStringLiteral(" ) ") % QString::number(ret));
}

void TestForm::showDouble() {
    bool ok = false;
    auto ret =
        dlgGetDouble(this, ui->leInputTitle->text(), ui->leInputLabel->text(),
                     QLineEdit::Normal, -double(WingHex::SDKVERSION), 0.0,
                     double(WingHex::SDKVERSION), &ok);
    ui->tbInputLogger->append(
        QStringLiteral("[getDouble] ( ") %
        (ok ? QStringLiteral("true") : QStringLiteral("false")) %
        QStringLiteral(" ) ") % QString::number(ret));
}

void TestForm::showExistingDirectory() {
    auto ret = dlgGetExistingDirectory(this, ui->leFileCaption->text(),
                                       qApp->applicationDirPath(),
                                       getFileDialogOptions());
    ui->tbFileLogger->append(QStringLiteral("[getExistingDirectory] ") % ret);
}

void TestForm::showOpenFileName() {
    auto ret = dlgGetOpenFileName(
        this, ui->leFileCaption->text(), qApp->applicationDirPath(),
        ui->leFileFilter->text(), nullptr, getFileDialogOptions());
    ui->tbFileLogger->append(QStringLiteral("[getOpenFileName] ") % ret);
}

void TestForm::showOpenFileNames() {
    auto ret = dlgGetOpenFileNames(
        this, ui->leFileCaption->text(), qApp->applicationDirPath(),
        ui->leFileFilter->text(), nullptr, getFileDialogOptions());
    ui->tbFileLogger->append(QStringLiteral("[getOpenFileName] ") %
                             ret.join(';'));
}

void TestForm::showSaveFileName() {
    auto ret = dlgGetSaveFileName(
        this, ui->leFileCaption->text(), qApp->applicationDirPath(),
        ui->leFileFilter->text(), nullptr, getFileDialogOptions());
    ui->tbFileLogger->append(QStringLiteral("[getSaveFileName] ") % ret);
}

void TestForm::showGetColor() {
    auto ret = dlgGetColor(ui->leColorCaption->text(), this);
    if (ret.isValid()) {
        ui->wColor->setStyleSheet(QStringLiteral("background-color:") +
                                  ret.name());
    } else {
        ui->wColor->setStyleSheet({});
    }
}

void TestForm::showStatusVisible() {
    if (ui->rbLockedFile->isChecked()) {
        Q_UNUSED(setLockedFile(true));
    } else if (ui->rbAddressVisible->isChecked()) {
        Q_UNUSED(setAddressVisible(true));
    } else if (ui->rbHeaderVisible->isChecked()) {
        Q_UNUSED(setHeaderVisible(true));
    } else if (ui->rbKeepSize->isChecked()) {
        Q_UNUSED(setKeepSize(true));
    } else if (ui->rbStringVisible->isChecked()) {
        Q_UNUSED(setStringVisible(true));
    }
}

void TestForm::showStatusInvisible() {
    if (ui->rbLockedFile->isChecked()) {
        Q_UNUSED(setLockedFile(false));
    } else if (ui->rbAddressVisible->isChecked()) {
        Q_UNUSED(setAddressVisible(false));
    } else if (ui->rbHeaderVisible->isChecked()) {
        Q_UNUSED(setHeaderVisible(false));
    } else if (ui->rbKeepSize->isChecked()) {
        Q_UNUSED(setKeepSize(false));
    } else if (ui->rbStringVisible->isChecked()) {
        Q_UNUSED(setStringVisible(false));
    }
}
