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

#include "pluginloader.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QPluginLoader>
#include <QScopeGuard>

#ifdef Q_OS_WIN
#include <qt_windows.h>
#endif

#include "class/application/logger.h"
#include "class/file/fileutilities.h"
#include "class/security/wingcert.h"
#include "class/settings/settingmanager.h"
#include "luau/plugin/scriptplugin.h"
#include "luau/runtime/scriptfile.h"
#include "utilities.h"

namespace {
#ifdef Q_OS_WIN
class PluginLoadGuard {
public:
    explicit PluginLoadGuard(const QFileInfo &file) {
        const auto dependencyPath = FileUtilities::filePath(
            file.absoluteFilePath(), file.baseName() + QLatin1String("Dep"));
        if (QFileInfo(dependencyPath).isDir()) {
            m_cookie = AddDllDirectory(
                reinterpret_cast<PCWSTR>(dependencyPath.utf16()));
        }
    }

    ~PluginLoadGuard() {
        if (m_cookie) {
            RemoveDllDirectory(m_cookie);
        }
    }

private:
    Q_DISABLE_COPY_MOVE(PluginLoadGuard)
    DLL_DIRECTORY_COOKIE m_cookie = nullptr;
};
#endif
} // namespace

struct PluginLoader::Candidate {
    QFileInfo file;
    PluginInfo meta;
    bool device = false;
    bool processed = false;
    std::shared_ptr<ScriptPluginPackage> script;
    std::unique_ptr<QPluginLoader> native;
};

PluginLoader::PluginLoader(PluginSystem &system, bool devices, bool plugins)
    : m_system(system), m_devices(devices), m_plugins(plugins) {}

PluginLoader::~PluginLoader() = default;

void PluginLoader::block(const Candidate &candidate,
                         PluginSystem::PluginStatus status) {
    (candidate.device ? m_system.m_blkdevs : m_system.m_blkplgs)
        .append({status, candidate.meta});
}

void PluginLoader::discover(bool device) {
    const auto folder =
        device ? QStringLiteral("devdrv") : QStringLiteral("plugin");
    const QString suffix =
        QStringLiteral("*") +
        ScriptFiles::suffix(device ? ScriptFiles::Kind::DeviceBundle
                                   : ScriptFiles::Kind::PluginBundle);
    for (const auto &root : {QCoreApplication::applicationDirPath(),
                             Utilities::getAppDataPath()}) {
        const auto directory = FileUtilities::filePath(root, folder);
        const auto files = FileUtilities::directoryEntries(
            directory, QDir::Files | QDir::Readable | QDir::NoSymLinks,
            {suffix});
        for (const auto &file : files) {
            auto candidate = std::make_unique<Candidate>();
            candidate->file = file;
            candidate->device = device;
            candidate->meta = {file.baseName(), -1};
            QFile content(file.absoluteFilePath());
            if (!content.open(QIODevice::ReadOnly)) {
                block(*candidate, PluginSystem::PluginStatus::InvalidPlugin);
                continue;
            }
            const bool archive =
                ScriptPluginPackage::hasZipSignature(content.peek(2));
            content.close();
            if (archive) {
                candidate->script = std::make_shared<ScriptPluginPackage>();
                const auto loaded =
                    candidate->script->load(file.absoluteFilePath());
                if (!loaded) {
                    qCritical().noquote() << file.fileName() << loaded.message;
                    block(*candidate,
                          PluginSystem::PluginStatus::InvalidPlugin);
                    continue;
                }
                candidate->meta = m_system.parsePluginMetadata(
                    candidate->script->manifest(), true);
            } else {
#ifdef Q_OS_UNIX
                if (!file.isExecutable()) {
                    block(*candidate,
                          PluginSystem::PluginStatus::InvalidPlugin);
                    continue;
                }
#endif
                candidate->native =
                    std::make_unique<QPluginLoader>(file.absoluteFilePath());
                const auto metadata = candidate->native->metaData().value(
                    QStringLiteral("MetaData"));
                if (metadata.isUndefined()) {
                    block(*candidate,
                          PluginSystem::PluginStatus::InvalidPlugin);
                    continue;
                }
                candidate->meta =
                    m_system.parsePluginMetadata(metadata.toObject(), false);
            }
            if (validate(*candidate)) {
                m_candidates.push_back(std::move(candidate));
            }
        }
    }
}

bool PluginLoader::validate(Candidate &candidate) {
    const auto status = m_system.checkPluginMetadata(candidate.meta);
    if (status != PluginSystem::PluginStatus::Valid) {
        block(candidate, status);
        return false;
    }
    if (!candidate.script && WingCert::requiresCertificate(candidate.file) &&
        !WingCert::instance().verify(candidate.file, candidate.meta.certID)) {
        block(candidate, PluginSystem::PluginStatus::CertNotPassed);
        return false;
    }
    const auto &enabled =
        candidate.device ? m_system.m_enabledDevIDs : m_system.m_enabledExtIDs;
    if (!enabled.contains(candidate.meta.id)) {
        block(candidate, PluginSystem::PluginStatus::Blocked);
        return false;
    }
    return true;
}

