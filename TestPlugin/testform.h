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

#ifndef TESTFORM_H
#define TESTFORM_H

#include "WingPlugin/wingpluginwidget.h"

namespace Ui {
class TestForm;
}

class TestForm : public WingHex::WingPluginWidget {
    Q_OBJECT

public:
    // copy from LogError
    enum Level : int {
        q1ERROR,
        q2WARN,
        q3INFO,
        q4DEBUG,
        q5TRACE,
        LEVEL_BEGIN = q1ERROR,
        LEVEL_LAST = q5TRACE,
        LEVEL_END = LEVEL_LAST + 1
    };
    Q_ENUM(Level)

public:
    explicit TestForm(WingHex::IWingPlugin *plg, QWidget *parent = nullptr);
    ~TestForm();

private slots:
    void sendLog();

    void sendToast();

    void showAboutQt();

    void showQuestion();

    void showWarning();

    void showCritical();

    void showAbout();

    void showMsgBox();

    void showText();

    void showMultiLineText();

    void showItem();

    void showInt();

    void showDouble();

    void showExistingDirectory();

    void showOpenFileName();

    void showOpenFileNames();

    void showSaveFileName();

    void showGetColor();

    void showStatusVisible();

    void showStatusInvisible();

private:
    void initLogCombo();

    void initStyleCombo();

    void initMsgBoxCheckedBtnCombo();

    void initMsgBoxBtnCombo();

    void initMsgBoxIconCombo();

    void initFileDialogOps();

private:
    QMessageBox::StandardButtons getMsgButtons() const;

    QFileDialog::Options getFileDialogOptions() const;

private:
    Ui::TestForm *ui;
};

#endif // TESTFORM_H
