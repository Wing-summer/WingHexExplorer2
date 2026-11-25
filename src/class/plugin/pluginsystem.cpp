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

#include "pluginsystem.h"

#include <algorithm>
#include <climits>
#include <limits>
#include <utility>

#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QMenu>
#include <QMessageBox>
#include <QStringListModel>
#include <QTemporaryDir>
#include <QTimer>
#include <private/qmetaobject_p.h>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include "Qt-Advanced-Docking-System/src/DockAreaWidget.h"

#include "class/application/applicationmode.h"
#include "class/application/logger.h"
#include "class/file/fileaccesscheck.h"
#include "class/file/workspacemanager.h"
#include "class/settings/languagemanager.h"
#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "control/toast.h"
#include "define.h"
#include "dialog/colorpickerdialog.h"
#include "dialog/common/wingfiledialog.h"
#include "dialog/common/winginputdialog.h"
#include "dialog/common/wingmessagebox.h"
#include "dialog/framelessdialogbase.h"
#include "dialog/mainwindow.h"
#include "generated_bindings.hpp"
#include "luau/luauutil.h"
#include "luau/plugin/scriptplugin.h"
#include "luau/runtime/scriptdocumentregistry.h"
#include "luau/runtime/scriptmachine.h"
#include "luau/runtime/scriptserviceapi.h"
#include "pluginloader.h"

namespace {
template <class Interface>
QList<Interface *> pluginInterfaces(const QList<IWingPluginBase *> &loaded) {
    QList<Interface *> result;
    for (auto *plugin : loaded) {
        if (auto *interface = qobject_cast<Interface *>(plugin)) {
            result.append(interface);
        }
    }
    return result;
}
} // namespace

struct PluginSystem::DevelopmentPluginSession {
    QTemporaryDir settings;
    QPointer<IWingPluginBase> plugin;
    bool stopRequested = false;
    bool discardDeviceDocuments = false;
};

int PluginSystem::DocumentHandlePool::acquire() {
    if (!m_releasedIds.isEmpty()) {
        return m_releasedIds.dequeue();
    }
    if (m_nextId == std::numeric_limits<int>::max()) {
        return -1;
    }
    return m_nextId++;
}

void PluginSystem::DocumentHandlePool::release(int handle) {
    if (handle >= 0) {
        Q_ASSERT(handle < m_nextId);
        m_releasedIds.enqueue(handle);
    }
}

PluginSystem::PluginFileContext::PluginFileContext(
    QSharedPointer<DocumentHandlePool> pool)
    : fid(pool->acquire()), m_handlePool(std::move(pool)) {}

PluginSystem::PluginFileContext::~PluginFileContext() {
    m_handlePool->release(fid);
}

QVector<QSharedPointer<PluginSystem::PluginFileContext>>::const_iterator
PluginSystem::PluginFile::findHandle(int handle) const {
    return std::find_if(
        contexts.cbegin(), contexts.cend(),
        [handle](const auto &context) { return context->fid == handle; });
}

PluginSystem::PluginSystem() : QObject() {
    auto mobj = PluginSystem::metaObject();
    auto total = mobj->methodCount();

    // all public slots
    for (int i = mobj->methodOffset(); i < total; ++i) {
        auto m = mobj->method(i);
        if (m.methodType() == QMetaMethod::Slot &&
            m.access() == QMetaMethod::Public) {
            auto total = m.parameterCount();
            if (total < 1 || m.parameterMetaType(0) !=
                                 QMetaType::fromType<const QObject *>()) {
                continue;
            }

#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
            WingHex::FunctionSig msig;
            msig.fnName = m.nameView();
            msig.types.fill(0);
            msig.typesCount = total - 1;
            Q_ASSERT(msig.types.size() >= msig.typesCount);

            for (int i = 1; i < total; ++i) {
                auto mt = m.parameterType(i);
                msig.types[i - 1] = mt;
            }
#else
            WingHex::FunctionSig msig;
            msig.fnName = m.name();
            msig.types.reserve(total - 1);

            for (int i = 1; i < total; ++i) {
                auto mt = m.parameterType(i);
                msig.types.append(mt);
            }
#endif
            m_api._fnTable.insert(msig, m);
        }
    }

    m_api._fnCaller = this;

#ifdef Q_OS_WIN
    SetDefaultDllDirectories(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS |
                             LOAD_LIBRARY_SEARCH_USER_DIRS);
#endif
}

PluginSystem::~PluginSystem() = default;

// =========================================================================

void PluginSystem::toast(const QObject *sender, const QPixmap &icon,
                         const QString &message) {
    if (ApplicationMode::headless()) {
        return;
    }
    if (!checkThreadAff()) {
        return;
    }

    if (message.isEmpty()) {
        return;
    }

    QWidget *parent = m_win;
    if (!parent) {
        parent = QApplication::activeWindow();
    }
    Toast::toast(parent, icon, message);
}

void PluginSystem::logTrace(const QObject *sender, const QString &message) {
    Logger::trace(packLogMessage(sender->metaObject()->className(), message));
}

void PluginSystem::logDebug(const QObject *sender, const QString &message) {
    Logger::debug(packLogMessage(sender->metaObject()->className(), message));
}

void PluginSystem::logInfo(const QObject *sender, const QString &message) {
    Logger::info(packLogMessage(sender->metaObject()->className(), message));
}

void PluginSystem::logError(const QObject *sender, const QString &message) {
    Logger::critical(
        packLogMessage(sender->metaObject()->className(), message));
}

bool PluginSystem::raiseDockWidget(const QObject *sender, QWidget *w) {
    if (ApplicationMode::headless()) {
        return {};
    }

    if (!checkThreadAff()) {
        return false;
    }

    if (m_raisedw.contains(w)) {
        m_raisedw.value(w)->raise();
        return true;
    }
    return false;
}

QDialog *PluginSystem::createDialog(const QObject *sender, QWidget *content) {
    if (ApplicationMode::headless()) {
        return {};
    }

    if (!checkThreadAff()) {
        return nullptr;
    }

    if (content) {
        auto d = new FramelessDialogBase;
        d->buildUpContent(content);
        d->setWindowTitle(content->windowTitle());
        d->setWindowIcon(content->windowIcon());
        return d;
    } else {
        return nullptr;
    }
}

QMainWindow *PluginSystem::createMainWindow(const QObject *sender,
                                            QWidget *content) {
    if (ApplicationMode::headless()) {
        return {};
    }

    if (!checkThreadAff()) {
        return nullptr;
    }

    if (content) {
        auto d = new FramelessMainWindow;
        d->buildUpContent(content);
        d->setWindowTitle(content->windowTitle());
        d->setWindowIcon(content->windowIcon());
        return d;
    } else {
        return nullptr;
    }
}

void PluginSystem::msgAboutQt(const QObject *sender, QWidget *parent,
                              const QString &title) {
    if (ApplicationMode::headless()) {
        return;
    }

    if (checkThreadAff()) {
        WingMessageBox::aboutQt(parent, title);
    }
}

QMessageBox::StandardButton
PluginSystem::msgInformation(const QObject *sender, QWidget *parent,
                             const QString &title, const QString &text,
                             QMessageBox::StandardButtons buttons,
                             QMessageBox::StandardButton defaultButton) {
    if (ApplicationMode::headless()) {
        return QMessageBox::NoButton;
    }

    if (checkThreadAff()) {
        return WingMessageBox::information(parent, title, text, buttons,
                                           defaultButton);
    }
    return QMessageBox::StandardButton::NoButton;
}

QMessageBox::StandardButton
PluginSystem::msgQuestion(const QObject *sender, QWidget *parent,
                          const QString &title, const QString &text,
                          QMessageBox::StandardButtons buttons,
                          QMessageBox::StandardButton defaultButton) {
    if (ApplicationMode::headless()) {
        return QMessageBox::NoButton;
    }

    if (checkThreadAff()) {
        return WingMessageBox::question(parent, title, text, buttons,
                                        defaultButton);
    }
    return QMessageBox::StandardButton::NoButton;
}

QMessageBox::StandardButton
PluginSystem::msgWarning(const QObject *sender, QWidget *parent,
                         const QString &title, const QString &text,
                         QMessageBox::StandardButtons buttons,
                         QMessageBox::StandardButton defaultButton) {
    if (ApplicationMode::headless()) {
        return QMessageBox::NoButton;
    }

    if (checkThreadAff()) {
        return WingMessageBox::warning(parent, title, text, buttons,
                                       defaultButton);
    }
    return QMessageBox::StandardButton::NoButton;
}

QMessageBox::StandardButton
PluginSystem::msgCritical(const QObject *sender, QWidget *parent,
                          const QString &title, const QString &text,
                          QMessageBox::StandardButtons buttons,
                          QMessageBox::StandardButton defaultButton) {
    if (ApplicationMode::headless()) {
        return QMessageBox::NoButton;
    }

    if (checkThreadAff()) {
        return WingMessageBox::critical(parent, title, text, buttons,
                                        defaultButton);
    }
    return QMessageBox::StandardButton::NoButton;
}

void PluginSystem::msgAbout(const QObject *sender, QWidget *parent,
                            const QString &title, const QString &text) {
    if (ApplicationMode::headless()) {
        return;
    }

    if (checkThreadAff()) {
        WingMessageBox::about(parent, title, text);
    }
}

QMessageBox::StandardButton
PluginSystem::msgbox(const QObject *sender, QWidget *parent,
                     QMessageBox::Icon icon, const QString &title,
                     const QString &text, QMessageBox::StandardButtons buttons,
                     QMessageBox::StandardButton defaultButton) {
    if (ApplicationMode::headless()) {
        return QMessageBox::NoButton;
    }

    if (checkThreadAff()) {
        return WingMessageBox::msgbox(parent, icon, title, text, buttons,
                                      defaultButton);
    }
    return QMessageBox::StandardButton::NoButton;
}

QString PluginSystem::dlgGetText(const QObject *sender, QWidget *parent,
                                 const QString &title, const QString &label,
                                 QLineEdit::EchoMode echo, const QString &text,
                                 bool *ok,
                                 Qt::InputMethodHints inputMethodHints) {
    if (ApplicationMode::headless()) {
        if (ok) {
            *ok = false;
        }
        return {};
    }

    if (checkThreadAff()) {
        return WingInputDialog::getText(parent, title, label, echo, text, ok,
                                        inputMethodHints);
    }
    return {};
}

QString
PluginSystem::dlgGetMultiLineText(const QObject *sender, QWidget *parent,
                                  const QString &title, const QString &label,
                                  const QString &text, bool *ok,
                                  Qt::InputMethodHints inputMethodHints) {
    if (ApplicationMode::headless()) {
        if (ok) {
            *ok = false;
        }
        return {};
    }

    if (checkThreadAff()) {
        return WingInputDialog::getMultiLineText(parent, title, label, text, ok,
                                                 inputMethodHints);
    }
    return {};
}

QString PluginSystem::dlgGetItem(const QObject *sender, QWidget *parent,
                                 const QString &title, const QString &label,
                                 const QStringList &items, int current,
                                 bool editable, bool *ok,
                                 Qt::InputMethodHints inputMethodHints) {
    if (ApplicationMode::headless()) {
        if (ok) {
            *ok = false;
        }
        return {};
    }

    if (checkThreadAff()) {
        return WingInputDialog::getItem(parent, title, label, items, current,
                                        editable, ok, inputMethodHints);
    }
    return {};
}

int PluginSystem::dlgGetInt(const QObject *sender, QWidget *parent,
                            const QString &title, const QString &label,
                            int value, int minValue, int maxValue, int step,
                            bool *ok) {
    if (ApplicationMode::headless()) {
        if (ok) {
            *ok = false;
        }
        return {};
    }

    if (checkThreadAff()) {
        return WingInputDialog::getInt(parent, title, label, value, minValue,
                                       maxValue, step, ok);
    }
    return 0;
}

double PluginSystem::dlgGetDouble(const QObject *sender, QWidget *parent,
                                  const QString &title, const QString &label,
                                  double value, double minValue,
                                  double maxValue, int decimals, bool *ok,
                                  double step) {
    if (ApplicationMode::headless()) {
        if (ok) {
            *ok = false;
        }
        return {};
    }

    if (checkThreadAff()) {
        return WingInputDialog::getDouble(parent, title, label, value, minValue,
                                          maxValue, decimals, ok, step);
    }
    return qQNaN();
}

