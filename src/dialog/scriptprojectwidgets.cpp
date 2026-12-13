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

#include "scriptprojectwidgets.h"
#include "ui_scriptprojectwidgets.h"

#include <algorithm>
#include <utility>

#include <QAction>
#include <QCompleter>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QDir>
#include <QDirIterator>
#include <QFileDialog>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QMap>
#include <QMessageBox>
#include <QSizePolicy>
#include <QStandardItemModel>
#include <QStyle>
#include <QTableWidget>
#include <QVersionNumber>
#include <QtConcurrent>

#include "class/application/uiservices.h"
#include "class/file/fileutilities.h"
#include "class/security/wingcert.h"
#include "class/settings/thememanager.h"
#include "luau/runtime/scriptfile.h"
#include "model/scriptfilesystemmodel.h"
#include "utilities.h"

namespace {
void showDependencyError(QLineEdit &editor, const QString &error) {
    auto *warning = editor.actions().constFirst();
    warning->setVisible(!error.isEmpty());
    warning->setToolTip(error);
    editor.setToolTip(error);
    editor.setAccessibleDescription(error);
}

QFileInfoList projectEntryScripts(const QString &root) {
    QFileInfoList scripts;
    QDirIterator files(root, QDir::Files | QDir::Readable | QDir::Hidden,
                       QDirIterator::Subdirectories);
    while (files.hasNext()) {
        const auto path = files.next();
        if (ScriptFiles::kind(path) == ScriptFiles::Kind::Source &&
            FileUtilities::containsPath(root, path)) {
            auto info = files.fileInfo();
            info.stat();
            scripts.append(info);
        }
    }
    std::sort(scripts.begin(), scripts.end(),
              [](const QFileInfo &left, const QFileInfo &right) {
                  return left.filePath().compare(right.filePath(),
                                                 Qt::CaseInsensitive) < 0;
              });
    return scripts;
}

QString pathToolTip(const QFileInfo &info) {
    const auto path = QDir::toNativeSeparators(info.absoluteFilePath());
    QString tip = QStringLiteral("<p>%1</p>").arg(path.toHtmlEscaped());
    if (!info.exists()) {
        return tip + QStringLiteral("<p>%1</p>")
                         .arg(ProjectDialog::tr("Path does not exist")
                                  .toHtmlEscaped());
    }
    const QLocale locale;
    if (info.isFile()) {
        tip += QStringLiteral("<p>%1</p>")
                   .arg(locale.formattedDataSize(info.size()).toHtmlEscaped());
    }
    const auto modified =
        locale.toString(info.lastModified(), QLocale::ShortFormat);
    if (!modified.isEmpty()) {
        tip += QStringLiteral("<p>%1</p>")
                   .arg(ProjectDialog::tr("Last modified: %1")
                            .arg(modified)
                            .toHtmlEscaped());
    }
    return tip;
}
} // namespace

BundleTextBrowser::BundleTextBrowser(QWidget *parent) : QTextBrowser(parent) {}

QVariant BundleTextBrowser::loadResource(int, const QUrl &) { return {}; }

