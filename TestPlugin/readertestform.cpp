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

#include "readertestform.h"
#include "ui_readertestform.h"

#include <QStringBuilder>

ReaderTestForm::ReaderTestForm(WingHex::IWingPlugin *plg, QTextBrowser *br,
                               QWidget *parent)
    : WingHex::WingPluginWidget(plg, parent), ui(new Ui::ReaderTestForm),
      m_br(br) {
    ui->setupUi(this);
    connect(ui->btnReadInt8, &QPushButton::clicked, this,
            &ReaderTestForm::showInt8);
    connect(ui->btnReadInt16, &QPushButton::clicked, this,
            &ReaderTestForm::showInt16);
    connect(ui->btnReadInt32, &QPushButton::clicked, this,
            &ReaderTestForm::showInt32);
    connect(ui->btnReadInt64, &QPushButton::clicked, this,
            &ReaderTestForm::showInt64);
    connect(ui->btnReadFloat, &QPushButton::clicked, this,
            &ReaderTestForm::showFloat);
    connect(ui->btnReadDouble, &QPushButton::clicked, this,
            &ReaderTestForm::showDouble);
    connect(ui->btnReadString, &QPushButton::clicked, this,
            &ReaderTestForm::showString);
    connect(ui->btnReadByteArray, &QPushButton::clicked, this,
            &ReaderTestForm::readByteArray);
    connect(ui->btnStatus, &QPushButton::clicked, this,
            &ReaderTestForm::showStatus);
    ui->sbOffset->setRange(0, INT_MAX);
}

ReaderTestForm::~ReaderTestForm() { delete ui; }

void ReaderTestForm::showInt8() {
    auto v = readInt8(ui->sbOffset->value());
    m_br->append(QStringLiteral("[ReadInt8] ") + QString::number(v));
}

void ReaderTestForm::showInt16() {
    auto v = readInt16(ui->sbOffset->value());
    m_br->append(QStringLiteral("[ReadInt16] ") + QString::number(v));
}

void ReaderTestForm::showInt32() {
    auto v = readInt32(ui->sbOffset->value());
    m_br->append(QStringLiteral("[ReadInt32] ") + QString::number(v));
}

void ReaderTestForm::showInt64() {
    auto v = readInt64(ui->sbOffset->value());
    m_br->append(QStringLiteral("[ReadInt64] ") + QString::number(v));
}

void ReaderTestForm::showFloat() {
    auto v = readFloat(ui->sbOffset->value());
    m_br->append(QStringLiteral("[ReadFloat] ") + QString::number(v));
}

void ReaderTestForm::showDouble() {
    auto v = readDouble(ui->sbOffset->value());
    m_br->append(QStringLiteral("[ReadDouble] ") + QString::number(v));
}

void ReaderTestForm::showString() {
    auto v = readString(ui->sbOffset->value());
    m_br->append(QStringLiteral("[ReadString] ") + v);
}

void ReaderTestForm::readByteArray() {
    auto v = readBytes(ui->sbOffset->value(), ui->sbLen->value());
    m_br->append(QStringLiteral("[ReadByteArray] ") + v.toHex(' '));
}

void ReaderTestForm::showStatus() {
    static auto lf = QStringLiteral("\n");
    static auto strue = QStringLiteral("true");
    static auto sfalse = QStringLiteral("false");
    m_br->clear();
    m_br->append(
        QStringLiteral("[Status]") % lf %
        QStringLiteral("isCurrentDocEditing: ") %
        (isCurrentDocEditing() ? strue : sfalse) % lf %
        QStringLiteral("currentDocFile: ") % currentDocFileName() % lf %
        QStringLiteral("isReadOnly: ") % (isReadOnly() ? strue : sfalse) % lf %
        QStringLiteral("isKeepSize: ") % (isKeepSize() ? strue : sfalse) % lf %
        QStringLiteral("isLocked: ") % (isLocked() ? strue : sfalse) % lf %
        QStringLiteral("isModified: ") % (isModified() ? strue : sfalse) % lf %
        QStringLiteral("stringVisible: ") % (stringVisible() ? strue : sfalse) %
        lf % QStringLiteral("addressVisible: ") %
        (addressVisible() ? strue : sfalse) % lf %
        QStringLiteral("headerVisible: ") % (headerVisible() ? strue : sfalse) %
        lf % QStringLiteral("addressBase: ") % QStringLiteral("0x") %
        QString::number(addressBase(), 16).toUpper() % lf %
        QStringLiteral("documentLines: ") % QString::number(documentLines()) %
        lf % QStringLiteral("documentBytes: ") %
        QString::number(documentBytes()) % lf % QStringLiteral("currentPos: ") %
        getPrintableHexPosition(currentPos()) % lf %
        QStringLiteral("currentRow: ") % QString::number(currentRow()) % lf %
        QStringLiteral("currentColumn: ") % QString::number(currentColumn()) %
        lf % QStringLiteral("currentOffset: ") %
        QString::number(currentOffset()) % lf %
        QStringLiteral("selectedLength: ") % QString::number(selectedLength()));

    m_br->append(QStringLiteral("[Selection]"));
    auto total = selectionCount();
    m_br->append(QStringLiteral("selectionCount: ") % QString::number(total));
    for (decltype(total) i = 0; i < total; ++i) {
        m_br->append(QStringLiteral("{ ") % QString::number(i) %
                     QStringLiteral(" }"));
        m_br->append(QStringLiteral("selectionStart: ") %
                     getPrintableHexPosition(selectionStart(i)) % lf %
                     QStringLiteral("selectionEnd: ") %
                     getPrintableHexPosition(selectionEnd(i)) % lf %
                     QStringLiteral("selectionLength: ") %
                     QString::number(selectionLength(i)) % lf %
                     QStringLiteral("selectedBytes: ") %
                     (selectedBytes(i)).toHex(' '));
    }

    m_br->append(QStringLiteral("[Selections]"));
    m_br->append((selectionBytes()).join('\n').toHex(' '));
}

QString
ReaderTestForm::getPrintableHexPosition(const WingHex::HexPosition &pos) {
    return QStringLiteral("WingHex::HexPosition { line = ") %
           QString::number(pos.line) % QStringLiteral(", column = ") %
           QString::number(pos.column) % QStringLiteral(", lineWidth = ") %
           QString::number(pos.lineWidth) % QStringLiteral(", nibbleindex = ") %
           QString::number(pos.nibbleindex) % QStringLiteral(" }");
}
