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

#include "pluginsettingdialog.h"
#include "ui_pluginsettingdialog.h"

#include <QDesktopServices>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QTextCursor>
#include <QTextDocument>

#include "class/file/showinshell.h"
#include "class/plugin/pluginsystem.h"
#include "class/security/wingcert.h"
#include "class/settings/settingmanager.h"
#include "class/settings/thememanager.h"
#include "control/common/eventfilter.h"
#include "dialog/scriptprojectdialog.h"
#include "luau/plugin/scriptplugin.h"
#include "utilities.h"

namespace {
enum ItemRole {
    PluginInfoRole = Qt::UserRole,
    PluginNameRole,
    PluginCommentRole,
    DependencyIndexRole,
    DevelopmentRole
};

constexpr auto CertificateRole = Qt::UserRole;

QString detailField(const QString &label, const QString &value) {
    if (value.isEmpty()) {
        return {};
    }
    return QStringLiteral("<tr><td valign='top'><b>%1</b></td><td>%2</td></tr>")
        .arg(label.toHtmlEscaped(), value);
}

QString detailLink(const QUrl &url, const QString &text,
                   const QString &tooltip = {}) {
    return QStringLiteral("<a href='%1' title='%2'>%3</a>")
        .arg(QString::fromLatin1(url.toEncoded()).toHtmlEscaped(),
             tooltip.toHtmlEscaped(), text.toHtmlEscaped());
}

QString certificateDetails(const QByteArray &id) {
    if (id.isEmpty()) {
        return {};
    }

    auto &certificates = WingCert::instance();
    const auto certificate = certificates.cert(id);
    const auto subject = certificate.subjectDisplayName();
    if (certificates.isSysCert(certificate)) {
        return detailLink(QUrl(QStringLiteral("cert:/")), subject);
    }

    const auto file = certificates.certLocation(certificate);
    if (file.exists()) {
        return detailLink(QUrl::fromLocalFile(file.absoluteFilePath()),
                          file.fileName(), subject);
    }
    return QString::fromLatin1(id.toHex().toUpper());
}

QString formatDependencies(const QList<WingHex::WingDependency> &dependencies) {
    QStringList entries;
    for (const auto &entry : dependencies) {
        const auto name = entry.puid.toHtmlEscaped();
        entries.append(
            entry.version.isNull()
                ? name
                : QStringLiteral("%1 (%2)").arg(
                      name, entry.version.toString().toHtmlEscaped()));
    }
    return entries.join(QStringLiteral("<br>"));
}

bool isCheckable(const QListWidgetItem *item) {
    return item && item->flags().testFlag(Qt::ItemIsUserCheckable);
}

void resetList(QListWidget &list, const ChangedStringList &changes) {
    const QSignalBlocker blocker(&list);
    for (int row = 0; row < list.count(); ++row) {
        auto *item = list.item(row);
        if (isCheckable(item)) {
            const auto info = item->data(PluginInfoRole).value<PluginInfo>();
            item->setCheckState(
                changes.containChanges(info.id) ? Qt::Checked : Qt::Unchecked);
        }
    }
}

void setDependencyStyle(QListWidget &list, const QList<int> &rows,
                        bool highlighted, bool prerequisite) {
    for (const auto row : rows) {
        if (auto *item = list.item(row)) {
            auto font = item->font();
            font.setBold(highlighted);
            if (prerequisite) {
                font.setUnderline(highlighted);
            } else {
                font.setItalic(highlighted);
            }
            item->setFont(font);
        }
    }
}

QListWidgetItem *loadedPluginItem(IWingPluginBase &plugin,
                                  const PluginInfo &info,
                                  const QIcon &fallback) {
    const auto name = plugin.pluginName();
    const auto icon = plugin.pluginIcon();
    auto *item = new QListWidgetItem(icon.isNull() ? fallback : icon, name);
    item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
    item->setCheckState(Qt::Checked);
    item->setData(PluginInfoRole, QVariant::fromValue(info));
    item->setData(PluginNameRole, name);
    item->setData(PluginCommentRole, plugin.pluginComment());
    return item;
}

QListWidgetItem *blockedPluginItem(PluginSystem::PluginStatus status,
                                   const PluginInfo &info, const QIcon &icon) {
    auto *item = new QListWidgetItem(icon, info.id);
    item->setData(PluginInfoRole, QVariant::fromValue(info));
    const bool checkable = status == PluginSystem::PluginStatus::Blocked;
    auto flags = item->flags();
    flags.setFlag(Qt::ItemIsUserCheckable, checkable);
    item->setFlags(flags);
    if (checkable) {
        item->setCheckState(Qt::Unchecked);
    } else if (status == PluginSystem::PluginStatus::InvalidPlugin) {
        auto font = item->font();
        font.setStrikeOut(true);
        item->setFont(font);
    }
    return item;
}
} // namespace