ProjectDialog::ProjectDialog(const ScriptProject &project, QWidget *parent)
    : FramelessDialogBase(parent), ui(std::make_unique<Ui::ProjectDialog>()),
      m_project(project) {
    auto *content = new QWidget(this);
    ui->setupUi(content);
    content->setWindowIcon(ThemeManager::instance().standardIcon(
        ThemeManager::StandardIcon::ScriptSettings));
    ui->location->setText(QDir::toNativeSeparators(project.path));
    ui->location->setCursorPosition(0);
    ui->location->setToolTip(ui->location->text());
    for (const auto &[key, edit] :
         {qMakePair("name", ui->name), qMakePair("id", ui->id),
          qMakePair("version", ui->version), qMakePair("author", ui->author),
          qMakePair("homepage", ui->homepage),
          qMakePair("description", ui->description),
          qMakePair("icon", ui->icon), qMakePair("readme", ui->readme),
          qMakePair("license", ui->license), qMakePair("entry", ui->entry)}) {
        const auto field = QString::fromLatin1(key);
        edit->setText(m_project.metadata.value(field).toString());
        m_fields.insert(field, edit);
    }
    ui->kind->setItemData(0, QStringLiteral("script"));
    ui->kind->setItemData(1, QStringLiteral("plugin"));
    ui->kind->setItemData(2, QStringLiteral("device"));
    ui->kind->setCurrentIndex(ui->kind->findData(project.kind));
    connectResourceField(ui->icon, ui->iconBrowse, tr("All files (*)"));
    connectResourceField(ui->readme, ui->readmeBrowse,
                         tr("Documents (*.md *.txt);;All files (*)"));
    connectResourceField(ui->license, ui->licenseBrowse, tr("All files (*)"));
    setupEntryField(ui->entry, ui->chooseEntry);
    setupPathList(ui->scripts, ui->scriptsAdd, ui->scriptsRemove,
                  project.scripts, false);
    setupPathList(ui->resources, ui->resourcesAdd, ui->resourcesRemove,
                  project.resources, true);
    ui->optimization->setCurrentIndex(project.options.optimizationLevel);
    ui->debug->setCurrentIndex(project.options.debugLevel);
    ui->packageMode->setCurrentIndex(project.packageBytecode ? 1 : 0);
    setupCertificateField();
    setupDependencies();

    connect(ui->buttons, &QDialogButtonBox::accepted, this,
            &ProjectDialog::accept);
    connect(ui->buttons, &QDialogButtonBox::rejected, this,
            &ProjectDialog::reject);
    buildUpContent(content);
    resize(680, 480);
    Utilities::moveToCenter(this);
}

ProjectDialog::~ProjectDialog() = default;

void ProjectDialog::accept() {
    if (!updateDependencyValidation()) {
        ui->tabs->setCurrentWidget(ui->dependenciesTab);
        return;
    }
    for (auto it = m_fields.begin(); it != m_fields.end(); ++it) {
        m_project.metadata.insert(it.key(), it.value()->text().trimmed());
    }
    const auto certificate = ui->certificate->currentText().trimmed();
    const auto certificateIndex = ui->certificate->findText(certificate);
    m_project.metadata.insert(
        QStringLiteral("certificate"),
        certificateIndex < 0
            ? certificate
            : ui->certificate->itemData(certificateIndex).toString());
    if (m_project.metadata.value(QStringLiteral("id")).toString().isEmpty() ||
        m_project.metadata.value(QStringLiteral("name")).toString().isEmpty()) {
        QMessageBox::critical(this, tr("Project properties"),
                              tr("Project ID and name are required."));
        return;
    }
    m_project.kind = ui->kind->currentData().toString();
    if (m_project.kind != QStringLiteral("script")) {
        saveDependencies();
    }
    m_project.entry = m_fields.value(QStringLiteral("entry"))->text().trimmed();
    m_project.resources = paths(ui->resources);
    m_project.scripts = paths(ui->scripts);
    m_project.options.optimizationLevel = ui->optimization->currentIndex();
    m_project.options.debugLevel = ui->debug->currentIndex();
    m_project.packageBytecode = ui->packageMode->currentIndex() == 1;
    auto normalized = ScriptBuild::normalizeProject(m_project);
    if (!normalized) {
        QMessageBox::critical(this, tr("Project properties"),
                              normalized.message);
        return;
    }
    const auto &entry = normalized.project.entry;
    const auto entryPath = FileUtilities::filePath(m_project.root, entry);
    const bool existingProject = FileUtilities::isFile(m_project.path);
    if (!FileUtilities::containsPath(m_project.root, entryPath) ||
        QFileInfo(entryPath).isDir() ||
        (existingProject &&
         FileUtilities::readableFile(m_project.root, entry).isEmpty())) {
        QMessageBox::warning(this, tr("Project properties"),
                             tr("Choose an entry script inside the project."));
        m_fields.value(QStringLiteral("entry"))->setFocus();
        return;
    }
    m_project = std::move(normalized.project);
    FramelessDialogBase::accept();
}