QString PluginSystem::dlgGetExistingDirectory(const QObject *sender,
                                              QWidget *parent,
                                              const QString &caption,
                                              const QString &dir,
                                              QFileDialog::Options options) {
    if (ApplicationMode::headless()) {
        return {};
    }

    if (checkThreadAff()) {
        return WingFileDialog::getExistingDirectory(parent, caption, dir,
                                                    options);
    }
    return {};
}

QString PluginSystem::dlgGetOpenFileName(const QObject *sender, QWidget *parent,
                                         const QString &caption,
                                         const QString &dir,
                                         const QString &filter,
                                         QString *selectedFilter,
                                         QFileDialog::Options options) {
    if (ApplicationMode::headless()) {
        return {};
    }

    if (checkThreadAff()) {
        return WingFileDialog::getOpenFileName(parent, caption, dir, filter,
                                               selectedFilter, options);
    }
    return {};
}

QStringList PluginSystem::dlgGetOpenFileNames(
    const QObject *sender, QWidget *parent, const QString &caption,
    const QString &dir, const QString &filter, QString *selectedFilter,
    QFileDialog::Options options) {
    if (ApplicationMode::headless()) {
        return {};
    }

    if (checkThreadAff()) {
        return WingFileDialog::getOpenFileNames(parent, caption, dir, filter,
                                                selectedFilter, options);
    }
    return {};
}

QString PluginSystem::dlgGetSaveFileName(const QObject *sender, QWidget *parent,
                                         const QString &caption,
                                         const QString &dir,
                                         const QString &filter,
                                         QString *selectedFilter,
                                         QFileDialog::Options options) {
    if (ApplicationMode::headless()) {
        return {};
    }

    if (checkThreadAff()) {
        return WingFileDialog::getSaveFileName(parent, caption, dir, filter,
                                               selectedFilter, options);
    }
    return {};
}

QColor PluginSystem::dlgGetColor(const QObject *sender, const QString &caption,
                                 QWidget *parent) {
    if (ApplicationMode::headless()) {
        return {};
    }

    if (checkThreadAff()) {
        ColorPickerDialog d(parent);
        d.setWindowTitle(caption);
        if (d.exec()) {
            return d.color();
        }
    }
    return {};
}

bool PluginSystem::existsServiceHost(const QObject *sender,
                                     const QString &puid) {
    return std::find_if(m_pinfos.keyBegin(), m_pinfos.keyEnd(),
                        [this, puid](IWingPluginBase *plg) {
                            return !m_inactivePlugins.contains(plg) &&
                                   puid.compare(getPUID(plg),
                                                Qt::CaseInsensitive) == 0;
                        }) != m_pinfos.keyEnd();
}

bool PluginSystem::invokeServiceImpl(const QObject *sender, const QString &puid,
                                     const WingHex::MetaCallInfo &infos) {

    QObject *obj = nullptr;
    QString rpuid;
    auto question = puid.indexOf('?');

    enum { None, MustPlugin, MustExt } state = None;

    if (question >= 0) {
        rpuid = puid.sliced(0, question);
        auto equest = puid.sliced(question + 1);
        if (equest.compare(QStringLiteral("[PLG]"))) {
            state = MustPlugin;
        } else if (equest.compare(QStringLiteral("[EXT]"))) {
            state = MustExt;
        } else {
            // warn and ignored
            qWarning().noquote()
                << QStringLiteral("[PluginSystem::invokeServiceImpl] Cannot "
                                  "parsing filter: '%1'")
                       .arg(equest);
        }
    } else {
        rpuid = puid;
        state = None;
    }

    const auto found = std::find_if(
        m_pinfos.keyBegin(), m_pinfos.keyEnd(),
        [this, &rpuid](IWingPluginBase *plugin) {
            return !m_inactivePlugins.contains(plugin) &&
                   rpuid.compare(getPUID(plugin), Qt::CaseInsensitive) == 0;
        });
    if (found == m_pinfos.keyEnd()) {
        return false;
    }
    auto *rc = *found;

    switch (state) {
    case None:
        obj = rc;
        break;
    case MustPlugin:
        if (qobject_cast<IWingPlugin *>(rc)) {
            obj = rc;
        }
        break;
    case MustExt:
        if (qobject_cast<IWingDevice *>(rc)) {
            obj = rc;
        }
        break;
    }

    if (obj == nullptr) {
        qCritical("[PluginSystem::invokeServiceImpl] Null caller");
        return false;
    }

    auto meta = obj->metaObject();

    Qt::ConnectionType c;
    qsizetype paramCount;
    const char *method;
    const void *const *parameters;
    const char *const *typeNames;
    const QtPrivate::QMetaTypeInterface *const *metaTypes;
    std::tie(method, c, paramCount, parameters, typeNames, metaTypes) = infos;

    if (parameters == nullptr || typeNames == nullptr || metaTypes == nullptr) {
        qCritical("[PluginSystem::invokeServiceImpl] Invalid calling info");
        return false;
    }

    if (auto *runtime = scriptPluginRuntime(obj)) {
        return invokeScriptPluginService(*runtime, sender, infos);
    }

    QMetaMethod m;
    // retrive method
    auto len = meta->methodCount();
    for (int i = meta->methodOffset(); i < len; ++i) {
        auto met = meta->method(i);
        if (met.parameterCount() != paramCount) {
            continue;
        }

#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
        if (met.nameView() == method) {
#else
        if (met.name() == method) {
#endif
            bool err = false;
            for (int i = 1; i < paramCount; ++i) {
                if (metaTypes[i]->typeId == QMetaType::UnknownType) {
                    // user defined meta type
                    if (met.parameterTypeName(i).compare(metaTypes[i]->name)) {
                        err = true;
                        break;
                    }
                } else {
                    if (metaTypes[i]->typeId != met.parameterType(i)) {
                        err = true;
                        break;
                    }
                }
            }
            if (err) {
                continue;
            }
            m = met;
            break;
        }
    }

    if (!m.isValid()) {
        QByteArrayList args;
        args.reserve(len);
        for (int i = 1; i < paramCount; ++i) {
            args.append(metaTypes[i]->name);
        }
        QByteArray r = method + QByteArrayLiteral("(") + args.join(',') +
                       QByteArrayLiteral(")");
        qCritical("[PluginSystem::invokeServiceImpl] Invalid MetaMethod "
                  "(Not-Found) - %s",
                  r.constData());
        return false;
    }

    SenderInfo info;
    info.plgcls = QString::fromUtf8(meta->className());
    if (auto p =
            qobject_cast<IWingPluginBase *>(const_cast<QObject *>(sender))) {
        info.puid = getPUID(p);
    }

    constexpr auto metaName = "WINGHEX_META";
    // property first
    auto var = sender->property(metaName);
    if (var.isValid()) {
        info.meta = var;
    } else {
        auto iidx = meta->indexOfClassInfo(metaName);
        if (iidx >= 0) {
            info.meta = QString::fromUtf8(meta->classInfo(iidx).value());
        }
    }

    // prepend the 'SenderInfo' parameter
    // note: index 0 is return value, index 1 is the real first param
    auto data = QtPrivate::Invoke::dataHelper(info);
    auto tn = QtPrivate::Invoke::typenameHelper(info);
    auto inf = QtPrivate::Invoke::metaTypeHelper(info);

    auto nparamCount = paramCount + 1;
    QVarLengthArray<decltype(data), 16> nparameters;
    QVarLengthArray<decltype(tn), 16> ntypeNames;
    QVarLengthArray<decltype(inf), 16> nmetaTypes;
    nparameters.reserve(nparamCount);
    ntypeNames.reserve(nparamCount);
    nmetaTypes.reserve(nparamCount);

    nparameters.append(parameters, 1);
    nparameters.append(data);
    nparameters.append(parameters + 1, paramCount);

    ntypeNames.append(typeNames, 1);
    ntypeNames.append(tn);
    ntypeNames.append(typeNames + 1, paramCount);

    nmetaTypes.append(metaTypes, 1);
    nmetaTypes.append(inf);
    nmetaTypes.append(metaTypes + 1, paramCount);

    auto ret = QMetaMethodInvoker::invokeImpl(
        m, obj, c, nparamCount, nparameters.data(), ntypeNames.data(),
        nmetaTypes.data());

    static auto cstr =
        [](QMetaMethodInvoker::InvokeFailReason r) -> const char * {
        switch (r) {
        case QMetaMethodInvoker::InvokeFailReason::ReturnTypeMismatch:
            return "ReturnTypeMismatch";
        case QMetaMethodInvoker::InvokeFailReason::DeadLockDetected:
            return "DeadLockDetected";
        case QMetaMethodInvoker::InvokeFailReason::CallViaVirtualFailed:
            return "CallViaVirtualFailed";
        case QMetaMethodInvoker::InvokeFailReason::ConstructorCallOnObject:
            return "ConstructorCallOnObject";
        case QMetaMethodInvoker::InvokeFailReason::ConstructorCallWithoutResult:
            return "ConstructorCallWithoutResult";
        case QMetaMethodInvoker::InvokeFailReason::ConstructorCallFailed:
            return "ConstructorCallFailed";
        case QMetaMethodInvoker::InvokeFailReason::CouldNotQueueParameter:
            return "CouldNotQueueParameter";
        case QMetaMethodInvoker::InvokeFailReason::None:
            return "None";
        case QMetaMethodInvoker::InvokeFailReason::TooFewArguments:
            return "TooFewArguments";
        case QMetaMethodInvoker::InvokeFailReason::FormalParameterMismatch:
            return "FormalParameterMismatch";
            break;
        }
        return "";
    };

    if (ret != QMetaMethodInvoker::InvokeFailReason::None) {
        qCritical("[PluginSystem::invokeServiceImpl] MetaCall failed: %s (%d)",
                  cstr(ret), int(ret));
    }

    return ret == QMetaMethodInvoker::InvokeFailReason::None;
}

bool PluginSystem::isCurrentDocEditing(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    return pluginCurrentEditor(plg) != nullptr;
}

QUrl PluginSystem::currentDocFile(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->currentDocFile(this);
    }
    return {};
}

QString PluginSystem::currentDocFileName(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->currentDocFileName(this);
    }
    return {};
}

QUrl PluginSystem::currentDocWorkSpace(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->currentDocWorkSpace(this);
    }
    return {};
}

QString PluginSystem::currentDocWorkSpaceName(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->currentDocWorkSpaceName(this);
    }
    return {};
}

bool PluginSystem::isReadOnly(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return true;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->isReadOnly(this);
    }
    return true;
}

bool PluginSystem::isInsertionMode(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->isInsertionMode(this);
    }
    return false;
}

bool PluginSystem::isKeepSize(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return true;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->isKeepSize(this);
    }
    return true;
}

bool PluginSystem::isLocked(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return true;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->isLocked(this);
    }
    return true;
}

qsizetype PluginSystem::documentLines(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->documentLines(this);
    }
    return 0;
}

qsizetype PluginSystem::documentBytes(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->documentBytes(this);
    }
    return 0;
}

qsizetype PluginSystem::currentRow(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->currentRow(this);
    }
    return 0;
}

qsizetype PluginSystem::currentColumn(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->currentColumn(this);
    }
    return 0;
}

qsizetype PluginSystem::currentOffset(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->currentOffset(this);
    }
    return 0;
}

qsizetype PluginSystem::selectedLength(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->selectedLength(this);
    }
    return 0;
}

QByteArray PluginSystem::selectedBytes(const QObject *sender, qsizetype index) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->selectedBytes(this, index);
    }
    return {};
}

QByteArrayList PluginSystem::selectionBytes(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->selectionBytes(this);
    }
    return {};
}

qsizetype PluginSystem::selectionLength(const QObject *sender,
                                        qsizetype index) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->selectionLength(this, index);
    }
    return 0;
}

qsizetype PluginSystem::selectionCount(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->selectionCount(this);
    }
    return 0;
}

bool PluginSystem::stringVisible(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->stringVisible(this);
    }
    return false;
}

bool PluginSystem::addressVisible(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->addressVisible(this);
    }
    return false;
}

bool PluginSystem::headerVisible(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->headerVisible(this);
    }
    return false;
}

quintptr PluginSystem::addressBase(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->addressBase(this);
    }
    return 0;
}

bool PluginSystem::isModified(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return !e->isSaved();
    }
    return false;
}

qint8 PluginSystem::readInt8(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readInt8(this, offset);
    }
    return 0;
}