PluginSettingDialog::PluginSettingDialog(QWidget *parent)
    : WingHex::SettingPage(parent), ui(new Ui::PluginSettingDialog) {
    ui->setupUi(this);
    auto &theme = ThemeManager::instance();
    ui->tabWidget->setTabIcon(
        ui->tabWidget->indexOf(ui->tabPluginInfo),
        theme.standardIcon(ThemeManager::StandardIcon::Plugin));
    ui->tabWidget->setTabIcon(
        ui->tabWidget->indexOf(ui->tabDevInfo),
        theme.standardIcon(ThemeManager::StandardIcon::Device));
    ui->tabWidget->setTabIcon(
        ui->tabWidget->indexOf(ui->tabCert),
        theme.standardIcon(ThemeManager::StandardIcon::CertificateFile));

    Utilities::addSpecialMark(ui->cbEnablePlugin);
    Utilities::addSpecialMark(ui->cbEnablePluginRoot);

    reload();

    auto &pluginSystem = PluginSystem::instance();
    populatePluginLists(pluginSystem);

    auto *settings = &SettingManager::instance();
    connect(ui->cbEnablePlugin, &QCheckBox::toggled, settings,
            &SettingManager::setEnablePlugin);
    connect(ui->cbEnablePlugin, &QCheckBox::toggled, this,
            &PluginSettingDialog::reload);
    connect(ui->cbEnablePlugin, &QCheckBox::toggled, this,
            &PluginSettingDialog::optionNeedRestartChanged);
    connect(ui->cbEnablePluginRoot, &QCheckBox::toggled, settings,
            &SettingManager::setEnablePlgInRoot);
    connect(ui->cbEnablePluginRoot, &QCheckBox::toggled, this,
            &PluginSettingDialog::optionNeedRestartChanged);

    connect(ui->plglist, &QListWidget::itemChanged, this,
            &PluginSettingDialog::onPluginCheckChanged);
    connect(ui->devlist, &QListWidget::itemChanged, this,
            &PluginSettingDialog::onDeviceCheckChanged);
    connect(ui->plglist, &QListWidget::currentItemChanged, this,
            &PluginSettingDialog::onPluginSelectionChanged);
    connect(ui->devlist, &QListWidget::currentItemChanged, this,
            &PluginSettingDialog::onDeviceSelectionChanged);
    connect(ui->btnplgSave, &QPushButton::clicked, this,
            &PluginSettingDialog::savePlugins);
    connect(ui->btndevSave, &QPushButton::clicked, this,
            &PluginSettingDialog::saveDevices);

    connect(ui->txtc, &QTextBrowser::anchorClicked, this,
            &PluginSettingDialog::onAnchorClicked);
    connect(ui->txtd, &QTextBrowser::anchorClicked, this,
            &PluginSettingDialog::onAnchorClicked);

    auto cicon = theme.standardIcon(ThemeManager::StandardIcon::Certificate);
    auto &ct = WingCert::instance();
    for (auto &&[c, loc] : ct.certificates().asKeyValueRange()) {
        auto name = c.subjectDisplayName();
        bool s = ct.isSysCert(c);
        if (!s) {
            name += QStringLiteral(" (") + loc.fileName() + ')';
        }
        auto lwi = new QListWidgetItem(cicon, name);
        lwi->setData(CertificateRole, QVariant::fromValue(c));
        if (s) {
            m_sysCertItem = lwi;
        }
        if (!ct.isValidFingerPrint(c)) {
            auto font = lwi->font();
            font.setItalic(true);
            font.setBold(true);
            font.setStrikeOut(true);
            lwi->setFont(font);
        }
        ui->certlist->addItem(lwi);
    }

    connect(ui->certlist, &QListWidget::currentItemChanged, this,
            &PluginSettingDialog::showCertificate);
    auto *filter = new EventFilter(QEvent::EnabledChange, this);
    connect(filter, &EventFilter::sigOnEventTriggered, this,
            &PluginSettingDialog::updateSaveTabTitle);
    ui->btnplgSave->installEventFilter(filter);
    ui->btndevSave->installEventFilter(filter);

    resetChangedList();

    createPluginStandardMenu(ui->plglist);
    createPluginStandardMenu(ui->devlist);
    connect(&pluginSystem, &PluginSystem::sigOnDevelopmentPluginChanged, this,
            &PluginSettingDialog::updateDevelopmentPlugin);
    updateDevelopmentPlugin();
}

