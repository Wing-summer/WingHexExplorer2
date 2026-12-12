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

#ifndef SCRIPTPLUGINADAPTERS_H
#define SCRIPTPLUGINADAPTERS_H

#include <memory>
#include <optional>

#include <QEnableSharedFromThis>
#include <QIcon>
#include <QList>

#include "WingPlugin/iwingdevice.h"
#include "WingPlugin/settingpage.h"
#include "WingPlugin/wingeditorviewwidget.h"

#include "scriptpluginruntime.h"

class ScriptPluginValue final {
public:
    static std::optional<QString> decodeString(const luabridge::LuaRef &value);

    static QIcon iconValue(ScriptPluginRuntime &runtime,
                           const luabridge::LuaRef &result);

    static bool boolean(ScriptPluginRuntime &runtime,
                        const luabridge::LuaRef &result, bool fallback = false);

    static QWidget *widget(ScriptPluginRuntime &runtime,
                           const luabridge::LuaRef &value);

    static QString stringField(ScriptPluginRuntime &runtime,
                               const luabridge::LuaRef &object,
                               const char *name);
};

class ScriptSettingPage final : public WingHex::SettingPage {
    Q_OBJECT

public:
    explicit ScriptSettingPage(std::shared_ptr<ScriptPluginRuntime> runtime,
                               luabridge::LuaRef description);

public:
    virtual QString name() const override;

    virtual QString id() const override;

    virtual QIcon categoryIcon() const override;

    virtual bool showInRibbon() const override;

    virtual void restore() override;

    virtual void discard() override;

    virtual bool containUnsavedChanges() const override;

    virtual void highlightUnsavedChange() override;

private:
    std::shared_ptr<ScriptPluginRuntime> m_runtime;
    luabridge::LuaRef m_description;
    QString m_id, m_name;
    QIcon m_icon;
    bool m_showInRibbon = false;
};

class ScriptViewCreator final
    : public WingHex::WingEditorViewWidget::Creator,
      public QEnableSharedFromThis<ScriptViewCreator> {
public:
    ScriptViewCreator(std::shared_ptr<ScriptPluginRuntime> runtime,
                      luabridge::LuaRef description);

public:
    virtual QIcon icon() const override;

    virtual QString name() const override;

    virtual QString id() const override;

    virtual WingHex::WingEditorViewWidget *
    create(QWidget *parent) const override;

private:
    friend class ScriptView;

    WingHex::WingEditorViewWidget *
    createView(QWidget *parent,
               const QList<luabridge::LuaRef> &arguments) const;

    std::shared_ptr<ScriptPluginRuntime> m_runtime;
    luabridge::LuaRef m_description;
    QString m_id, m_name;
    QIcon m_icon;
};

class ScriptView final : public WingHex::WingEditorViewWidget {
    Q_OBJECT

public:
    explicit ScriptView(QSharedPointer<const ScriptViewCreator> creator,
                        std::shared_ptr<ScriptPluginRuntime> runtime,
                        luabridge::LuaRef object, QWidget *parent);
    virtual WingHex::WingEditorViewWidget *clone() override;

    virtual void toggled(bool visible) override;

    virtual void loadState(const QByteArray &state) override;

    virtual QByteArray saveState() override;

    virtual bool hasUnsavedState() override;

    virtual void setSaved() override;

    virtual bool onClosing() override;

    virtual void onWorkSpaceNotify(bool workspace) override;

private:
    QSharedPointer<const ScriptViewCreator> m_creator;
    std::shared_ptr<ScriptPluginRuntime> m_runtime;
    luabridge::LuaRef m_object;
};

class ScriptDevice final : public WingHex::WingIODevice {
    Q_OBJECT
public:
    explicit ScriptDevice(std::shared_ptr<ScriptPluginRuntime> runtime,
                          luabridge::LuaRef object);

public:
    luabridge::LuaRef object() const;

    bool belongsTo(const std::shared_ptr<ScriptPluginRuntime> &runtime) const;

    bool closeDevice();

    virtual bool isSequential() const override;

    virtual bool keepSize() const override;

    virtual bool defaultIsKeepSize() const override;

    virtual bool defaultIsLocked() const override;

    virtual bool defaultIsOverwrite() const override;

    virtual qint64 size() const override;

    virtual bool seek(qint64 position) override;

protected:
    virtual qint64 readData(char *destination, qint64 maximum) override;

    virtual qint64 writeData(const char *source, qint64 length) override;

private:
    luabridge::LuaRef
    call(const char *name,
         const QList<luabridge::LuaRef> &arguments = {}) const;

private:
    std::shared_ptr<ScriptPluginRuntime> m_runtime;
    QHash<QByteArray, luabridge::LuaRef> m_methods;
    luabridge::LuaRef m_object;
    bool m_sequential = false;
};

#endif // SCRIPTPLUGINADAPTERS_H