qint16 PluginSystem::readInt16(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readInt16(this, offset);
    }
    return 0;
}

qint32 PluginSystem::readInt32(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readInt32(this, offset);
    }
    return 0;
}

qint64 PluginSystem::readInt64(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readInt64(this, offset);
    }
    return 0;
}

quint8 PluginSystem::readUInt8(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readUInt8(this, offset);
    }
    return 0;
}

quint16 PluginSystem::readUInt16(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readUInt16(this, offset);
    }
    return 0;
}

quint32 PluginSystem::readUInt32(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readUInt32(this, offset);
    }
    return 0;
}

quint64 PluginSystem::readUInt64(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return 0;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readUInt64(this, offset);
    }
    return 0;
}

float PluginSystem::readFloat(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return qQNaN();
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readFloat(this, offset);
    }
    return qQNaN();
}

double PluginSystem::readDouble(const QObject *sender, qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return qQNaN();
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readDouble(this, offset);
    }
    return qQNaN();
}

QString PluginSystem::readString(const QObject *sender, qsizetype offset,
                                 const QString &encoding) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readString(this, offset, encoding);
    }
    return {};
}

QByteArray PluginSystem::readBytes(const QObject *sender, qsizetype offset,
                                   qsizetype count) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->readBytes(this, offset, count);
    }
    return {};
}

qsizetype PluginSystem::findNext(const QObject *sender, qsizetype begin,
                                 const QByteArray &ba) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->findNext(this, begin, ba);
    }
    return -1;
}

qsizetype PluginSystem::findPrevious(const QObject *sender, qsizetype begin,
                                     const QByteArray &ba) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->findPrevious(this, begin, ba);
    }
    return -1;
}

qint64 PluginSystem::bookMarkCount(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->bookMarkCount(this);
    }
    return -1;
}

qint64 PluginSystem::bookMarkPos(const QObject *sender, qsizetype index) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->bookMarkPos(this, index);
    }
    return -1;
}

qint64 PluginSystem::metadataCount(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return -1;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->metadataCount(this);
    }
    return -1;
}

MetadataInfo PluginSystem::metadataInfoByIndex(const QObject *sender,
                                               qsizetype index) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {-1, -1, {}, {}, {}};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->metadataInfoByIndex(this, index);
    }
    return {-1, -1, {}, {}, {}};
}

MetadataInfo PluginSystem::metadataInfo(const QObject *sender,
                                        qsizetype offset) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {-1, -1, {}, {}, {}};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->metadataInfo(this, offset);
    }
    return {-1, -1, {}, {}, {}};
}

QString PluginSystem::bookMarkComment(const QObject *sender, qsizetype pos) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->bookMarkComment(this, pos);
    }
    return {};
}

bool PluginSystem::existBookMark(const QObject *sender, qsizetype pos) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->existBookMark(this, pos);
    }
    return false;
}

bool PluginSystem::switchDocument(const QObject *sender, int handle) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto owner = m_plgviewMap.find(plg);
    if (owner == m_plgviewMap.end()) {
        return true;
    }
    if (handle < 0) {
        owner->currentFID = -1;
    } else if (owner->findHandle(handle) != owner->contexts.cend()) {
        owner->currentFID = handle;
    }
    return true;
}

bool PluginSystem::raiseDocument(const QObject *sender, int handle) {
    if (!m_win) {
        return {};
    }

    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    if (handle < 0) {
        auto cur = m_win->m_curEditor;
        if (cur) {
            cur->raise();
            return true;
        }
    } else {
        auto ctx = pluginContextById(plg, handle);
        if (ctx && ctx->view) {
            ctx->view->raise();
            return true;
        }
    }
    return false;
}

bool PluginSystem::setLockedFile(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setLockedFile(this, b);
    }
    return false;
}

bool PluginSystem::setKeepSize(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setKeepSize(this, b);
    }
    return false;
}

bool PluginSystem::setStringVisible(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setStringVisible(this, b);
    }
    return false;
}

bool PluginSystem::setAddressVisible(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setAddressBase(this, b);
    }
    return false;
}

bool PluginSystem::setHeaderVisible(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setHeaderVisible(this, b);
    }
    return false;
}

bool PluginSystem::setAddressBase(const QObject *sender, quintptr base) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setAddressBase(this, base);
    }
    return false;
}

bool PluginSystem::beginMarco(const QObject *sender, const QString &txt) {
    auto *plugin = checkPluginAndReport(sender, __func__);
    const auto context = currentPluginContext(plugin);
    if (!context || !context->view) {
        return false;
    }

    auto binding = m_viewBindings.find(context->view);
    Q_ASSERT(binding != m_viewBindings.end());
    auto &undo = binding->undoStackPlg;
    auto title = txt.trimmed();
    if (title.isEmpty()) {
        title = getPluginID(plugin);
    }
    auto *parent = undo.isEmpty() ? nullptr : undo.last().first;
    undo.append(qMakePair(new QUndoCommand(title, parent), plugin));
    return true;
}

bool PluginSystem::endMarco(const QObject *sender) {
    auto *plugin = checkPluginAndReport(sender, __func__);
    const auto context = currentPluginContext(plugin);
    if (!context || !context->view) {
        return false;
    }

    auto binding = m_viewBindings.find(context->view);
    Q_ASSERT(binding != m_viewBindings.end());
    auto &undo = binding->undoStackPlg;
    if (undo.isEmpty() || undo.last().second != plugin) {
        return false;
    }
    const auto command = undo.takeLast();
    if (undo.isEmpty()) {
        context->view->hexEditor()->document()->pushMakeUndo(command.first);
    }
    return true;
}

bool PluginSystem::isMacroEmpty(const QObject *sender) {
    const auto context =
        currentPluginContext(checkPluginAndReport(sender, __func__));
    if (!context || !context->view) {
        return true;
    }
    const auto binding = m_viewBindings.constFind(context->view);
    Q_ASSERT(binding != m_viewBindings.cend());
    return binding->undoStackPlg.isEmpty();
}

bool PluginSystem::resetMarco(const QObject *sender) {
    const auto context =
        currentPluginContext(checkPluginAndReport(sender, __func__));
    if (!context || !context->view) {
        return false;
    }
    auto binding = m_viewBindings.find(context->view);
    Q_ASSERT(binding != m_viewBindings.end());
    auto &undo = binding->undoStackPlg;
    if (!undo.isEmpty()) {
        delete undo.first().first;
        undo.clear();
    }
    return true;
}

bool PluginSystem::writeInt8(const QObject *sender, qsizetype offset,
                             qint8 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeInt8(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeInt16(const QObject *sender, qsizetype offset,
                              qint16 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeInt16(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeInt32(const QObject *sender, qsizetype offset,
                              qint32 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeInt32(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeInt64(const QObject *sender, qsizetype offset,
                              qint64 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeInt64(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeUInt8(const QObject *sender, qsizetype offset,
                              quint8 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeUInt8(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeUInt16(const QObject *sender, qsizetype offset,
                               quint16 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeUInt16(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeUInt32(const QObject *sender, qsizetype offset,
                               quint32 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeUInt32(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeUInt64(const QObject *sender, qsizetype offset,
                               quint64 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeUInt64(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeFloat(const QObject *sender, qsizetype offset,
                              float value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeFloat(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeDouble(const QObject *sender, qsizetype offset,
                               double value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->writeDouble(this, offset, value);
    }
    return false;
}

bool PluginSystem::writeString(const QObject *sender, qsizetype offset,
                               const QString &value, const QString &encoding) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = getCurrentPluginView(plg);
    if (e) {
        return e->writeString(this, offset, value, encoding);
    }
    return false;
}

bool PluginSystem::writeBytes(const QObject *sender, qsizetype offset,
                              const QByteArray &data) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = getCurrentPluginView(plg);
    if (e) {
        return e->writeBytes(this, offset, data);
    }
    return false;
}

bool PluginSystem::insertInt8(const QObject *sender, qsizetype offset,
                              qint8 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertInt8(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertInt16(const QObject *sender, qsizetype offset,
                               qint16 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertInt16(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertInt32(const QObject *sender, qsizetype offset,
                               qint32 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertInt32(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertInt64(const QObject *sender, qsizetype offset,
                               qint64 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertInt64(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertUInt8(const QObject *sender, qsizetype offset,
                               quint8 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertUInt8(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertUInt16(const QObject *sender, qsizetype offset,
                                quint16 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertUInt16(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertUInt32(const QObject *sender, qsizetype offset,
                                quint32 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertUInt32(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertUInt64(const QObject *sender, qsizetype offset,
                                quint64 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertUInt64(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertFloat(const QObject *sender, qsizetype offset,
                               float value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertFloat(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertDouble(const QObject *sender, qsizetype offset,
                                double value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->insertDouble(this, offset, value);
    }
    return false;
}

bool PluginSystem::insertString(const QObject *sender, qsizetype offset,
                                const QString &value, const QString &encoding) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = getCurrentPluginView(plg);
    if (e) {
        return e->insertString(this, offset, value, encoding);
    }
    return false;
}

bool PluginSystem::insertBytes(const QObject *sender, qsizetype offset,
                               const QByteArray &data) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = getCurrentPluginView(plg);
    if (e) {
        return e->insertBytes(this, offset, data);
    }
    return false;
}

bool PluginSystem::appendInt8(const QObject *sender, qint8 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendInt8(this, value);
    }
    return false;
}

bool PluginSystem::appendInt16(const QObject *sender, qint16 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendInt16(this, value);
    }
    return false;
}

bool PluginSystem::appendInt32(const QObject *sender, qint32 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendInt32(this, value);
    }
    return false;
}

bool PluginSystem::appendInt64(const QObject *sender, qint64 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendInt64(this, value);
    }
    return false;
}

bool PluginSystem::appendUInt8(const QObject *sender, quint8 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendUInt8(this, value);
    }
    return false;
}

bool PluginSystem::appendUInt16(const QObject *sender, quint16 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendUInt16(this, value);
    }
    return false;
}

bool PluginSystem::appendUInt32(const QObject *sender, quint32 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendUInt32(this, value);
    }
    return false;
}

bool PluginSystem::appendUInt64(const QObject *sender, quint64 value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }
    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendUInt64(this, value);
    }
    return false;
}

bool PluginSystem::appendFloat(const QObject *sender, float value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendFloat(this, value);
    }
    return false;
}

bool PluginSystem::appendDouble(const QObject *sender, double value) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->appendDouble(this, value);
    }
    return false;
}

bool PluginSystem::appendString(const QObject *sender, const QString &value,
                                const QString &encoding) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = getCurrentPluginView(plg);
    if (e) {
        return e->appendString(this, value, encoding);
    }
    return false;
}

bool PluginSystem::appendBytes(const QObject *sender, const QByteArray &data) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = getCurrentPluginView(plg);
    if (e) {
        return e->appendBytes(this, data);
    }
    return false;
}

bool PluginSystem::removeBytes(const QObject *sender, qsizetype offset,
                               qsizetype len) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = getCurrentPluginView(plg);
    if (e) {
        return e->removeBytes(this, offset, len);
    }
    return false;
}

bool PluginSystem::moveTo(const QObject *sender, qsizetype line,
                          qsizetype column, int nibbleindex,
                          bool clearSelection) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->moveTo(this, line, column, nibbleindex, clearSelection);
    }
    return false;
}

bool PluginSystem::moveTo(const QObject *sender, qsizetype offset,
                          bool clearSelection) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->moveTo(this, offset, clearSelection);
    }
    return false;
}

bool PluginSystem::select(const QObject *sender, qsizetype offset,
                          qsizetype length, WingHex::SelectionMode mode) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->select(this, offset, length, mode);
    }
    return false;
}

bool PluginSystem::setInsertionMode(const QObject *sender, bool isinsert) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setInsertionMode(this, isinsert);
    }
    return false;
}

bool PluginSystem::metadata(const QObject *sender, qsizetype begin,
                            qsizetype length, const QColor &fgcolor,
                            const QColor &bgcolor, const QString &comment) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->metadata(this, begin, length, fgcolor, bgcolor, comment);
    }
    return false;
}

bool PluginSystem::removeMetadata(const QObject *sender, qsizetype offset) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->removeMetadata(this, offset);
    }
    return false;
}

bool PluginSystem::clearMetadata(const QObject *sender) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->clearMetadata(this);
    }
    return false;
}

bool PluginSystem::setMetaVisible(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setMetaVisible(this, b);
    }
    return false;
}