void PluginSettingDialog::showCertificate(const QListWidgetItem *item) {
    if (!item) {
        ui->txtcert->clear();
        return;
    }
    ui->txtcert->setText(
        item->data(CertificateRole).value<QSslCertificate>().toText());
}

void PluginSettingDialog::updateSaveTabTitle(QObject *sender) {
    const bool plugin = sender == ui->btnplgSave;
    const auto *button = plugin ? ui->btnplgSave : ui->btndevSave;
    const auto *tab = plugin ? ui->tabPluginInfo : ui->tabDevInfo;
    auto title =
        plugin ? tr("Plugin information") : tr("Device extension information");
    if (button->isEnabled()) {
        title += QStringLiteral(" *");
    }
    ui->tabWidget->setTabText(ui->tabWidget->indexOf(tab), title);
}

void PluginSettingDialog::populatePluginLists(PluginSystem &pluginSystem) {
    const auto dependencies = pluginSystem.generatePluginsDepMap();
    m_host = dependencies.host;
    m_dep = dependencies.dep;
    using Icon = ThemeManager::StandardIcon;
    auto &theme = ThemeManager::instance();
    const auto *development = pluginSystem.developmentPlugin();
    ui->plglist->clear();
    const auto pluginIcon = theme.standardIcon(Icon::Plugin);
    for (auto &&plugin : pluginSystem.plugins()) {
        if (plugin == development) {
            continue;
        }
        auto *item = loadedPluginItem(
            *plugin, pluginSystem.getPluginInfo(plugin), pluginIcon);
        item->setData(DependencyIndexRole, ui->plglist->count());
        ui->plglist->addItem(item);
    }

    const auto blockedIcon = theme.standardIcon(Icon::PluginDisabled);
    for (const auto &[status, info] : pluginSystem.blockedPlugins()) {
        auto *item = blockedPluginItem(status, info, blockedIcon);
        item->setData(DependencyIndexRole, ui->plglist->count());
        ui->plglist->addItem(item);
    }

    ui->devlist->clear();
    const auto deviceIcon = theme.standardIcon(Icon::Device);
    for (auto &&device : pluginSystem.devices()) {
        if (device != development) {
            ui->devlist->addItem(loadedPluginItem(
                *device, pluginSystem.getPluginInfo(device), deviceIcon));
        }
    }
    const auto blockedDeviceIcon = theme.standardIcon(Icon::DeviceDisabled);
    for (auto &&[status, info] : pluginSystem.blockedDevPlugins()) {
        ui->devlist->addItem(
            blockedPluginItem(status, info, blockedDeviceIcon));
    }
}

PluginSettingDialog::~PluginSettingDialog() { delete ui; }

