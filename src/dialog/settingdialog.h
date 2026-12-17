/*==============================================================================
** Copyright (C) 2024-2027 WingSummer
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

#ifndef SETTINGDIALOG_H
#define SETTINGDIALOG_H

#include <QAbstractButton>
#include <QAnyStringView>
#include <QDialog>
#include <QPixmap>

#include "WingPlugin/settingpage.h"

namespace Ui {
class SettingDialog;
}

class SettingDialog : public QDialog {
    Q_OBJECT

public:
    explicit SettingDialog(const QIcon &icon, const QString &title,
                           QWidget *parent = nullptr);
    virtual ~SettingDialog();

public:
    void addPage(WingHex::SettingPage *page,
                 WingHex::SettingPage *before = nullptr);
    QStringList pageIds() const;
    static QString pageId(const WingHex::SettingPage *page);
    static void showRestartNotice(QWidget *parent, const QPixmap &icon);

public:
    void build();
    void showConfig(int index = -1);
    void showConfig(WingHex::SettingPage *page);
    void showConfig(QAnyStringView id);

public slots:
    QByteArray saveLayout();
    void restoreLayout(const QByteArray &layout);

    void reject() override;

signals:
    void sigOnClosing();

private:
    void removePage(WingHex::SettingPage *page);
    void onPageRestartRequired();
    void toastTakeEffectReboot(WingHex::SettingPage *page);

private:
    void installPage(WingHex::SettingPage *page, qsizetype row);

private:
    Ui::SettingDialog *ui;

    bool m_built = false;
    QList<WingHex::SettingPage *> m_pages;
};

#endif // SETTINGDIALOG_H