bool PluginSystem::setMetafgVisible(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setMetafgVisible(this, b);
    }
    return false;
}

bool PluginSystem::setMetabgVisible(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setMetabgVisible(this, b);
    }
    return false;
}

bool PluginSystem::setMetaCommentVisible(const QObject *sender, bool b) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->setMetaCommentVisible(this, b);
    }
    return false;
}

bool PluginSystem::addBookMark(const QObject *sender, qsizetype pos,
                               const QString &comment) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->addBookMark(this, pos, comment);
    }
    return false;
}

bool PluginSystem::modBookMark(const QObject *sender, qsizetype pos,
                               const QString &comment) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->modBookMark(this, pos, comment);
    }
    return false;
}

bool PluginSystem::removeBookMark(const QObject *sender, qsizetype pos) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->removeBookMark(this, pos);
    }
    return false;
}

bool PluginSystem::clearBookMark(const QObject *sender) {
    if (!checkThreadAff()) {
        return false;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return false;
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->clearBookMark(this);
    }
    return false;
}

void PluginSystem::setSwitchingContext(bool newSwitchingContext) {
    m_switchingContext = newSwitchingContext;
}

bool PluginSystem::eventFilter(QObject *watched, QEvent *event) {
    if (event->type() == QEvent::DynamicPropertyChange) {
        auto e = static_cast<QDynamicPropertyChangeEvent *>(event);
        // protect very important internal property
        // in any case, abort it to exit!!!
        if (e->propertyName() == QByteArrayLiteral("__PLG__")) {
            std::abort();
        }
        if (!m_switchingContext &&
            e->propertyName() == QByteArrayLiteral("__CONTEXT__")) {
            std::abort();
        }
    }
    return QObject::eventFilter(watched, event);
}

const QList<PluginSystem::BlockInfo> &PluginSystem::blockedDevPlugins() const {
    return m_blkdevs;
}

PluginSystem::DependencyMap PluginSystem::generatePluginsDepMap() const {
    auto loaded = plugins();
    if (hasDevelopmentPlugin()) {
        loaded.removeAll(
            qobject_cast<IWingPlugin *>(m_developmentSession->plugin.data()));
    }
    const auto ltotal = loaded.size();
    const auto btotal = m_blkplgs.size();
    const size_t total = ltotal + btotal;

    struct NodeInfo {
        QString id;
        QList<WingDependency> deps;
    };

    std::vector<NodeInfo> nodes;
    nodes.reserve(total);

    for (qsizetype i = 0; i < ltotal; ++i) {
        const auto &p = loaded.at(i);
        const auto &info = m_pinfos.value(p);
        nodes.push_back({info.id, info.dependencies});
    }
    for (qsizetype i = 0; i < btotal; ++i) {
        const auto &info = m_blkplgs.at(i).info;
        nodes.push_back({info.id, info.dependencies});
    }

    QHash<QString, int> idToIndex;
    idToIndex.reserve(total);
    for (int i = 0; i < total; ++i) {
        idToIndex.insert(nodes[i].id, i);
    }

    DependencyMap ret;
    ret.host.resize(total);
    ret.dep.resize(total);

    for (int hi = 0; hi < total; ++hi) {
        const auto &deps = nodes[hi].deps;
        QList<int> &hostDeps = ret.host[hi];
        hostDeps.reserve(deps.size());

        for (const auto &dep : deps) {
            auto it = idToIndex.constFind(dep.puid);
            if (it != idToIndex.constEnd()) {
                const int pidx = it.value();
                hostDeps.append(pidx);
                ret.dep[pidx].append(hi);
            }
        }
    }

    return ret;
}

const QList<PluginSystem::BlockInfo> &PluginSystem::blockedPlugins() const {
    return m_blkplgs;
}

bool PluginSystem::doneRegisterScriptObj() {
    if (!checkThreadAff()) {
        return false;
    }

    auto &machine = ScriptMachine::instance();
    auto *engine = machine.scriptEngine();
    if (!machine.isInited() || !engine) {
        return false;
    }
    if (machine.scriptRegistrationFinished()) {
        return true;
    }

    QString currentPlugin;
    try {
        for (const auto &plugin : plugins()) {
            currentPlugin = getPUID(plugin);
            plugin->onRegisterScriptObj(
                engine->global().beginNamespace(currentPlugin));
        }
        for (const auto &device : devices()) {
            currentPlugin = getPUID(device);
            device->onRegisterScriptObj(
                engine->global().beginNamespace(currentPlugin));
        }
        currentPlugin.clear();
        machine.finishScriptRegistration();
        return true;
    } catch (const WingScriptBind::ScriptException &error) {
        Logger::critical(tr("Script registration failed [%1]: %2")
                             .arg(currentPlugin, error.getErrorString()));
    } catch (const std::exception &error) {
        Logger::critical(
            tr("Script registration failed [%1]: %2")
                .arg(currentPlugin, QString::fromUtf8(error.what())));
    } catch (...) {
        Logger::critical(
            tr("Script registration failed [%1]").arg(currentPlugin));
    }
    machine.destoryMachine();
    return false;
}

IWingPlugin *PluginSystem::checkPluginAndReport(const QObject *sender,
                                                const char *func) {
    Q_ASSERT(func);
    auto p =
        qobject_cast<WingHex::IWingPlugin *>(const_cast<QObject *>(sender));
    if (p == nullptr || m_inactivePlugins.contains(p)) {
        qCritical("[EvilCall] Invalid sender called '%s'", func);
        return nullptr;
    }
    return p;
}

int PluginSystem::closeCurrent(const QObject *sender) {
    if (!m_win) {
        return ErrFile::Error;
    }

    if (!checkThreadAff()) {
        return ErrFile::NotAllowedInNoneGUIThread;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return ErrFile::Error;
    }

    const auto owner = m_plgviewMap.constFind(plg);
    return owner != m_plgviewMap.cend() && releaseHandle(plg, owner->currentFID)
               ? ErrFile::Success
               : ErrFile::Error;
}

bool PluginSystem::isFileOpened(const QObject *sender, int handle) {
    const auto context =
        pluginContextById(checkPluginAndReport(sender, __func__), handle);
    return context && context->view && !context->view->isClosed();
}

QList<QUrl> PluginSystem::openedFiles(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto r = m_plgviewMap.constFind(plg);
    if (r == m_plgviewMap.cend()) {
        return {};
    }

    QList<QUrl> files;
    for (const auto &context : r->contexts) {
        auto view = context->view.data();
        if (!view || view->isClosed() ||
            view->documentType() == DocumentType::InValid) {
            continue;
        }
        files.append(view->openedFileUrl());
    }
    return files;
}

QList<QUrl> PluginSystem::allOpenedFiles(const QObject *sender) {
    Q_UNUSED(sender);

    QList<QUrl> files;
    for (auto view : EditorView::instances()) {
        if (view->isClosed() || view->isCloneFile() ||
            view->documentType() == DocumentType::InValid) {
            continue;
        }
        files.append(view->openedFileUrl());
    }
    return files;
}

int PluginSystem::openCurrent(const QObject *sender) {
    if (!m_win) {
        return ErrFile::Error;
    }

    if (!checkThreadAff()) {
        return ErrFile::NotAllowedInNoneGUIThread;
    }

    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return ErrFile::Error;
    }

    auto *view = getCurrentPluginView(plg);
    return view ? acquireDocumentHandle(plg, view, true) : ErrFile::Error;
}

int PluginSystem::closeDocument(EditorView *view, bool force) {
    if (!m_win) {
        return ErrFile::Error;
    }
    if (!view || view->isClosed()) {
        return ErrFile::NotExist;
    }
    const QPointer<EditorView> document(view);
    if (!view->processWingEditorViewClosing()) {
        return ErrFile::Permission;
    }
    return document && document->isDocumentOpen()
               ? m_win->closeEditor(document, force)
               : ErrFile::NotExist;
}

int PluginSystem::closeFile(const QObject *sender, int handle, bool force) {
    if (!checkThreadAff()) {
        return ErrFile::NotAllowedInNoneGUIThread;
    }
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return ErrFile::Error;
    }

    auto context = pluginContextById(plg, handle);
    if (context == nullptr) {
        return ErrFile::NotExist;
    }
    return closeDocument(context->view, force);
}

PluginSystem::DocumentUrlType PluginSystem::documentUrlType(const QUrl &file) {
    if (!file.isValid()) {
        return DocumentUrlType::Invalid;
    }
    if (IWingDevice::isDeviceUrl(file)) {
        return DocumentUrlType::Device;
    }
    const auto scheme = file.scheme();
    if (scheme == QLatin1String("file")) {
        return DocumentUrlType::File;
    }
    if (scheme == QLatin1String("wingpro")) {
        return DocumentUrlType::Workspace;
    }
    return DocumentUrlType::Invalid;
}

int PluginSystem::openDocument(const QUrl &file, EditorView **editor) {
    Q_ASSERT(editor);
    *editor = nullptr;
    if (!m_win) {
        return ErrFile::Error;
    }
    switch (documentUrlType(file)) {
    case DocumentUrlType::File:
        return m_win->openFile(file.toLocalFile(), editor);
    case DocumentUrlType::Device: {
        const auto driver = file.host();
        const auto path = file.path();
        if (driver.isEmpty() || path.size() <= 1 ||
            !path.startsWith(QLatin1Char('/'))) {
            return ErrFile::InvalidFormat;
        }
        return m_win->openExtFile(driver, path.sliced(1), editor);
    }
    case DocumentUrlType::Workspace: {
        auto local = file;
        local.setScheme(QStringLiteral("file"));
        auto path = local.toLocalFile();
        return m_win->openWorkSpace(path, editor);
    }
    case DocumentUrlType::Invalid:
        return ErrFile::InvalidFormat;
    }
    Q_UNREACHABLE();
}

int PluginSystem::openFile(const QObject *sender, const QUrl &file) {
    if (!m_win) {
        return ErrFile::Error;
    }

    if (!checkThreadAff()) {
        return ErrFile::NotAllowedInNoneGUIThread;
    }
    auto plg = checkPluginAndReport(sender, __func__);
    if (!plg) {
        return ErrFile::Error;
    }
    const QPointer<IWingPlugin> plugin(plg);
    EditorView *view = nullptr;
    const auto result = openDocument(file, &view);
    if (result != ErrFile::Success && result != ErrFile::AlreadyOpened) {
        return result;
    }
    if (!view || !view->isDocumentOpen()) {
        return result == ErrFile::AlreadyOpened ? result : ErrFile::Error;
    }
    const auto handle = plugin && !m_inactivePlugins.contains(plugin.data())
                            ? acquireDocumentHandle(plugin, view, false)
                            : ErrFile::Error;
    if (handle < 0 && result == ErrFile::Success) {
        m_win->closeEditor(view, true);
    }
    return handle;
}

HexPosition PluginSystem::selectionEnd(const QObject *sender, qsizetype index) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->selectionEnd(this, index);
    }
    return {};
}

HexPosition PluginSystem::selectionStart(const QObject *sender,
                                         qsizetype index) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->selectionStart(this, index);
    }
    return {};
}

HexPosition PluginSystem::currentPos(const QObject *sender) {
    auto plg = checkPluginAndReport(sender, __func__);
    if (plg == nullptr) {
        return {};
    }

    auto e = pluginCurrentEditor(plg);
    if (e) {
        return e->currentPos(this);
    }
    return {};
}

AppTheme PluginSystem::currentAppTheme(const QObject *sender) {
    if (ApplicationMode::headless()) {
        return {};
    }

    auto theme = ThemeManager::instance().currentTheme();
    switch (theme) {
    case ThemeManager::Theme::Dark:
        return WingHex::AppTheme::Dark;
    case ThemeManager::Theme::System:
    case ThemeManager::Theme::Light:
        return WingHex::AppTheme::Light;
    }
    return WingHex::AppTheme::Invalid;
}

QIcon PluginSystem::standardIcon(const QObject *sender,
                                 WingHex::StandardIcon icon) {
    if (ApplicationMode::headless()) {
        return {};
    }

    Q_UNUSED(sender);
    return ThemeManager::instance().standardIcon(icon);
}

QPixmap PluginSystem::appAuthorPixmap(const QObject *sender) {
    if (ApplicationMode::headless()) {
        return {};
    }

    Q_UNUSED(sender);
    return QPixmap(
        QStringLiteral(":/com.wingsummer.winghex/images/author.jpg"));
}