ScriptProject ProjectDialog::project() const { return m_project; }

bool ProjectDialog::eventFilter(QObject *object, QEvent *event) {
    if (event->type() == QEvent::FocusIn) {
        auto *table = ui->dependencies;
        const auto rowCount = table->rowCount();
        for (int row = 0; row < rowCount; ++row) {
            if (table->cellWidget(row, 0) == object) {
                table->setCurrentCell(row, 0);
                break;
            }
            if (table->cellWidget(row, 1) == object) {
                table->setCurrentCell(row, 1);
                break;
            }
        }
    }
    return FramelessDialogBase::eventFilter(object, event);
}

void ProjectDialog::setupDependencies() {
    auto errorSizePolicy = ui->dependencyError->sizePolicy();
    errorSizePolicy.setRetainSizeWhenHidden(true);
    ui->dependencyError->setSizePolicy(errorSizePolicy);
    ui->dependencies->horizontalHeader()->setSectionResizeMode(
        QHeaderView::Stretch);
    const auto dependencies =
        m_project.metadata.value(QStringLiteral("Dependencies")).toArray();
    for (const auto &dependency : dependencies) {
        if (dependency.isString()) {
            const auto text = dependency.toString();
            appendDependency(text.section(':', 0, 0).trimmed(),
                             text.section(':', 1).trimmed());
        } else if (dependency.isObject()) {
            const auto object = dependency.toObject();
            appendDependency(
                object.value(QStringLiteral("Id")).toString().trimmed(),
                object.value(QStringLiteral("Version")).toString().trimmed());
        }
    }
    connect(ui->kind, &QComboBox::currentIndexChanged, this,
            &ProjectDialog::updateDependenciesTab);
    connect(ui->dependencies, &QTableWidget::currentCellChanged, this,
            &ProjectDialog::updateRemoveDependency);
    connect(ui->addDependency, &QPushButton::clicked, this,
            &ProjectDialog::addDependency);
    connect(ui->removeDependency, &QPushButton::clicked, this,
            &ProjectDialog::removeDependency);
    updateDependenciesTab();
    updateRemoveDependency();
}

void ProjectDialog::updateDependenciesTab() {
    ui->tabs->setTabVisible(ui->tabs->indexOf(ui->dependenciesTab),
                            ui->kind->currentData() !=
                                QStringLiteral("script"));
    updateDependencyValidation();
}

void ProjectDialog::updateRemoveDependency() {
    ui->removeDependency->setEnabled(ui->dependencies->currentRow() >= 0);
}

void ProjectDialog::addDependency() {
    auto *table = ui->dependencies;
    const auto row = table->rowCount();
    appendDependency({}, {});
    table->setCurrentCell(row, 0);
    table->cellWidget(row, 0)->setFocus();
    updateDependencyValidation();
}

void ProjectDialog::removeDependency() {
    auto *table = ui->dependencies;
    const auto row = table->currentRow();
    if (row >= 0) {
        table->removeRow(row);
        updateDependencyValidation();
    }
}

void ProjectDialog::appendDependency(const QString &id,
                                     const QString &version) {
    auto *table = ui->dependencies;
    const auto row = table->rowCount();
    table->insertRow(row);
    const auto warning = table->style()->standardIcon(
        QStyle::SP_MessageBoxWarning, nullptr, table);
    auto column = 0;
    for (const auto &value : {id, version}) {
        auto *editor = new QLineEdit(value, table);
        editor->setAccessibleName(table->horizontalHeaderItem(column)->text());
        editor->addAction(warning, QLineEdit::TrailingPosition)
            ->setVisible(false);
        table->setCellWidget(row, column, editor);
        editor->installEventFilter(this);
        connect(editor, &QLineEdit::textChanged, this,
                &ProjectDialog::updateDependencyValidation);
        ++column;
    }
}

