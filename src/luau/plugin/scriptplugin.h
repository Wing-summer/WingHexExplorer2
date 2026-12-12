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

#ifndef SCRIPTPLUGIN_H
#define SCRIPTPLUGIN_H

#include "WingPlugin/iwingdevice.h"
#include "WingPlugin/iwingplugin.h"

#include "scriptpluginruntime.h"

class ScriptPlugin final : public WingHex::IWingPlugin {
    Q_OBJECT
    Q_INTERFACES(WingHex::IWingPlugin)
public:
    explicit ScriptPlugin(std::shared_ptr<ScriptPluginPackage> package);

public:
    inline ScriptPluginRuntime *runtime() const { return m_runtime.get(); }

public:
    ScriptPluginResult prepare(LuauDebugger *debugger = nullptr);
    virtual void
    onRegisterScriptService(WingScriptBind::ScopeBuilder scope) override;
    virtual bool init(const std::unique_ptr<QSettings> &settings) override;
    virtual void unload(std::unique_ptr<QSettings> &settings) override;
    virtual const QString pluginName() const override;
    virtual const QString pluginComment() const override;
    virtual QIcon pluginIcon() const override;
    virtual QString retranslate(const QString &text) override;
    virtual void onRegisterHostService(HostServiceRegistrar &services) override;
    virtual void eventReady() override;
    virtual bool eventClosing() override;
    virtual void eventSelectionChanged(const QByteArrayList &selections,
                                       bool preview) override;
    virtual void
    eventCursorPositionChanged(const WingHex::HexPosition &position) override;
    virtual void eventPluginFile(PluginFileEvent event, FileType type,
                                 const QUrl &url, int handle,
                                 const QUrl &oldUrl) override;
    virtual void
    onPaintHexEditorView(QPainter *painter, QWidget *widget,
                         WingHex::HexEditorContext *context) override;

private:
    void collectUi(HostServiceRegistrar &services, const luabridge::LuaRef &ui);
    WingHex::WingRibbonToolBoxInfo
    ribbonTool(const luabridge::LuaRef &description);
    WingHex::WingDockWidgetInfo
    dockWidget(const luabridge::LuaRef &description);

    std::shared_ptr<ScriptPluginRuntime> m_runtime;
    QString m_name, m_comment;
    QIcon m_icon;
};

class ScriptDevicePlugin final : public WingHex::IWingDevice {
    Q_OBJECT
    Q_INTERFACES(WingHex::IWingDevice)
public:
    explicit ScriptDevicePlugin(std::shared_ptr<ScriptPluginPackage> package);

public:
    inline ScriptPluginRuntime *runtime() const { return m_runtime.get(); }

public:
    ScriptPluginResult prepare(LuauDebugger *debugger = nullptr);
    virtual void
    onRegisterScriptService(WingScriptBind::ScopeBuilder scope) override;
    virtual bool init(const std::unique_ptr<QSettings> &settings) override;
    virtual void unload(std::unique_ptr<QSettings> &settings) override;
    virtual const QString pluginName() const override;
    virtual const QString pluginComment() const override;
    virtual QIcon pluginIcon() const override;
    virtual QString retranslate(const QString &text) override;
    virtual QString supportedFileExtDisplayName() const override;
    virtual QIcon supportedFileIcon() const override;
    virtual QString onOpenFileBegin() override;
    virtual WingHex::WingIODevice *onOpenFile(const QString &path) override;
    virtual bool onCloseFile(WingHex::WingIODevice *device) override;

private:
    std::shared_ptr<ScriptPluginRuntime> m_runtime;
    QString m_name, m_comment;
    QIcon m_icon;
    QString m_deviceName;
    QIcon m_deviceIcon;
};

ScriptPluginRuntime *scriptPluginRuntime(const QObject *object);

#endif // SCRIPTPLUGIN_H