void PluginSettingDialog::reload() {
    const auto &settings = SettingManager::instance();
    const bool systemConfigurable = SettingManager::canConfigurePluginSystem();
    const bool systemChecked = systemConfigurable && settings.enablePlugin();
    const bool adminConfigurable =
        systemChecked && SettingManager::canConfigureAdminPlugins();

    const QSignalBlocker pluginsBlocker(ui->cbEnablePlugin);
    const QSignalBlocker adminBlocker(ui->cbEnablePluginRoot);
    ui->cbEnablePlugin->setChecked(systemChecked);
    ui->cbEnablePlugin->setEnabled(systemConfigurable);
    ui->cbEnablePluginRoot->setChecked(adminConfigurable &&
                                       settings.enablePlgInRoot());
    ui->cbEnablePluginRoot->setEnabled(adminConfigurable);
    ui->tabWidget->setTabEnabled(ui->tabWidget->indexOf(ui->tabPluginInfo),
                                 SettingManager::canConfigurePlugins());
    ui->tabWidget->setTabEnabled(
        ui->tabWidget->indexOf(ui->tabDevInfo),
        SettingManager::canConfigureDeviceExtensions());
}

QIcon PluginSettingDialog::categoryIcon() const {
    return ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::Plugin);
}

QString PluginSettingDialog::name() const { return tr("Plugin"); }

QString PluginSettingDialog::id() const { return PageId; }

bool PluginSettingDialog::containUnsavedChanges() const {
    return ui->btndevSave->isEnabled() || ui->btnplgSave->isEnabled();
}

void PluginSettingDialog::highlightUnsavedChange() {
    if (ui->btnplgSave->isEnabled()) {
        ui->tabWidget->setCurrentWidget(ui->tabPluginInfo);
    } else if (ui->btndevSave->isEnabled()) {
        ui->tabWidget->setCurrentWidget(ui->tabDevInfo);
    }
}

void PluginSettingDialog::discard() {
    resetChangedList();
    resetUIChanged();
}

void PluginSettingDialog::restore() {
    SettingManager::instance().reset(SettingManager::Setting::Plugin);
    reload();
}

void PluginSettingDialog::createPluginStandardMenu(QListWidget *widget) {
    widget->setSelectionMode(QListWidget::ExtendedSelection);
    widget->setContextMenuPolicy(Qt::ActionsContextMenu);
    widget->addAction(tr("Enable selected"), widget, [widget]() {
        const auto sels = widget->selectedItems();
        for (const auto &item : sels) {
            auto flags = item->flags();
            if (flags.testFlag(Qt::ItemIsUserCheckable)) {
                item->setCheckState(Qt::Checked);
            }
        }
    });
    widget->addAction(tr("Disable selected"), widget, [widget]() {
        const auto sels = widget->selectedItems();
        for (const auto &item : sels) {
            auto flags = item->flags();
            if (flags.testFlag(Qt::ItemIsUserCheckable)) {
                item->setCheckState(Qt::Unchecked);
            }
        }
    });
    auto a = new QAction(widget);
    a->setSeparator(true);
    widget->addAction(a);
    widget->addAction(tr("Select all"), widget, &QListWidget::selectAll);
    widget->addAction(tr("Clear selection"), widget,
                      &QListWidget::clearSelection);
    a = new QAction(widget);
    a->setSeparator(true);
    widget->addAction(a);
    widget->addAction(tr("Discard changes"), this,
                      &PluginSettingDialog::discard);
}

void PluginSettingDialog::resetChangedList() {
    auto &set = SettingManager::instance();
    m_plgChanged.setContents(set.enabledExtPlugins());
    m_devChanged.setContents(set.enabledDevPlugins());
}

void PluginSettingDialog::resetUIChanged() {
    resetList(*ui->plglist, m_plgChanged);
    resetList(*ui->devlist, m_devChanged);
    ui->btnplgSave->setEnabled(false);
    ui->btndevSave->setEnabled(false);
}

void PluginSettingDialog::onPluginCheckChanged(QListWidgetItem *item) {
    if (!isCheckable(item) || item->checkState() == Qt::PartiallyChecked) {
        return;
    }
    const auto state = item->checkState();
    const auto row = item->data(DependencyIndexRole).toInt();
    const auto &dependencies = state == Qt::Checked ? m_host : m_dep;
    if (row >= 0 && row < dependencies.size()) {
        for (const auto index : dependencies.at(row)) {
            auto *dependency = ui->plglist->item(index);
            if (isCheckable(dependency)) {
                dependency->setCheckState(state);
            }
        }
    }
    recordCheckChange(*item, m_plgChanged, *ui->btnplgSave);
}