bool ProjectDialog::updateDependencyValidation() {
    auto *table = ui->dependencies;
    const auto rowCount = ui->kind->currentData() == QStringLiteral("script")
                              ? 0
                              : table->rowCount();
    const auto idError = tr("Enter a valid plugin ID");
    const auto versionError = tr("Enter a numeric version such as 1.2.0");
    bool valid = true;
    for (int row = 0; row < rowCount; ++row) {
        auto *idEditor = static_cast<QLineEdit *>(table->cellWidget(row, 0));
        auto *versionEditor =
            static_cast<QLineEdit *>(table->cellWidget(row, 1));
        const auto id = idEditor->text().trimmed();
        const auto version = versionEditor->text().trimmed();
        qsizetype suffixIndex = 0;
        const bool validId = Utilities::isValidPluginId(id);
        const bool validVersion =
            version.isEmpty() ||
            (!QVersionNumber::fromString(version, &suffixIndex).isNull() &&
             suffixIndex == version.size());
        showDependencyError(*idEditor, validId ? QString() : idError);
        showDependencyError(*versionEditor,
                            validVersion ? QString() : versionError);
        valid = valid && validId && validVersion;
    }
    ui->dependencyError->setVisible(!valid);
    ui->buttons->button(QDialogButtonBox::Ok)->setEnabled(valid);
    return valid;
}

void ProjectDialog::saveDependencies() {
    auto *table = ui->dependencies;
    QJsonArray dependencies;
    const auto rowCount = table->rowCount();
    for (int row = 0; row < rowCount; ++row) {
        const auto *idEditor =
            static_cast<QLineEdit *>(table->cellWidget(row, 0));
        const auto *versionEditor =
            static_cast<QLineEdit *>(table->cellWidget(row, 1));
        const auto id = idEditor->text().trimmed();
        const auto version = versionEditor->text().trimmed();
        QJsonObject dependency{{QStringLiteral("Id"), id}};
        if (!version.isEmpty()) {
            dependency.insert(QStringLiteral("Version"), version);
        }
        dependencies.append(dependency);
    }
    const auto key = QStringLiteral("Dependencies");
    if (dependencies.isEmpty()) {
        m_project.metadata.remove(key);
    } else {
        m_project.metadata.insert(key, dependencies);
    }
}

void ProjectDialog::connectResourceField(QLineEdit *edit, QPushButton *browse,
                                         const QString &filter) {
    connect(browse, &QPushButton::clicked, this, [this, edit, browse, filter] {
        const auto current =
            FileUtilities::filePath(m_project.root, edit->text());
        const auto file = QFileDialog::getOpenFileName(
            this, browse->accessibleName(), current, filter, nullptr,
            fileDialogOptions());
        const auto relative = projectPath(file);
        if (!relative.isEmpty()) {
            edit->setText(relative);
        }
    });
}

void ProjectDialog::setupEntryField(QLineEdit *edit, QPushButton *browse) {
    edit->setText(m_project.entry);
    auto *completer = new QCompleter(edit);
    auto *scripts = new QStandardItemModel(completer);
    completer->setModel(scripts);
    completer->setCaseSensitivity(Qt::CaseInsensitive);
    completer->setFilterMode(Qt::MatchContains);
    edit->setCompleter(completer);

    browse->setText({});
    browse->setIcon(style()->standardIcon(QStyle::SP_ArrowDown));
    browse->setAccessibleName(tr("Show project scripts"));
    browse->setToolTip(browse->accessibleName());
    browse->setEnabled(false);
    connect(browse, &QPushButton::clicked, completer, [edit, completer] {
        edit->setFocus();
        completer->setCompletionPrefix({});
        completer->complete();
    });

    auto *search = new QFutureWatcher<QFileInfoList>(completer);
    connect(
        search, &QFutureWatcher<QFileInfoList>::finished, browse,
        [scripts, search, browse, root = m_project.root] {
            auto &theme = ThemeManager::instance();
            const auto files = search->result();
            for (const auto &file : files) {
                auto *item = new QStandardItem(
                    theme.standardIcon(ScriptFileSystemModel::fileIcon(file)),
                    FileUtilities::relativeFilePath(root, file.filePath()));
                item->setToolTip(pathToolTip(file));
                scripts->appendRow(item);
            }
            browse->setEnabled(!files.isEmpty());
            search->deleteLater();
        });
    search->setFuture(QtConcurrent::run(projectEntryScripts, m_project.root));
}