QPixmap PluginSystem::standardPixmap(const QObject *sender,
                                     WingHex::StandardIcon icon) {
    if (ApplicationMode::headless()) {
        return {};
    }

    Q_UNUSED(sender);
    return ThemeManager::instance().standardPixmap(icon);
}

QByteArray PluginSystem::standardIconData(const QObject *sender,
                                          WingHex::StandardIcon icon) {
    if (ApplicationMode::headless()) {
        return {};
    }

    Q_UNUSED(sender);
    return ThemeManager::instance().standardIconData(icon);
}

void PluginSystem::logWarn(const QObject *sender, const QString &message) {
    Logger::warning(packLogMessage(sender->metaObject()->className(), message));
}

// =========================================================================

QString PluginSystem::currentLoadingPlugin() const { return m_curLoadingPlg; }

QSet<int> PluginSystem::scriptHandles(lua_State *L) const {
    if (L) {
        const auto registry =
            m_scriptDocumentRegistries.value(lua_mainthread(L)).lock();
        if (registry) {
            if (const auto context = registry->findCaller(L)) {
                return context->handles();
            }
        }
    }
    return {};
}

void PluginSystem::cleanScriptHandles(lua_State *L, const QSet<int> &handles) {
    if (L) {
        const auto registry =
            m_scriptDocumentRegistries.value(lua_mainthread(L)).lock();
        if (registry) {
            if (const auto context = registry->findCaller(L)) {
                context->cleanHandles(handles);
            }
        }
    }
}

qsizetype PluginSystem::pluginAPICount() const { return m_api._fnTable.size(); }

QList<IWingPlugin *> PluginSystem::plugins() const {
    return pluginInterfaces<IWingPlugin>(m_loadedPlugins);
}

IWingPlugin *PluginSystem::plugin(qsizetype index) const {
    return plugins().at(index);
}

QList<IWingDevice *> PluginSystem::devices() const {
    return pluginInterfaces<IWingDevice>(m_loadedPlugins);
}

IWingDevice *PluginSystem::device(qsizetype index) const {
    return devices().at(index);
}

EditorView *PluginSystem::getCurrentPluginView(IWingPlugin *plg) {
    if (plg == nullptr) {
        return nullptr;
    }

    const auto ctx = currentPluginContext(plg);
    if (ctx) {
        return ctx->view.data();
    }
    return m_win ? m_win->m_curEditor : nullptr;
}

EditorView *PluginSystem::handle2EditorView(IWingPlugin *plg, int handle) {
    if (handle < 0) {
        return getCurrentPluginView(plg);
    }

    auto ctx = pluginContextById(plg, handle);
    if (ctx) {
        return ctx->view.data();
    }

    return nullptr;
}

void PluginSystem::retranslateMetadata(IWingPluginBase *plg, PluginInfo &meta) {
    meta.author = plg->retranslate(meta.author);
    meta.vendor = plg->retranslate(meta.vendor);
    meta.license = plg->retranslate(meta.license);
}

void PluginSystem::printErrorSummary(const QList<BlockInfo> &info) {
    if (!info.isEmpty()) {
        auto e = QMetaEnum::fromType<PluginStatus>();
        for (const auto &lplg : info) {
            auto [status, meta] = lplg;
            const char *s = e.valueToKey(int(status));
            QString r = meta.id + QStringLiteral(" - [") +
                        QString::fromLatin1(s) + QLatin1Char(']');
            Logger::critical(r);
        }
    }
}

int PluginSystem::acquireDocumentHandle(IWingPlugin *plugin, EditorView *view,
                                        bool select) {
    Q_ASSERT(m_win && plugin && view);
    if (view->isCloneFile()) {
        view = view->cloneParent();
        Q_ASSERT(view);
    }
    if (view->isClosed() || m_win->m_closingEditors.contains(view)) {
        return ErrFile::NotExist;
    }

    auto owner = m_plgviewMap.find(plugin);
    if (owner == m_plgviewMap.end()) {
        return ErrFile::Error;
    }
    auto &contexts = owner->contexts;
    const auto existing = std::find_if(
        contexts.cbegin(), contexts.cend(),
        [view](const auto &context) { return context->view == view; });
    if (existing != contexts.cend()) {
        return (*existing)->fid;
    }
    if (contexts.size() > UCHAR_MAX) {
        return ErrFile::TooManyOpenedFile;
    }
    const auto context =
        QSharedPointer<PluginFileContext>::create(m_documentHandlePool);
    const int handle = context->fid;
    if (handle < 0) {
        return ErrFile::TooManyOpenedFile;
    }
    context->view = view;
    contexts.append(context);
    if (select) {
        owner->currentFID = handle;
    }
    m_viewBindings[view].linkedplg.append(plugin);
    dispatchPluginFileOpenedEvent(plugin, m_win->getEditorViewFileType(view),
                                  view->fileNameUrl(), handle);
    return handle;
}

PluginInfo PluginSystem::parsePluginMetadata(const QJsonObject &meta) {
    PluginInfo info;

    info.id = meta["Id"].toString().trimmed();

    info.SDKVersion = meta["SDK"].toInt();
    info.version =
        QVersionNumber::fromString(meta["Version"].toString().trimmed());

    info.vendor = meta["Vendor"].toString().trimmed();
    info.author = meta["Author"].toString().trimmed();
    info.license = meta["License"].toString().trimmed();
    info.url = meta["Url"].toString().trimmed();
    info.certID = QByteArray::fromHex(meta["CertID"].toString().toUtf8());

    auto dependsObj = meta["Dependencies"];
    if (!dependsObj.isNull()) {
        if (dependsObj.isArray()) {
            auto arr = dependsObj.toArray();
            for (int i = 0; i < arr.size(); ++i) {
                auto d = arr.at(i);
                if (d.isObject()) {
                    auto id = d["Id"].toString().trimmed();
                    if (id.isEmpty()) {
                        continue;
                    }
                    auto version = QVersionNumber::fromString(
                        d["Version"].toString().trimmed());
                    WingDependency dp;
                    dp.puid = id;
                    dp.version = version;
                    info.dependencies.append(dp);
                } else if (d.isString()) {
                    auto vp = d.toString();
                    auto id = vp.section(':', 0, 0).trimmed();
                    auto version = QVersionNumber::fromString(
                        vp.section(':', 1).trimmed());
                    WingDependency dp;
                    dp.puid = id;
                    dp.version = version;
                    info.dependencies.append(dp);
                }
            }
        }
    }

    return info;
}

PluginSystem::PluginStatus
PluginSystem::checkPluginMetadata(const PluginInfo &meta) {
    constexpr auto puidLimit = 36; // same as uuid length, so enough

    if (meta.SDKVersion != SDKVERSION) {
        return PluginStatus::SDKVersion;
    }

    if (meta.id.length() > puidLimit) {
        return PluginStatus::InvalidID;
    }

    if (!Utilities::isValidIdentifier(meta.id)) {
        return PluginStatus::InvalidID;
    }

    if (meta.version.isNull()) {
        return PluginStatus::InvalidPlugin;
    }

    return PluginStatus::Valid;
}

QList<IWingPlugin *> PluginSystem::boundPluginsForView(EditorView *view) const {
    auto r = m_viewBindings.constFind(view);
    if (r == m_viewBindings.cend()) {
        return {};
    }
    return r->linkedplg;
}

void PluginSystem::releasePluginView(IWingPlugin *plg, EditorView *view) {
    if (view == nullptr) {
        return;
    }
    auto binding = m_viewBindings.find(view);
    if (binding == m_viewBindings.end()) {
        return;
    }

    binding->linkedplg.removeAll(plg);
    auto &undo = binding->undoStackPlg;
    auto r =
        std::find_if(undo.begin(), undo.end(),
                     [plg](const QPair<QUndoCommand *, IWingPlugin *> &cmd) {
                         return cmd.second == plg;
                     });
    if (r != undo.end()) {
        delete r->first;
        undo.erase(r, undo.end());
    }
    if (binding->linkedplg.isEmpty()) {
        m_viewBindings.erase(binding);
    }
}

void PluginSystem::cleanUpEditorViewHandle(EditorView *view) {
    const auto plugins = boundPluginsForView(view);
    if (plugins.isEmpty()) {
        return;
    }
    Q_ASSERT(m_win);
    const auto type = m_win->getEditorViewFileType(view);
    const auto url = view->fileNameUrl();
    QList<QPair<QPointer<IWingPlugin>, QSharedPointer<PluginFileContext>>>
        closed;
    closed.reserve(plugins.size());
    for (auto *plugin : plugins) {
        auto owner = m_plgviewMap.find(plugin);
        Q_ASSERT(owner != m_plgviewMap.end());
        auto &contexts = owner->contexts;
        const auto found = std::find_if(
            contexts.cbegin(), contexts.cend(),
            [view](const auto &context) { return context->view == view; });
        Q_ASSERT(found != contexts.cend());
        const auto context = *found;
        contexts.erase(found);
        if (owner->currentFID == context->fid) {
            owner->currentFID = -1;
        }
        closed.append(qMakePair(QPointer<IWingPlugin>(plugin), context));
    }
    m_viewBindings.remove(view);
    for (const auto &[plugin, context] : closed) {
        if (plugin) {
            dispatchPluginFileClosedEvent(plugin, type, url, context->fid);
        }
    }
}

QSharedPointer<PluginSystem::PluginFileContext>
PluginSystem::takeHandle(IWingPlugin *plugin, int handle) {
    if (handle < 0) {
        return {};
    }
    auto owner = m_plgviewMap.find(plugin);
    if (owner == m_plgviewMap.end()) {
        return {};
    }
    auto &contexts = owner->contexts;
    const auto found = owner->findHandle(handle);
    if (found == contexts.cend()) {
        return {};
    }
    const auto context = *found;
    contexts.erase(found);
    if (owner->currentFID == handle) {
        owner->currentFID = -1;
    }
    releasePluginView(plugin, context->view);
    return context;
}

bool PluginSystem::releaseHandle(IWingPlugin *plugin, int handle) {
    const auto context = takeHandle(plugin, handle);
    if (!context || !context->view) {
        return false;
    }
    Q_ASSERT(m_win);
    const auto type = m_win->getEditorViewFileType(context->view);
    const auto url = context->view->fileNameUrl();
    dispatchPluginFileClosedEvent(plugin, type, url, handle);
    return true;
}

void PluginSystem::dispatchSelectionChangedEvent(
    const QByteArrayList &selections, bool isPreview) {
    const auto plgs =
        m_evplgs.value(IWingPlugin::RegisteredEvent::SelectionChanged);
    for (const auto &plg : plgs) {
        if (!plg || m_inactivePlugins.contains(plg.data())) {
            continue;
        }
        plg->eventSelectionChanged(selections, isPreview);
    }
}

void PluginSystem::dispatchCursorPositionChangedEvent(const QHexPosition &pos) {
    const auto plgs =
        m_evplgs.value(IWingPlugin::RegisteredEvent::CursorPositionChanged);
    if (plgs.isEmpty()) {
        return;
    }
    HexPosition position;
    position.line = pos.line;
    position.column = pos.column;
    position.lineWidth = pos.lineWidth;
    position.nibbleindex = pos.nibbleindex;
    for (const auto &plg : plgs) {
        if (!plg || m_inactivePlugins.contains(plg.data())) {
            continue;
        }
        plg->eventCursorPositionChanged(position);
    }
}

void PluginSystem::dispatchFileOpenedEvent(IWingPlugin::FileType type,
                                           const QUrl &newfileName) {
    const auto plgs = m_evplgs.value(IWingPlugin::RegisteredEvent::FileOpened);
    for (const auto &plg : plgs) {
        if (!plg || m_inactivePlugins.contains(plg.data())) {
            continue;
        }
        plg->eventPluginFile(IWingPlugin::PluginFileEvent::Opened, type,
                             newfileName, -1, {});
    }
}

void PluginSystem::dispatchFileClosedEvent(IWingPlugin::FileType type,
                                           const QUrl &fileName) {
    const auto plgs = m_evplgs.value(IWingPlugin::RegisteredEvent::FileClosed);
    for (const auto &plg : plgs) {
        if (!plg || m_inactivePlugins.contains(plg.data())) {
            continue;
        }
        plg->eventPluginFile(IWingPlugin::PluginFileEvent::Closed, type, {}, -1,
                             fileName);
    }
}