void PluginSettingDialog::onDeviceCheckChanged(QListWidgetItem *item) {
    if (isCheckable(item) && item->checkState() != Qt::PartiallyChecked) {
        recordCheckChange(*item, m_devChanged, *ui->btndevSave);
    }
}

void PluginSettingDialog::recordCheckChange(const QListWidgetItem &item,
                                            ChangedStringList &changes,
                                            QPushButton &saveButton) {
    const auto info = item.data(PluginInfoRole).value<PluginInfo>();
    if (item.checkState() == Qt::Checked) {
        changes.pushAddItem(info.id);
    } else {
        changes.pushRemoveItem(info.id);
    }
    saveButton.setEnabled(changes.containChanges());
}

void PluginSettingDialog::onPluginSelectionChanged(QListWidgetItem *current,
                                                   QListWidgetItem *previous) {
    const QSignalBlocker blocker(ui->plglist);
    highlightDependencies(previous, false);
    showPluginDetails(current, ui->plglist, ui->txtc);
    highlightDependencies(current, true);
}

void PluginSettingDialog::onDeviceSelectionChanged(QListWidgetItem *current) {
    showPluginDetails(current, ui->devlist, ui->txtd);
}

void PluginSettingDialog::highlightDependencies(const QListWidgetItem *item,
                                                bool highlighted) {
    if (!item) {
        return;
    }
    bool valid = false;
    const auto row = item->data(DependencyIndexRole).toInt(&valid);
    if (valid && row >= 0 && row < m_host.size() && row < m_dep.size()) {
        setDependencyStyle(*ui->plglist, m_host.at(row), highlighted, true);
        setDependencyStyle(*ui->plglist, m_dep.at(row), highlighted, false);
    }
}

void PluginSettingDialog::showPluginDetails(const QListWidgetItem *item,
                                            QListWidget *list,
                                            QTextBrowser *details) {
    if (!item) {
        details->clear();
        return;
    }
    const auto info = item->data(PluginInfoRole).value<PluginInfo>();
    const auto name = item->data(PluginNameRole).toString();
    const auto comment = item->data(PluginCommentRole).toString();
    const auto *bundle = bundleFor(list);

    const auto title = (name.isEmpty() ? info.id : name).toHtmlEscaped();
    const auto icon = item->icon().pixmap(28, 28);
    const QUrl iconUrl(QStringLiteral("wing-plugin-icon:current"));
    details->document()->addResource(QTextDocument::ImageResource, iconUrl,
                                     icon);
    const auto image =
        icon.isNull()
            ? QString()
            : QStringLiteral("<img src='wing-plugin-icon:current'> &nbsp;");

    auto html =
        QStringLiteral("<h3 style='margin-top:0px;margin-bottom:4px'>%1%2</h3>"
                       "<table cellspacing='5'>")
            .arg(image, title);
    html += detailField(tr("Version"), info.version.toString().toHtmlEscaped());
    html += detailField(tr("ID"), info.id.toHtmlEscaped());
    html += detailField(tr("Author"), info.author.toHtmlEscaped());
    html += detailField(tr("Vendor"), info.vendor.toHtmlEscaped());
    html += detailField(tr("License"), info.license.toHtmlEscaped());
    if (!info.url.isEmpty()) {
        const QUrl url(info.url);
        html +=
            detailField(tr("URL"), url.isValid() ? detailLink(url, info.url)
                                                 : info.url.toHtmlEscaped());
    }
    html += detailField(tr("Cert ID"), certificateDetails(info.certID));
    if (item->data(DevelopmentRole).toBool()) {
        html += detailField(tr("Source"),
                            tr("Development project").toHtmlEscaped());
    } else if (bundle) {
        html += detailField(tr("Source"), tr("Script bundle").toHtmlEscaped());
    }
    html +=
        detailField(tr("Dependencies"), formatDependencies(info.dependencies));
    html += QStringLiteral("</table>");

    if (bundle) {
        html +=
            ScriptProjectDialog::bundleInfoHtml(*bundle, info.id, info.author);
    }
    if (!comment.isEmpty()) {
        auto escapedComment = comment.toHtmlEscaped();
        escapedComment.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
        escapedComment.replace(QLatin1Char('\n'), QStringLiteral("<br>"));
        html += QStringLiteral(
                    "<p style='margin-top:8px;margin-bottom:2px'><b>%1</b></p>"
                    "<p style='margin-top:0px'>%2</p>")
                    .arg(tr("Comment").toHtmlEscaped(), escapedComment);
    }

    details->setHtml(html);
    details->moveCursor(QTextCursor::Start);
    details->verticalScrollBar()->setValue(0);
}

