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

#ifndef QEDITCONFIG_H
#define QEDITCONFIG_H

#include <QIcon>
#include <QString>
#include <QWidget>

#include "WingPlugin/settingpage.h"

#include "wingcodeedit.h"

namespace Ui {
class QEditConfig;
}

class QEditConfig : public WingHex::SettingPage {
    Q_OBJECT

public:
    static constexpr QLatin1StringView EditorPageId{"Scripting.Editor"};
    static constexpr QLatin1StringView ConsolePageId{"Scripting.Console"};

    static QString editorPageTitle();

    explicit QEditConfig(bool isConsole, QWidget *parent = nullptr);
    virtual ~QEditConfig();

public:
    virtual QIcon categoryIcon() const override;
    virtual QString name() const override;
    virtual QString id() const override;

    virtual void restore() override;

private:
    void reload();
    void loadThemes();
    void loadIndentations();
    void updatePreviewTheme();
    void setPreviewFont(const QFont &font);

private:
    Ui::QEditConfig *ui;

    WingCodeEdit *m_edit;
    bool m_isConsole;

    QIcon m_icon;
};

#endif // QEDITCONFIG_H
