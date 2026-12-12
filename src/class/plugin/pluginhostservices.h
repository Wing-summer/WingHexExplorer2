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

#ifndef PLUGINHOSTSERVICES_H
#define PLUGINHOSTSERVICES_H

#include <array>

#include <QList>
#include <QMenu>
#include <QSharedPointer>
#include <QString>

#include "WingPlugin/iwingplugin.h"
#include "WingPlugin/settingpage.h"
#include "WingPlugin/wingeditorviewwidget.h"
#include "WingPlugin/wingplugin_global.h"

// The host installs these contributions only after registration succeeds.
class PluginHostServices final
    : public WingHex::IWingPlugin::HostServiceRegistrar {
public:
    using Event = WingHex::IWingPlugin::RegisteredEvent;
    static constexpr std::array SupportedEvents{
        Event::SelectionChanged,  Event::CursorPositionChanged,
        Event::FileOpened,        Event::FileSaved,
        Event::FileSwitched,      Event::AppReady,
        Event::AppClosing,        Event::FileClosed,
        Event::PluginFileOpened,  Event::PluginFileClosed,
        Event::HexEditorViewPaint};

    struct EditorViewRegistration {
        QString id;
        QString name;
        QSharedPointer<WingHex::WingEditorViewWidget::Creator> creator;
    };

    struct NumberTableItem {
        QString displayName;
        NumberTableFormatter formatter;
    };

public:
    explicit PluginHostServices(bool uiAvailable);

    virtual bool uiAvailable() const override;
    Q_REQUIRED_RESULT virtual bool
    subscribe(WingHex::IWingPlugin::RegisteredEvents mask) override;
    Q_REQUIRED_RESULT virtual bool
    addRibbonToolBox(const WingHex::WingRibbonToolBoxInfo &toolBox) override;
    Q_REQUIRED_RESULT virtual bool
    addDockWidget(const WingHex::WingDockWidgetInfo &dock) override;
    Q_REQUIRED_RESULT virtual bool setHexContextMenu(QMenu *menu) override;
    Q_REQUIRED_RESULT virtual bool
    addSettingPage(WingHex::SettingPage *page) override;
    Q_REQUIRED_RESULT virtual bool
    addNumberTableItem(const QString &displayName,
                       const NumberTableFormatter &formatter) override;
    Q_REQUIRED_RESULT virtual bool addEditorViewWidget(
        const QSharedPointer<WingHex::WingEditorViewWidget::Creator> &creator)
        override;

public:
    WingHex::IWingPlugin::RegisteredEvents events;
    QList<WingHex::WingRibbonToolBoxInfo> ribbonTools;
    QList<WingHex::WingDockWidgetInfo> dockWidgets;
    QMenu *hexContextMenu = nullptr;
    QList<WingHex::SettingPage *> settingPages;
    QList<NumberTableItem> numberTableItems;
    QList<EditorViewRegistration> editorViewWidgets;

private:
    const bool m_uiAvailable;
};

#endif // PLUGINHOSTSERVICES_H