void PluginSystem::dispatchFileSavedEvent(IWingPlugin::FileType type,
                                          const QUrl &newfileName,
                                          const QUrl &oldfileName,
                                          bool isExported) {
    const auto plgs = m_evplgs.value(IWingPlugin::RegisteredEvent::FileSaved);
    const auto event = isExported ? IWingPlugin::PluginFileEvent::Exported
                                  : IWingPlugin::PluginFileEvent::Saved;
    for (const auto &plg : plgs) {
        if (!plg || m_inactivePlugins.contains(plg.data())) {
            continue;
        }
        plg->eventPluginFile(event, type, oldfileName, -1, newfileName);
    }
}

void PluginSystem::dispatchFileSwitchedEvent(const QUrl &newfileName,
                                             const QUrl &oldfileName) {
    const auto plgs =
        m_evplgs.value(IWingPlugin::RegisteredEvent::FileSwitched);
    for (const auto &plg : plgs) {
        if (!plg || m_inactivePlugins.contains(plg.data())) {
            continue;
        }
        plg->eventPluginFile(IWingPlugin::PluginFileEvent::Switched,
                             IWingPlugin::FileType::Invalid, oldfileName, -1,
                             newfileName);
    }
}

void PluginSystem::dispatchAppReadyEvent() {
    if (std::exchange(m_appReady, true)) {
        return;
    }
    const auto listeners =
        m_evplgs.value(IWingPlugin::RegisteredEvent::AppReady);
    for (const auto &plugin : listeners) {
        notifyAppReady(plugin);
    }
}

void PluginSystem::notifyAppReady(IWingPlugin *plugin) {
    if (plugin && m_loadedPlugins.contains(plugin) &&
        m_evplgs.value(IWingPlugin::RegisteredEvent::AppReady)
            .contains(plugin)) {
        plugin->eventReady();
    }
}

void PluginSystem::dispatchPluginFileOpenedEvent(IWingPlugin *plg,
                                                 IWingPlugin::FileType type,
                                                 const QUrl &fileName, int id) {
    if (m_evplgs.value(IWingPlugin::RegisteredEvent::PluginFileOpened)
            .contains(plg)) {
        plg->eventPluginFile(IWingPlugin::PluginFileEvent::PluginOpened, type,
                             fileName, id, {});
    }
}

void PluginSystem::dispatchPluginFileClosedEvent(IWingPlugin *plg,
                                                 IWingPlugin::FileType type,
                                                 const QUrl &fileName, int id) {
    if (m_evplgs.value(IWingPlugin::RegisteredEvent::PluginFileClosed)
            .contains(plg)) {
        plg->eventPluginFile(IWingPlugin::PluginFileEvent::PluginClosed, type,
                             {}, id, fileName);
    }
}

bool PluginSystem::dispatchAppClosingEvent() {
    const auto plgs = m_evplgs.value(IWingPlugin::RegisteredEvent::AppClosing);
    for (const auto &plg : plgs) {
        if (!plg || m_inactivePlugins.contains(plg.data())) {
            continue;
        }
        auto ret = plg->eventClosing();
        if (!ret) {
            if (plg) {
                Logger::warning(tr("Program shutdown canceled:") +
                                plg->pluginName() + QStringLiteral(" (") +
                                getPluginID(plg) + QStringLiteral(")"));
            }
            if (!ApplicationMode::headless()) {
                return false;
            }
        }
    }
    return true;
}

void PluginSystem::dispatchHexEditorViewPaintEvent(QPainter *painter,
                                                   QWidget *w,
                                                   HexEditorContext *palette) {
    const auto plgs =
        m_evplgs.value(IWingPlugin::RegisteredEvent::HexEditorViewPaint);
    for (const auto &plg : plgs) {
        if (!plg || m_inactivePlugins.contains(plg.data())) {
            continue;
        }
        plg->onPaintHexEditorView(painter, w, palette);
    }
}

IWingDevice *PluginSystem::ext2Device(const QString &ext) {
    const auto loaded = devices();
    auto r = std::find_if(loaded.begin(), loaded.end(), [=](IWingDevice *dev) {
        return ext.compare(getPUID(dev), Qt::CaseInsensitive) == 0;
    });
    return r == loaded.end() ? nullptr : *r;
}

void PluginSystem::installPluginAPI(lua_State *L, IWingPluginBase *plugin) {
    const QPointer<QObject> sender(plugin);
#include "plugin_forwarders.inc"
}

void PluginSystem::installAPI(lua_State *L) {
    if (L == nullptr) {
        return;
    }

#include PLUGINSYSTEM_LUAU_BINDING

    m_scriptDocumentRegistries.removeIf(
        [](const auto &entry) { return entry.value().expired(); });
    m_scriptDocumentRegistries.insert(lua_mainthread(L), scriptContexts);
}

PluginInfo PluginSystem::getPluginInfo(IWingPluginBase *plg) const {
    Q_ASSERT(plg);
    return m_pinfos.value(plg);
}

QString PluginSystem::getPluginID(IWingPluginBase *plg) const {
    Q_ASSERT(plg);
    return m_pinfos.value(plg).id;
}

ScriptPluginResult PluginSystem::startDevelopmentPlugin(
    std::shared_ptr<ScriptPluginPackage> package, LuauDebugger *debugger) {
    if (m_unloading || m_developmentSession || !package ||
        package->kind() == ScriptPluginPackage::Kind::Script) {
        return {ScriptPluginError::Initialization,
                tr("A development plugin is already loaded or the project type "
                   "is invalid."),
                {}};
    }
    auto meta = parsePluginMetadata(package->manifest());
    if (checkPluginMetadata(meta) != PluginStatus::Valid ||
        isPluginLoaded(meta.id)) {
        return {ScriptPluginError::Initialization,
                tr("Invalid plugin metadata or a plugin with this ID is "
                   "already loaded."),
                {}};
    }
    for (const auto &dependency : meta.dependencies) {
        if (!isPluginLoaded(dependency)) {
            return {
                ScriptPluginError::Initialization,
                tr("Required plugin is not loaded: %1").arg(dependency.puid),
                {}};
        }
    }
    auto session = std::make_unique<DevelopmentPluginSession>();
    if (!session->settings.isValid()) {
        return {ScriptPluginError::Initialization,
                tr("Could not create temporary plugin settings."),
                {}};
    }
    const QDir settingsDir(session->settings.path());
    const bool device = package->kind() == ScriptPluginPackage::Kind::Device;
    IWingPluginBase *plugin =
        device ? static_cast<IWingPluginBase *>(new ScriptDevicePlugin(package))
               : static_cast<IWingPluginBase *>(new ScriptPlugin(package));
    session->plugin = plugin;
    m_developmentSession = std::move(session);
    m_pinfos.insert(plugin, meta);
    const auto prepared =
        device ? static_cast<ScriptDevicePlugin *>(plugin)->prepare(debugger)
               : static_cast<ScriptPlugin *>(plugin)->prepare(debugger);
    bool accepted = false;
    if (prepared && !m_developmentSession->stopRequested) {
        retranslateMetadata(plugin, meta);
        accepted = device ? loadPlugin(static_cast<IWingDevice *>(plugin), meta,
                                       settingsDir)
                          : loadPlugin(static_cast<IWingPlugin *>(plugin), meta,
                                       settingsDir);
    }
    if (accepted && !m_developmentSession->stopRequested) {
        try {
            ScriptMachine::instance().registerPluginNamespace(plugin, meta.id);
            m_loadedPlugins.append(plugin);
            Q_EMIT sigOnDevelopmentPluginChanged();
            if (m_appReady) {
                notifyAppReady(qobject_cast<IWingPlugin *>(plugin));
            }
        } catch (const std::exception &error) {
            accepted = false;
            qWarning().noquote() << error.what();
        }
    }
    if (!accepted) {
        m_developmentSession->stopRequested = true;
    }
    // Startup callbacks may process events. Begin polling after they return.
    QTimer::singleShot(0, this, &PluginSystem::pollDevelopmentPlugin);
    return accepted
               ? ScriptPluginResult{}
               : ScriptPluginResult{
                     ScriptPluginError::Initialization,
                     prepared ? tr("Could not initialize development plugin.")
                              : prepared.message,
                     {}};
}

bool PluginSystem::hasDevelopmentPlugin() const {
    return m_developmentSession && m_developmentSession->plugin;
}

IWingPluginBase *PluginSystem::developmentPlugin() const {
    if (!hasDevelopmentPlugin()) {
        return nullptr;
    }
    auto *plugin = m_developmentSession->plugin.data();
    return m_loadedPlugins.contains(plugin) &&
                   !m_inactivePlugins.contains(plugin)
               ? plugin
               : nullptr;
}

bool PluginSystem::developmentPluginHandledServiceCall() const {
    if (!hasDevelopmentPlugin()) {
        return false;
    }
    const auto *runtime = scriptPluginRuntime(m_developmentSession->plugin);
    return runtime && runtime->hasHandledServiceCall();
}

namespace {
QList<QPointer<EditorView>> openDeviceDocuments(const QString &id) {
    QList<QPointer<EditorView>> documents;
    for (auto *view : EditorView::instances()) {
        if (view->isDocumentOpen() &&
            view->documentType() == EditorView::DocumentType::Extension &&
            view->fileNameUrl().host().compare(id, Qt::CaseInsensitive) == 0) {
            documents.append(view);
        }
    }
    return documents;
}
} // namespace

bool PluginSystem::hasDevelopmentDeviceDocuments() const {
    if (!hasDevelopmentPlugin()) {
        return false;
    }
    auto *device =
        qobject_cast<IWingDevice *>(m_developmentSession->plugin.data());
    return device && !openDeviceDocuments(getPluginID(device)).isEmpty();
}

bool PluginSystem::isDevelopmentDeviceStopping(const QString &id) const {
    if (!hasDevelopmentPlugin() || !m_developmentSession->stopRequested) {
        return false;
    }
    auto *device =
        qobject_cast<IWingDevice *>(m_developmentSession->plugin.data());
    return device && getPluginID(device).compare(id, Qt::CaseInsensitive) == 0;
}

ScriptPluginResult
PluginSystem::stopDevelopmentPlugin(bool discardDeviceDocuments) {
    if (!hasDevelopmentPlugin() || m_developmentSession->stopRequested) {
        return {};
    }
    auto *runtime = scriptPluginRuntime(m_developmentSession->plugin);
    if (hasDevelopmentDeviceDocuments() &&
        (!discardDeviceDocuments || !m_win)) {
        auto message =
            tr("Close the device documents opened by this plugin first.");
        if (runtime->isPaused()) {
            message += QLatin1Char(' ') + tr("Resume the debugger first.");
        }
        return {ScriptPluginError::Resource, message, {}};
    }
    m_developmentSession->discardDeviceDocuments = discardDeviceDocuments;
    m_developmentSession->stopRequested = true;
    runtime->requestStop();
    return {};
}

void PluginSystem::pollDevelopmentPlugin() {
    if (m_unloading || !hasDevelopmentPlugin()) {
        return;
    }
    auto *plugin = m_developmentSession->plugin.data();
    auto *runtime = scriptPluginRuntime(plugin);
    if (runtime->isExecuting() ||
        (!m_developmentSession->stopRequested && runtime->active())) {
        QTimer::singleShot(25, this, &PluginSystem::pollDevelopmentPlugin);
        return;
    }

    if (m_developmentSession->discardDeviceDocuments && m_win &&
        qobject_cast<IWingDevice *>(plugin)) {
        runtime->detachDebugger();
        const auto documents = openDeviceDocuments(getPluginID(plugin));
        for (const auto &view : documents) {
            if (view && view->isDocumentOpen()) {
                m_win->closeEditor(view, true);
            }
        }
    }

    const bool succeeded = runtime->error().isEmpty();
    if (m_loadedPlugins.contains(plugin)) {
        ScriptMachine::instance().removePluginNamespace(getPluginID(plugin));
    }
    runtime->stop();
    if (auto *ordinary = qobject_cast<IWingPlugin *>(plugin)) {
        cleanUpPluginHandles(ordinary);
    }
    m_loadedPlugins.removeAll(plugin);
    m_pinfos.remove(plugin);
    m_inactivePlugins.remove(plugin);
    m_developmentSession->plugin.clear();
    delete plugin;
    m_developmentSession.reset();
    Q_EMIT sigOnDevelopmentPluginChanged();
    Q_EMIT sigOnDevelopmentPluginStopped(succeeded);
}