void PluginSettingDialog::savePlugins() {
    SettingManager::instance().setEnabledExtPlugins(m_plgChanged.getContents());
    m_plgChanged.clear();
    ui->btnplgSave->setEnabled(false);
    Q_EMIT optionNeedRestartChanged();
}

void PluginSettingDialog::saveDevices() {
    SettingManager::instance().setEnabledDevPlugins(m_devChanged.getContents());
    m_devChanged.clear();
    ui->btndevSave->setEnabled(false);
    Q_EMIT optionNeedRestartChanged();
}

void PluginSettingDialog::onAnchorClicked(const QUrl &url) {
    if (url.scheme() == QStringLiteral("bundle")) {
        const auto *list = sender() == ui->txtd ? ui->devlist : ui->plglist;
        if (const auto *bundle = bundleFor(list)) {
            ScriptProjectDialog::showBundleDocument(*bundle, url.host(), this);
        }
        return;
    }
    if (url.isLocalFile()) {
        auto f = url.toLocalFile();
        if (!f.isEmpty()) {
            ShowInShell::showInGraphicalShell(this, f, false);
        }
    } else {
        if (url.scheme() == QLatin1String("cert")) {
            ui->tabWidget->setCurrentWidget(ui->tabCert);
            if (m_sysCertItem) {
                ui->certlist->setCurrentItem(m_sysCertItem);
            }
        } else {
            QDesktopServices::openUrl(url);
        }
    }
}

void PluginSettingDialog::updateDevelopmentPlugin() {
    for (auto *list : {ui->plglist, ui->devlist}) {
        for (int row = list->count() - 1; row >= 0; --row) {
            if (list->item(row)->data(DevelopmentRole).toBool()) {
                delete list->takeItem(row);
            }
        }
    }
    auto &plugins = PluginSystem::instance();
    auto *plugin = plugins.developmentPlugin();
    if (!plugin) {
        return;
    }
    const bool device = qobject_cast<IWingDevice *>(plugin);
    const auto name = plugin->pluginName();
    auto icon = plugin->pluginIcon();
    if (icon.isNull()) {
        using Icon = ThemeManager::StandardIcon;
        icon = ThemeManager::instance().standardIcon(device ? Icon::Device
                                                            : Icon::Plugin);
    }
    auto *item = new QListWidgetItem(icon, name + QStringLiteral(" · ") +
                                               tr("Debugging"));
    item->setFlags(item->flags() & ~Qt::ItemIsUserCheckable);
    item->setData(DevelopmentRole, true);
    item->setData(PluginInfoRole,
                  QVariant::fromValue(plugins.getPluginInfo(plugin)));
    item->setData(PluginNameRole, name);
    item->setData(PluginCommentRole, plugin->pluginComment());
    (device ? ui->devlist : ui->plglist)->addItem(item);
}

const ScriptPluginPackage *
PluginSettingDialog::bundleFor(const QListWidget *list) const {
    const auto *item = list->currentItem();
    if (!item) {
        return nullptr;
    }
    const auto id = item->data(PluginInfoRole).value<PluginInfo>().id;
    auto &plugins = PluginSystem::instance();
    if (list == ui->plglist) {
        for (auto &&plugin : plugins.plugins()) {
            if (plugins.getPluginID(plugin) == id) {
                const auto *script = qobject_cast<ScriptPlugin *>(plugin);
                return script ? &script->runtime()->package() : nullptr;
            }
        }
    } else {
        for (auto &&plugin : plugins.devices()) {
            if (plugins.getPluginID(plugin) == id) {
                const auto *script = qobject_cast<ScriptDevicePlugin *>(plugin);
                return script ? &script->runtime()->package() : nullptr;
            }
        }
    }
    return nullptr;
}