void ProjectDialog::setupCertificateField() {
    ui->certificate->addItem(tr("None"), QString());

    QMap<QString, QString> choices;
    const auto certificates = WingCert::instance().certificates();
    for (auto it = certificates.cbegin(); it != certificates.cend(); ++it) {
        const auto &certificate = it.key();
        const auto fingerprint =
            QString::fromLatin1(WingCert::fingerPrint(certificate).toHex());
        choices.insert(QStringLiteral("%1 [%2]").arg(
                           certificate.subjectDisplayName(), fingerprint),
                       fingerprint);
    }
    for (auto it = choices.cbegin(); it != choices.cend(); ++it) {
        ui->certificate->addItem(it.key(), it.value());
    }

    const auto fingerprint =
        m_project.metadata.value(QStringLiteral("certificate")).toString();
    const auto index = ui->certificate->findData(fingerprint.toLower());
    if (index < 0) {
        ui->certificate->setEditText(fingerprint);
    } else {
        ui->certificate->setCurrentIndex(index);
    }
}

void ProjectDialog::setupPathList(QListWidget *list, QPushButton *add,
                                  QPushButton *remove,
                                  const QStringList &values, bool directories) {
    for (const auto &value : values) {
        addPathItem(list, value, directories);
    }
    connect(list, &QListWidget::itemSelectionChanged, remove, [list, remove] {
        remove->setEnabled(!list->selectedItems().isEmpty());
    });
    connect(remove, &QPushButton::clicked, list,
            [list] { qDeleteAll(list->selectedItems()); });
    connect(add, &QPushButton::clicked, this,
            [this, list, directories] { addPaths(list, directories); });
}

void ProjectDialog::addPaths(QListWidget *list, bool directories) {
    const auto files =
        directories
            ? QStringList{QFileDialog::getExistingDirectory(
                  this, tr("Resource directories"), m_project.root,
                  fileDialogOptions(QFileDialog::ShowDirsOnly))}
            : QFileDialog::getOpenFileNames(this, tr("Explicit scripts"),
                                            m_project.root,
                                            tr("Luau source (*.luau *.lua)"),
                                            nullptr, fileDialogOptions());
    for (const auto &file : files) {
        const auto relative = projectPath(file);
        if (!relative.isEmpty() &&
            list->findItems(relative, Qt::MatchExactly).isEmpty()) {
            addPathItem(list, relative, directories);
        }
    }
}

void ProjectDialog::addPathItem(QListWidget *list, const QString &relative,
                                bool directory) {
    const QFileInfo file(FileUtilities::filePath(m_project.root, relative));
    const auto icon = directory
                          ? ThemeManager::StandardIcon::ScriptProjectFolder
                          : ScriptFileSystemModel::fileIcon(file);
    auto *item = new QListWidgetItem(
        ThemeManager::instance().standardIcon(icon), relative, list);
    item->setToolTip(pathToolTip(file));
}

QString ProjectDialog::projectPath(const QString &path) {
    if (path.isEmpty()) {
        return {};
    }
    const auto canonical = FileUtilities::canonicalFilePath(path);
    if (canonical.isEmpty() || canonical == m_project.root ||
        !FileUtilities::containsPath(m_project.root, canonical)) {
        QMessageBox::warning(
            this, tr("Project properties"),
            tr("Choose a file or directory inside the project."));
        return {};
    }
    return FileUtilities::relativeFilePath(m_project.root, canonical);
}

QStringList ProjectDialog::paths(const QListWidget *list) {
    QStringList values;
    for (int row = 0; row < list->count(); ++row) {
        values.append(list->item(row)->text());
    }
    return values;
}