void PluginSystem::removePluginEvents(IWingPlugin *plugin) {
    for (auto it = m_evplgs.begin(); it != m_evplgs.end();) {
        it->removeIf([plugin](const auto &listener) {
            return !listener || listener == plugin;
        });
        if (it->isEmpty()) {
            it = m_evplgs.erase(it);
        } else {
            ++it;
        }
    }
}

void PluginSystem::deactivatePlugin(IWingPluginBase *plugin) {
    if (!plugin || !m_pinfos.contains(plugin)) {
        return;
    }
    const bool newlyStopped = !m_inactivePlugins.contains(plugin);
    m_inactivePlugins.insert(plugin);
    if (auto *ordinary = qobject_cast<IWingPlugin *>(plugin)) {
        removePluginEvents(ordinary);
    }
    if (!m_unloading && newlyStopped) {
        deactivatePluginDependents(plugin);
    }
    detachPluginUi(plugin);
}

void PluginSystem::deactivatePluginDependents(IWingPluginBase *plugin) {
    QQueue<QString> stopped;
    stopped.enqueue(m_pinfos.value(plugin).id);
    while (!stopped.isEmpty()) {
        const auto id = stopped.dequeue();
        if (id.isEmpty()) {
            continue;
        }
        for (auto it = m_pinfos.cbegin(); it != m_pinfos.cend(); ++it) {
            if (m_inactivePlugins.contains(it.key())) {
                continue;
            }
            const auto dependent =
                std::find_if(it->dependencies.cbegin(), it->dependencies.cend(),
                             [&id](const WingHex::WingDependency &dependency) {
                                 return dependency.puid.compare(
                                            id, Qt::CaseInsensitive) == 0;
                             });
            if (dependent == it->dependencies.cend()) {
                continue;
            }
            m_inactivePlugins.insert(it.key());
            if (auto *ordinary = qobject_cast<IWingPlugin *>(it.key())) {
                removePluginEvents(ordinary);
            }
            stopped.enqueue(it->id);
            const auto reason =
                QStringLiteral("Dependency stopped: %1").arg(id);
            if (auto *runtime = scriptPluginRuntime(it.key())) {
                runtime->fail(reason);
            } else {
                // Native objects can still be referenced by editors.
                Logger::critical(tr("Native plugin [%1] requires restart: %2")
                                     .arg(it->id, reason));
            }
        }
    }
}

void PluginSystem::detachPluginUi(IWingPluginBase *plugin) {
    if (!m_win) {
        return;
    }
    const auto owner = quintptr(plugin);
    auto *viewMenu = m_win->m_toolBtneditors[MainWindow::EDITOR_WINS]->menu();
    for (auto *action : viewMenu->actions()) {
        if (action->property("__WING_SCRIPT_PLUGIN__").value<quintptr>() ==
            owner) {
            delete action;
        }
    }
    const auto ui = m_pluginUiRegistrations.take(plugin);
    for (const auto &group : ui.ribbonGroups) {
        if (group.tab && group.group) {
            group.tab->removeGroup(group.group);
        }
    }
    for (auto it = m_win->m_ribbonMaps.begin();
         it != m_win->m_ribbonMaps.end();) {
        auto *tab = it.value();
        if (tab->property("__WING_PLUGIN_TAB__").toBool() &&
            tab->groupCount() == 0) {
            m_win->m_ribbon->removeTab(tab);
            it = m_win->m_ribbonMaps.erase(it);
        } else {
            ++it;
        }
    }
    for (const auto &action : ui.actions) {
        delete action.data();
    }
    if (qobject_cast<IWingDevice *>(plugin)) {
        m_win->updateDeviceMenu();
    }
    if (auto *ordinary = qobject_cast<IWingPlugin *>(plugin)) {
        m_win->m_editorViewWidgets.remove(ordinary);
    }
    m_win->m_hexContextMenu.removeIf([owner, this](QMenu *menu) {
        if (menu->property("__WING_SCRIPT_PLUGIN__").value<quintptr>() !=
            owner) {
            return false;
        }
        menu->removeEventFilter(this);
        QObject::disconnect(menu, nullptr, this, nullptr);
        return true;
    });
    for (auto it = m_raisedw.begin(); it != m_raisedw.end();) {
        if (it.key()->property("__WING_SCRIPT_PLUGIN__").value<quintptr>() ==
            owner) {
            auto *dock = it.value();
            it = m_raisedw.erase(it);
            auto *area = dock->dockAreaWidget();
            if (area && area->dockWidgetsCount() == 1) {
                for (auto **slot :
                     {&m_win->m_leftViewArea, &m_win->m_rightViewArea,
                      &m_win->m_topViewArea, &m_win->m_bottomViewArea}) {
                    if (*slot == area) {
                        *slot = nullptr;
                    }
                }
            }
            m_win->m_dock->removeDockWidget(dock);
            dock->takeWidget();
            delete dock;
        } else {
            ++it;
        }
    }
}

void PluginSystem::registerEvents(IWingPlugin *plugin) {
    Q_ASSERT(plugin);
    using Event = IWingPlugin::RegisteredEvent;
    const auto events = plugin->registeredEvents();
    for (const auto event :
         {Event::SelectionChanged, Event::CursorPositionChanged,
          Event::FileOpened, Event::FileSaved, Event::FileSwitched,
          Event::AppReady, Event::AppClosing, Event::FileClosed,
          Event::PluginFileOpened, Event::PluginFileClosed,
          Event::HexEditorViewPaint}) {
        if (events.testFlag(event)) {
            m_evplgs[event].append(plugin);
        }
    }
}

void PluginSystem::registerHexContextMenu(IWingPlugin *plg) {
    if (!m_win) {
        return;
    }

    Q_ASSERT(plg);
    auto menu = plg->registeredHexContextMenu();
    if (menu) {
        menu->installEventFilter(this);
        m_win->m_hexContextMenu.append(menu);
        if (!m_win->m_initializing) {
            for (auto *editor : EditorView::instances()) {
                editor->registerQMenu(menu);
            }
        }
        connect(menu, &QMenu::aboutToShow, this, [this, menu, plg]() {
            auto pp = menu->property("__CONTEXT__");
            auto ptr =
                reinterpret_cast<EditorViewContext *>(pp.value<quintptr>());
            if (ptr) {
                const auto &ws = m_win->m_editorViewWidgets;
                auto r = ws.find(plg);
                if (r == ws.end()) {
                    ptr->setCurrentPluginEditorWidget({});
                } else {
                    QStringList ids;
                    ids.reserve(r->size());
                    for (const auto &c : *r) {
                        ids.append(c->id());
                    }
                    ptr->setCurrentPluginEditorWidget(ids);
                }
                plg->prepareCallEditorContext(ptr);
            }
        });
        connect(menu, &QMenu::aboutToHide, this, [this, menu, plg]() {
            auto pp = menu->property("__CONTEXT__");
            auto ptr =
                reinterpret_cast<EditorViewContext *>(pp.value<quintptr>());
            if (ptr) {
                // QAction::triggered is processed later than QMenu::aboutToHide
                // so make a delay
                QTimer::singleShot(0, plg, [plg, ptr]() {
                    plg->finishCallEditorContext(ptr);
                    ptr->setCurrentPluginEditorWidget({});
                });
            }
        });
    }
}

void PluginSystem::applyFunctionTables(QObject *plg) {
    auto plugin = qobject_cast<IWingPlugin *>(plg);
    if (plugin && !m_plgviewMap.contains(plugin)) {
        m_plgviewMap.insert(plugin, {});
        connect(plugin, &QObject::destroyed, this,
                [this, plugin] { cleanUpPluginHandles(plugin); });
    }
    CallTableEvent ev(&m_api);
    QApplication::sendEvent(plg, &ev);
}

void PluginSystem::cleanUpPluginHandles(IWingPlugin *plugin) {
    const auto documents = m_plgviewMap.take(plugin);
    removePluginEvents(plugin);
    for (const auto &context : documents.contexts) {
        releasePluginView(plugin, context->view);
    }
}

QString PluginSystem::getPUID(IWingPluginBase *p) {
    if (p) {
        return PluginSystem::instance().getPluginID(p);
    } else {
        return {};
    }
}

bool PluginSystem::isPluginLoaded(const WingDependency &d) {
    for (auto it = m_pinfos.cbegin(); it != m_pinfos.cend(); ++it) {
        const auto &info = it.value();
        if (!m_inactivePlugins.contains(it.key()) &&
            (d.version.isNull() || info.version >= d.version) &&
            info.id == d.puid) {
            return true;
        }
    }
    return false;
}

bool PluginSystem::isPluginLoaded(const QString &id) {
    for (const auto &info : std::as_const(m_pinfos)) {
        if (info.id.compare(id, Qt::CaseInsensitive) == 0) {
            return true;
        }
    }
    return false;
}

bool PluginSystem::loadPlugin(IWingPlugin *p, PluginInfo &meta,
                              const std::optional<QDir> &setdir) {
    QTranslator *pTr = nullptr;

    try {
        auto name = p->pluginName();
        if (name.trimmed().isEmpty()) {
            throw tr("Could not load the plugin: invalid plugin name.");
        }

        // dependencies had been checked

        Q_EMIT sigOnPluginLoading(name);

        pTr = LanguageManager::instance().try2LoadPluginLang(meta.id);

        applyFunctionTables(p);

        {
            std::unique_ptr<QSettings> setp(nullptr);
            if (setdir.has_value()) {
                setp = std::make_unique<QSettings>(
                    setdir->absoluteFilePath(meta.id),
                    QSettings::Format::IniFormat);
            }

            if (!p->init(setp)) {
                if (setp) {
                    setp->deleteLater();
                }
                throw tr("Could not initialize the plugin.");
            }
        }

        m_pinfos.insert(p, meta);

        Logger::info(tr("Plugin name:") + p->pluginName());
        Logger::debug(tr("Plugin author:") + meta.author);
        Logger::debug(tr("Registering plugin objects..."));

        if (m_win) {
            // ensure call only once
            registerRibbonTools(p->registeredRibbonTools(), p);
            registerPluginDockWidgets(p);
            registerHexContextMenu(p);

            {
                auto vieww = p->registeredEditorViewWidgets();
                if (!vieww.isEmpty()) {
                    if (m_win->m_initializing) {
                        m_win->m_editorViewWidgets.insert(p, vieww);
                    } else {
                        m_win->registerPluginEditorWidgets(p, vieww);
                    }
                }
            }

            registeredSettingPages(p);
        }
        registerEvents(p);

    } catch (const QString &error) {
        Logger::critical(error);
        if (pTr) {
            pTr->deleteLater();
        }
        return false;
    }
    return true;
}

bool PluginSystem::loadPlugin(IWingDevice *p, PluginInfo &meta,
                              const std::optional<QDir> &setdir) {
    QTranslator *pTr = nullptr;

    try {
        auto name = p->pluginName();
        if (name.trimmed().isEmpty()) {
            throw tr("Could not load the plugin: invalid plugin name.");
        }

        Logger::debug(tr("Device extension plugin author:") + meta.author);
        Logger::debug(tr("Registering device extension plugin objects..."));

        pTr = LanguageManager::instance().try2LoadPluginLang(meta.id);

        applyFunctionTables(p);

        {
            std::unique_ptr<QSettings> setp(nullptr);
            if (setdir.has_value()) {
                setp = std::make_unique<QSettings>(
                    setdir->absoluteFilePath(
                        qobject_cast<ScriptDevicePlugin *>(p)
                            ? meta.id
                            : QString::fromUtf8(p->metaObject()->className())),
                    QSettings::Format::IniFormat);
            }

            if (!p->init(setp)) {
                if (setp) {
                    setp->deleteLater();
                }
                throw tr("Could not initialize the device extension plugin.");
            }
        }

        m_pinfos.insert(p, meta);

        if (m_win) {
            // ok register into menu open
            auto menu =
                m_win->m_toolBtneditors[MainWindow::ToolButtonIndex::OPEN_EXT]
                    ->menu();
            auto action = m_win->newAction(
                p->supportedFileIcon(), p->supportedFileExtDisplayName(),
                [device = QPointer<IWingDevice>(p), this]() {
                    if (!device || !m_win) {
                        return;
                    }
                    const auto ext = getPluginID(device);
                    if (isDevelopmentDeviceStopping(ext)) {
                        return;
                    }
                    auto file = device->onOpenFileBegin();
                    if (!device || !m_win || isDevelopmentDeviceStopping(ext)) {
                        return;
                    }
                    if (file.isNull()) {
                        return;
                    }

                    if (file.isEmpty()) {
                        // common dialog
                        file = WingFileDialog::getOpenFileName(
                            m_win, tr("Select file"), m_win->m_lastusedpath);
                    }

                    EditorView *view = nullptr;
                    auto res = m_win->openExtFile(ext, file, &view);

                    if (res == ErrFile::AlreadyOpened) {
                        view->raise();
                    }
                    if (m_win->reportErrFileError(res, {}, {}, {})) {
                        RecentFileManager::RecentInfo info;
                        info.url = WingHex::deviceUrl(ext, file);
                        m_win->m_recentmanager->addRecentFile(info);
                    }
                });
            menu->addAction(action);
            m_win->updateDeviceMenu();
            m_pluginUiRegistrations[p].actions.append(action);
        }

    } catch (const QString &error) {
        Logger::critical(error);
        if (pTr) {
            pTr->deleteLater();
        }
        return false;
    }
    return true;
}