void PluginLoader::rejectDuplicates() {
    QHash<QString, int> counts;
    for (const auto &candidate : m_candidates) {
        ++counts[candidate->meta.id.toCaseFolded()];
    }
    for (auto &candidate : m_candidates) {
        if (counts.value(candidate->meta.id.toCaseFolded()) > 1 ||
            m_system.isPluginLoaded(candidate->meta.id)) {
            candidate->processed = true;
            block(*candidate, PluginSystem::PluginStatus::DupID);
        }
    }
}

bool PluginLoader::dependenciesReady(const Candidate &candidate) const {
    for (const auto &dependency : candidate.meta.dependencies) {
        if (!m_system.isPluginLoaded(dependency)) {
            return false;
        }
    }
    return true;
}

template <class Adapter>
IWingPluginBase *PluginLoader::prepareAdapter(Candidate &candidate) {
    auto adapter = std::make_unique<Adapter>(candidate.script);
    m_system.m_pinfos.insert(adapter.get(), candidate.meta);
    const auto prepared = adapter->prepare();
    if (!prepared) {
        qCritical().noquote() << candidate.meta.id << prepared.message;
        auto *object = adapter.get();
        m_system.m_pinfos.remove(object);
        adapter.reset();
        m_system.m_inactivePlugins.remove(object);
        return nullptr;
    }
    return adapter.release();
}

void PluginLoader::loadCandidate(Candidate &candidate) {
#ifdef Q_OS_WIN
    PluginLoadGuard guard(candidate.file);
#endif
    m_system.m_curLoadingPlg = candidate.file.fileName();
    const auto clearLoading =
        qScopeGuard([this] { m_system.m_curLoadingPlg.clear(); });
    IWingPluginBase *object = nullptr;
    if (candidate.script) {
        object = candidate.device
                     ? prepareAdapter<ScriptDevicePlugin>(candidate)
                     : prepareAdapter<ScriptPlugin>(candidate);
    } else {
        auto *instance = candidate.native->instance();
        object = candidate.device ? static_cast<IWingPluginBase *>(
                                        qobject_cast<IWingDevice *>(instance))
                                  : static_cast<IWingPluginBase *>(
                                        qobject_cast<IWingPlugin *>(instance));
    }
    QDir settings(Utilities::getAppDataPath());
    const auto folder =
        candidate.device ? QStringLiteral("drvset") : QStringLiteral("plgset");
    const auto directory = settings.mkpath(folder) && settings.cd(folder)
                               ? std::make_optional(settings)
                               : std::nullopt;
    bool accepted = false;
    if (object) {
        m_system.m_pinfos.insert(object, candidate.meta);
        m_system.retranslateMetadata(object, candidate.meta);
        accepted = candidate.device
                       ? m_system.loadPlugin(static_cast<IWingDevice *>(object),
                                             candidate.meta, directory)
                       : m_system.loadPlugin(static_cast<IWingPlugin *>(object),
                                             candidate.meta, directory);
    }
    if (accepted) {
        m_system.m_loadedPlugins.append(object);
        if (candidate.native) {
            candidate.native->setLoadHints(QLibrary::PreventUnloadHint);
        }
    } else {
        Logger::critical(
            PluginSystem::tr("Plugin [%1] initialization failed: %2")
                .arg(candidate.meta.id, candidate.file.fileName()));
        block(candidate, PluginSystem::PluginStatus::InitFailed);
        m_system.m_pinfos.remove(object);
        if (candidate.script) {
            delete object;
            m_system.m_inactivePlugins.remove(object);
        }
    }
}

void PluginLoader::persistEnabledPlugins() {
    auto &settings = SettingManager::instance();
    QStringList ordinary, devices;
    for (auto &plugin : m_system.plugins()) {
        ordinary.append(m_system.m_pinfos.value(plugin).id);
    }
    for (auto &device : m_system.devices()) {
        devices.append(m_system.m_pinfos.value(device).id);
    }
    if (m_plugins) {
        settings.setEnabledExtPlugins(ordinary);
    }
    if (m_devices) {
        settings.setEnabledDevPlugins(devices);
    }
}

void PluginLoader::load() {
    if (m_devices) {
        discover(true);
    }
    if (m_plugins) {
        discover(false);
    }
    rejectDuplicates();
    bool progress;
    do {
        progress = false;
        for (auto &candidate : m_candidates) {
            if (candidate->processed || !dependenciesReady(*candidate)) {
                continue;
            }
            candidate->processed = true;
            progress = true;
            loadCandidate(*candidate);
        }
    } while (progress);
    for (const auto &candidate : m_candidates) {
        if (!candidate->processed) {
            block(*candidate, PluginSystem::PluginStatus::LackDependencies);
        }
    }
    persistEnabledPlugins();
    m_system.printErrorSummary(m_system.m_blkplgs);
    m_system.printErrorSummary(m_system.m_blkdevs);
}