void PluginSystem::registerPluginDockWidgets(IWingPluginBase *p) {
    if (!m_win) {
        return;
    }

    const auto dockWidgets = p->registeredDockWidgets();
    if (!dockWidgets.isEmpty()) {
        for (const auto &info : dockWidgets) {
            auto widgetName = info.widgetName.trimmed();
            auto displayName = info.displayName.trimmed();
            if (displayName.isEmpty()) {
                displayName = widgetName;
            }
            if (widgetName.isEmpty()) {
                Logger::warning(tr("Empty dock widget name:") +
                                QStringLiteral("{ ") + p->pluginName() +
                                QStringLiteral(" }"));
                continue;
            }

            auto inch = std::find_if_not(
                widgetName.begin(), widgetName.end(),
                [](const QChar &ch) { return ch.isLetterOrNumber(); });
            if (inch != widgetName.end()) {
                Logger::warning(tr("Invalid dock widget name:") +
                                QStringLiteral("{ ") + p->pluginName() +
                                QStringLiteral(" } ") + widgetName);
                continue;
            }

            if (info.widget == nullptr) {
                Logger::warning(
                    tr("Invalid empty dock widget:") + QStringLiteral("{ ") +
                    p->pluginName() + QStringLiteral(" } ") + widgetName +
                    QStringLiteral(" ( ") + displayName + QStringLiteral(" )"));
                continue;
            }

            auto dw =
                m_win->buildDockWidget(m_win->m_dock, widgetName, displayName,
                                       info.widget, MainWindow::PLUGIN_VIEWS);
            m_raisedw.insert(info.widget, dw);

            switch (info.area) {
            case Qt::LeftDockWidgetArea: {
                if (m_win->m_leftViewArea == nullptr) {
                    m_win->m_leftViewArea = m_win->m_dock->addDockWidget(
                        ads::LeftDockWidgetArea, dw);
                } else {
                    m_win->m_leftViewArea = m_win->m_dock->addDockWidget(
                        ads::CenterDockWidgetArea, dw, m_win->m_leftViewArea);
                }
            } break;
            case Qt::RightDockWidgetArea:
                m_win->m_dock->addDockWidget(ads::CenterDockWidgetArea, dw,
                                             m_win->m_rightViewArea);
                break;
            case Qt::TopDockWidgetArea: {
                if (m_win->m_topViewArea == nullptr) {
                    m_win->m_topViewArea = m_win->m_dock->addDockWidget(
                        ads::LeftDockWidgetArea, dw);
                } else {
                    m_win->m_topViewArea = m_win->m_dock->addDockWidget(
                        ads::CenterDockWidgetArea, dw, m_win->m_topViewArea);
                }
            } break;
            case Qt::BottomDockWidgetArea:
                m_win->m_dock->addDockWidget(ads::CenterDockWidgetArea, dw,
                                             m_win->m_bottomViewArea);
                break;
            case Qt::DockWidgetArea_Mask:
            case Qt::NoDockWidgetArea:
                m_win->m_dock->addDockWidget(ads::CenterDockWidgetArea, dw,
                                             m_win->m_rightViewArea);
                dw->hide();
                break;
            }
        }
    }
}

void PluginSystem::registerRibbonTools(
    const QList<WingRibbonToolBoxInfo> &tools, IWingPluginBase *owner) {
    if (!m_win) {
        return;
    }

    for (const auto &item : tools) {
        auto *tab = m_win->m_ribbonMaps.value(item.catagory);
        for (const auto &group : item.toolboxs) {
            if (group.tools.isEmpty()) {
                continue;
            }
            if (!tab) {
                tab = new RibbonTabContent;
                tab->setProperty("__WING_PLUGIN_TAB__", true);
                m_win->m_ribbon->addTab(tab, item.displayName);
                m_win->m_ribbonMaps.insert(item.catagory, tab);
            }
            auto *ribbonGroup = tab->addGroup(group.name);
            m_pluginUiRegistrations[owner].ribbonGroups.append(
                {tab, ribbonGroup});
            for (const auto &tool : group.tools) {
                ribbonGroup->addButton(tool);
            }
        }
    }
}

void PluginSystem::registeredSettingPages(IWingPlugin *p) {
    if (!m_win) {
        return;
    }

    Q_ASSERT(p);
    const auto pages = p->registeredSettingPages();
    if (!pages.isEmpty()) {
        for (const auto &page : pages) {
            page->setProperty("__PLG__", quintptr(p));
            page->installEventFilter(this);
        }
        for (const auto &page : pages) {
            m_win->registerPluginSettingPage(p, page);
        }
    }
}

bool PluginSystem::checkThreadAff() {
    if (QThread::currentThread() != qApp->thread()) {
        qWarning("Operation is not allowed outside the GUI thread");
        return false;
    }
    return true;
}

QString PluginSystem::packLogMessage(const char *header, const QString &msg) {
    return QStringLiteral("{") + QString::fromUtf8(header) +
           QStringLiteral("} ") + msg;
}

PluginSystem &PluginSystem::instance() {
    static PluginSystem ins;
    return ins;
}

void PluginSystem::setMainWindow(MainWindow *win) { m_win = win; }

QWidget *PluginSystem::mainWindow() const { return m_win; }

void PluginSystem::loadAllPlugins() {
    Q_ASSERT(m_win || !ApplicationMode::hasMainWindow());

    auto &set = SettingManager::instance();
    bool enableSet = set.enablePlugin();

    auto disAll =
        qEnvironmentVariableBool("WINGHEX_DISABLE_PLUGIN_SYSTEM", false);
    auto marcoEnabled = !disAll;

    m_enabledExtIDs = set.enabledExtPlugins();
    m_enabledDevIDs = set.enabledDevPlugins();

    if (enableSet) {
        if (marcoEnabled) {
            constexpr bool enabled =
#ifdef QT_DEBUG
                false
#else
                true
#endif
                ;

            if (enabled &&
                qEnvironmentVariableBool("WINGHEX_CERT_SKIP", false)) {
                if (ApplicationMode::headless()) {
                    Logger::critical(tr("Certificate bypass requires "
                                        "interactive confirmation"));
                    throw CrashCode::PluginSetting;
                }
                if (WingMessageBox::critical(
                        m_win, qAppName(),
                        tr("Skipping certificate verification is dangerous. "
                           "Are you sure you want to continue?"),
                        QMessageBox::Yes | QMessageBox::No) ==
                    QMessageBox::No) {
                    throw CrashCode::PluginSetting;
                }
            }
            bool enabledrv = true, enableplg = true;
            auto disdrv =
                qEnvironmentVariableBool("WINGHEX_DISABLE_EXTDRV", false);
            if (disdrv) {
                enabledrv = false;
            }

            auto displg =
                qEnvironmentVariableBool("WINGHEX_DISABLE_PLUGIN", false);
            if (displg || !set.enablePlugin()) {
                enableplg = false;
            }

            if (Utilities::isRoot()) {
                auto dis = qEnvironmentVariableBool(
                    "WINGHEX_DISALLOW_ROOT_PLUGIN", true);
                if (dis || !set.enablePlgInRoot()) {
                    enableplg = false;
                }
            }

            PluginLoader(*this, enabledrv, enableplg).load();
            Logger::info(tr("Plugins loaded!"));
        }
    }

    m_curLoadingPlg.clear();
}

void PluginSystem::destory() {
    QDir udir(Utilities::getAppDataPath());
    auto plgset = QStringLiteral("plgset");
    if (!udir.exists(plgset)) {
        udir.mkdir(plgset);
    }
    m_unloading = true; // marked as unloading and disable cache

    while (!m_loadedPlugins.isEmpty()) {
        auto *plugin = m_loadedPlugins.last();
        const bool device = qobject_cast<IWingDevice *>(plugin);
        QDir directory(Utilities::getAppDataPath());
        const auto folder =
            device ? QStringLiteral("drvset") : QStringLiteral("plgset");
        std::unique_ptr<QSettings> settings;
        if (directory.mkpath(folder) && directory.cd(folder)) {
            settings = std::make_unique<QSettings>(
                directory.filePath(
                    device && !qobject_cast<ScriptDevicePlugin *>(plugin)
                        ? QString::fromUtf8(plugin->metaObject()->className())
                        : m_pinfos.value(plugin).id),
                QSettings::IniFormat);
        }
        try {
            plugin->unload(settings);
        } catch (...) {
            qWarning("Plugin threw during unload");
        }
        m_loadedPlugins.removeLast();
        m_pinfos.remove(plugin);
        delete plugin;
    }
    m_inactivePlugins.clear();
    m_appReady = false;
}

EditorView *PluginSystem::pluginCurrentEditor(IWingPlugin *plugin) const {
    if (!plugin) {
        return nullptr;
    }
    const auto owner = m_plgviewMap.constFind(plugin);
    if (owner == m_plgviewMap.cend() || owner->currentFID < 0) {
        return m_win ? m_win->currentEditor() : nullptr;
    }
    const auto found = owner->findHandle(owner->currentFID);
    return found != owner->contexts.cend() ? (*found)->view.data() : nullptr;
}

QUndoCommand *PluginSystem::currentUndoCmd(EditorView *view) {
    const auto binding = m_viewBindings.constFind(view);
    if (binding != m_viewBindings.cend() && !binding->undoStackPlg.isEmpty()) {
        return binding->undoStackPlg.last().first;
    }
    return nullptr;
}

QSharedPointer<PluginSystem::PluginFileContext>
PluginSystem::pluginContextById(IWingPlugin *plugin, int handle) const {
    if (!plugin || handle < 0) {
        return {};
    }
    const auto owner = m_plgviewMap.constFind(plugin);
    if (owner == m_plgviewMap.cend()) {
        return {};
    }
    const auto found = owner->findHandle(handle);
    return found != owner->contexts.cend()
               ? *found
               : QSharedPointer<PluginFileContext>();
}

QSharedPointer<PluginSystem::PluginFileContext>
PluginSystem::currentPluginContext(IWingPlugin *plugin) const {
    if (!plugin) {
        return {};
    }
    const auto owner = m_plgviewMap.constFind(plugin);
    if (owner == m_plgviewMap.cend() || owner->currentFID < 0) {
        return {};
    }
    const auto found = owner->findHandle(owner->currentFID);
    Q_ASSERT(found != owner->contexts.cend());
    return *found;
}

int PluginSystem::closeFileHandle(const QObject *sender, int handle) {
    if (!checkThreadAff()) {
        return ErrFile::NotAllowedInNoneGUIThread;
    }
    auto *plugin = checkPluginAndReport(sender, __func__);
    if (!plugin) {
        return ErrFile::Error;
    }
    return releaseHandle(plugin, handle) ? ErrFile::Success : ErrFile::NotExist;
}

DocumentInfo PluginSystem::documentInfo(const QObject *sender, int handle) {
    DocumentInfo info;
    if (handle < 0) {
        return info;
    }
    auto plg = checkPluginAndReport(sender, __func__);
    auto view = handle2EditorView(plg, handle);
    if (!view || view->isClosed()) {
        return info;
    }
    info.fileNameUrl = view->fileNameUrl();
    if (!view->workSpaceName().isEmpty()) {
        info.workSpaceName = view->workSpaceName();
    }
    info.documentType = view->documentType();
    info.isSaved = view->isSaved();
    info.isReadOnly = view->isReadOnly(this);
    return info;
}
