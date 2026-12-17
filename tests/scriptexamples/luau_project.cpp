// Copyright (C) 2026 WingSummer SPDX-License-Identifier: AGPL-3.0-only
#include <cstdio>
#include <stdexcept>

#include <QAction>
#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <QToolButton>

#include "WingPlugin/settingpage.h"

#include "class/plugin/pluginhostservices.h"
#include "class/settings/languagemanager.h"
#include "class/settings/settingmanager.h"
#include "dialog/colorpickerdialog.h"
#include "luau/plugin/scriptplugin.h"

namespace {
void require(bool condition, const char *message) {
    if (!condition) {
        throw std::runtime_error(message);
    }
}

std::shared_ptr<ScriptPluginPackage> loadPackage(const QString &path) {
    auto package = std::make_shared<ScriptPluginPackage>();
    const auto loaded = package->load(path);
    require(bool(loaded), qPrintable(loaded.message));
    return package;
}

struct ExampleText {
    QString pluginName;
    QString inspect;
    QString inspector;
    QString statistics;
};

ExampleText exampleText(const QString &locale) {
    if (locale == QStringLiteral("zh_CN")) {
        return {QStringLiteral("Luau 字节统计"), QStringLiteral("检查样本"),
                QStringLiteral("字节统计"), QStringLiteral("4 字节")};
    }
    if (locale == QStringLiteral("zh_TW")) {
        return {QStringLiteral("Luau 位元組統計"), QStringLiteral("檢查樣本"),
                QStringLiteral("位元組統計"), QStringLiteral("4 位元組")};
    }
    return {QStringLiteral("Luau Byte Summary"),
            QStringLiteral("Inspect sample"), QStringLiteral("Byte summary"),
            QStringLiteral("4 bytes")};
}

void verifyVariant(const QString &root, const QString &variant,
                   const ExampleText &text, const QDir &settingsRoot) {
    ScriptPlugin ordinary(loadPackage(QDir(root).filePath(
        QStringLiteral("summary-") + variant + QStringLiteral(".wingplg"))));
    ScriptDevicePlugin device(loadPackage(QDir(root).filePath(
        QStringLiteral("memory-") + variant + QStringLiteral(".wingdrv"))));
    const auto prepared = ordinary.prepare();
    require(bool(prepared), qPrintable(prepared.message));
    const auto devicePrepared = device.prepare();
    require(bool(devicePrepared), qPrintable(devicePrepared.message));
    auto settings = std::make_unique<QSettings>(
        settingsRoot.filePath(variant + QStringLiteral(".ini")),
        QSettings::IniFormat);
    require(ordinary.pluginName() == text.pluginName,
            "Example did not localize its display name");
    require(ordinary.init(settings), qPrintable(ordinary.runtime()->error()));
    require(device.init(settings), qPrintable(device.runtime()->error()));
    PluginHostServices services(true);
    ordinary.onRegisterHostService(services);
    const auto events = services.events;
    require(events.testFlag(WingHex::IWingPlugin::RegisteredEvent::AppReady) &&
                events.testFlag(
                    WingHex::IWingPlugin::RegisteredEvent::HexEditorViewPaint),
            "Example event subscriptions are missing");
    ordinary.eventReady();
    QApplication::processEvents();
    QVariant ready;
    require(ordinary.runtime()->invokeExport("ready", {}, ready) &&
                ready.toBool(),
            "Example did not handle AppReady");
    const auto docks = services.dockWidgets;
    const auto pages = services.settingPages;
    const auto views = services.editorViewWidgets;
    auto *menu = services.hexContextMenu;
    require(docks.size() == 1 && pages.size() == 2 && views.size() == 1 &&
                menu && menu->actions().size() == 2,
            "Example UI registration failed");
    require(pages.front()->showInRibbon() && !pages.back()->showInRibbon() &&
                !pages.front()->categoryIcon().isNull() &&
                views.front().creator &&
                !views.front().creator->icon().isNull(),
            "Setting page placement or icon failed");

    auto *option =
        pages.front()->findChild<QCheckBox *>("LuauSummarySettingsOption");
    auto *save =
        pages.front()->findChild<QPushButton *>("LuauSummarySettingsSave");
    require(option && save && !option->isChecked(),
            "Setting did not restore its default");
    option->click();
    require(pages.front()->containUnsavedChanges(),
            "Setting change went untracked");
    pages.front()->discard();
    require(!option->isChecked(), "Setting discard did not restore the value");
    option->click();
    save->click();
    require(!pages.front()->containUnsavedChanges() &&
                settings->value(QStringLiteral("mark_editor")).toBool(),
            "Setting did not save the value");

    auto *view = views.front().creator->create(nullptr);
    require(view, "Could not create notes view");
    auto *notes = view->findChild<QLineEdit *>("LuauSummaryNotes");
    require(notes, "Missing notes input");
    view->loadState("saved note");
    require(notes->text() == QStringLiteral("saved note") &&
                !view->hasUnsavedState(),
            "View state did not restore");
    notes->setText(QStringLiteral("new note"));
    require(view->hasUnsavedState() && view->saveState() == "new note",
            "View did not report changed state");
    view->setSaved();
    require(!view->hasUnsavedState(), "View did not acknowledge the save");
    delete view;

    QImage canvas(300, 40, QImage::Format_ARGB32_Premultiplied);
    canvas.fill(Qt::transparent);
    const auto blank = canvas.copy();
    QWidget target;
    {
        QPainter painter(&canvas);
        ordinary.onPaintHexEditorView(&painter, &target, nullptr);
    }
    require(canvas != blank, "Paint event did not draw the label");
    const auto ribbon = services.ribbonTools;
    require(ribbon.size() == 2 &&
                ribbon.first().catagory == QStringLiteral("Plugin") &&
                ribbon.last().catagory ==
                    QStringLiteral("LuauProjectExample") &&
                ribbon.first().toolboxs.size() == 1 &&
                ribbon.first().toolboxs.first().tools.size() == 1,
            "Example ribbon registration failed");
    auto button = ribbon.first().toolboxs.first().tools.first();
    require(button && !button->icon().pixmap(32, 32).isNull() &&
                button->text() == text.inspect &&
                button->shortcut() ==
                    QKeySequence(QStringLiteral("Ctrl+Alt+I")),
            "Example button, icon, or shortcut is missing");
    button->click();
    QApplication::processEvents();
    QVariant result;
    require(ordinary.runtime()->invokeExport("click_count", {}, result) &&
                result.toInt() == 1,
            "Example button callback failed");
    QPointer<QDialog> inspector;
    for (auto *widget : QApplication::topLevelWidgets()) {
        if (widget->objectName() == QStringLiteral("LuauSummaryInspector")) {
            inspector = qobject_cast<QDialog *>(widget);
            break;
        }
    }
    require(
        inspector && inspector->isVisible() &&
            inspector->windowTitle() == text.inspector &&
            button->text() == text.inspect,
        "Inspect did not open a localized window with a stable Ribbon label");
    const auto *output =
        inspector->findChild<QPlainTextEdit *>("LuauSummaryOutput");
    require(output && output->toPlainText().contains(text.statistics),
            "Inspect window did not display localized byte statistics");
    auto *bundle = inspector->findChild<QPushButton *>("LuauSummaryBundle");
    require(bundle, "Missing bundle inspector action");
    bundle->click();
    const auto bundleDetails = output->toPlainText();
    require(bundleDetails.startsWith(QStringLiteral(
                "summary (LuauProjectSummaryExample)\n\nassets/LICENSE\n\n")) &&
                bundleDetails.contains(QStringLiteral("BSD 3-Clause License")),
            "Bundle inspector did not show metadata, the resource list, and "
            "license text");
    auto *message = inspector->findChild<QPushButton *>("LuauSummaryMessage");
    require(message, "Missing message dialog action");
    bool messageOpened = false;
    QTimer::singleShot(0, inspector, [&] {
        for (auto *widget : QApplication::topLevelWidgets()) {
            if (auto *box = qobject_cast<QDialog *>(widget);
                box && box != inspector && box->isVisible()) {
                messageOpened = true;
                QPainter painter(&canvas);
                ordinary.onPaintHexEditorView(&painter, &target, nullptr);
                box->accept();
            }
        }
    });
    message->click();
    require(messageOpened && ordinary.runtime()->active(),
            "A repaint interrupted the plugin message dialog");
    auto *color = inspector->findChild<QPushButton *>("LuauSummaryColor");
    require(color, "Missing color dialog action");
    bool pickerOpened = false;
    QTimer::singleShot(0, inspector, [&] {
        auto *dialog =
            qobject_cast<QDialog *>(QApplication::activeModalWidget());
        auto *picker = qobject_cast<ColorPickerDialog *>(dialog);
        pickerOpened = picker && dialog->parentWidget() == inspector &&
                       dialog->windowTitle() == color->text();
        if (!pickerOpened) {
            if (dialog) {
                dialog->reject();
            }
            return;
        }
        auto *hex = picker->findChild<QLineEdit *>("leColor");
        auto *buttons = picker->findChild<QDialogButtonBox *>();
        require(hex && buttons, "Host color picker controls are missing");
        hex->setText(QStringLiteral("#01a0fe"));
        QMetaObject::invokeMethod(hex, "editingFinished");
        buttons->button(QDialogButtonBox::Ok)->click();
    });
    color->click();
    require(pickerOpened && output->toPlainText() == QStringLiteral("#01a0fe"),
            "Script did not receive the exact color from the host picker");
    QTimer::singleShot(0, inspector, [] {
        if (auto *dialog =
                qobject_cast<QDialog *>(QApplication::activeModalWidget())) {
            dialog->reject();
        }
    });
    color->click();
    require(output->toPlainText() == QStringLiteral("#01a0fe"),
            "Cancel changed the script's selected color");
    inspector->close();
    menu->actions().last()->trigger();
    QApplication::processEvents();
    require(inspector && inspector->isVisible(),
            "Context menu did not reopen the inspector");
    const QString input = QString(QChar(0)) + QStringLiteral("Az");
    require(ordinary.runtime()->invokeExport("analyze", {input}, result),
            "Statistics service failed");
    const auto summary = result.toMap();
    require(summary.value(QStringLiteral("length")).toInt() == 3 &&
                summary.value(QStringLiteral("zero_bytes")).toInt() == 1 &&
                summary.value(QStringLiteral("printable_bytes")).toInt() == 2 &&
                summary.value(QStringLiteral("checksum8")).toInt() == 187,
            "Statistics service returned incorrect values");
    const QVariantMap arguments{
        {QStringLiteral("bytes"), input},
        {QStringLiteral("flags"), QVariantList{true, false}}};
    require(ordinary.runtime()->invokeExport("echo", {arguments}, result) &&
                result.toMap() == arguments,
            "Service did not round-trip a record with a list");
    require(device.onOpenFileBegin() == QStringLiteral("LuauProjectSample.bin"),
            "Virtual device path failed");
    auto first = device.onOpenFile(device.onOpenFileBegin());
    auto second = device.onOpenFile(device.onOpenFileBegin());
    require(first && second, qPrintable(device.runtime()->error()));
    const QByteArray expected("WING\0Luau\n\0\x7f\x80\xff", 14);
    require(!first->isWritable() && !first->isSequential() &&
                first->size() == expected.size(),
            "Virtual device capabilities failed");
    require(first->read(5) == expected.first(5) && second->read(4) == "WING",
            "Virtual device cursor isolation or NUL handling failed");
    require(first->seek(expected.size()) && first->read(1).isEmpty() &&
                first->atEnd(),
            "Virtual device EOF failed");
    require(first->seek(0) && first->readAll() == expected,
            "Virtual device byte content changed");
    require(!first->seek(-1), "Virtual device accepted negative offset");
    require(device.onCloseFile(first) && device.onCloseFile(second),
            "Virtual device close failed");
    delete first;
    delete second;
    device.unload(settings);
    ordinary.unload(settings);
    require(!inspector || !inspector->isVisible(),
            "Inspector remained visible after unload");
}
} // namespace

int main(int argc, char **argv) {
    qputenv("WINGHEX_CERT_SKIP", "1");
    QTemporaryDir settings;
    qputenv("XDG_CONFIG_HOME", settings.filePath("config").toUtf8());
    qputenv("XDG_DATA_HOME", settings.filePath("data").toUtf8());
    QApplication application(argc, argv);
    QApplication::setOrganizationName(QStringLiteral("WingLuauProjectProbe"));
    QApplication::setApplicationName(QStringLiteral("Examples"));
    if (application.arguments().size() != 3) {
        return 2;
    }
    try {
        const auto root = application.arguments().at(1);
        const auto locale = application.arguments().at(2);
        SettingManager::instance().setDefaultLang(locale);
        require(LanguageManager::instance().defaultLocale().name() == locale,
                "Cannot activate requested host language");
        const auto text = exampleText(locale);
        const QDir settingsRoot(settings.path());
        verifyVariant(root, QStringLiteral("source"), text, settingsRoot);
        verifyVariant(root, QStringLiteral("bytecode"), text, settingsRoot);
        std::puts("Luau project: source/bytecode plugins, Ribbon callbacks, "
                  "service and virtual device passed");
    } catch (const std::exception &error) {
        std::fprintf(stderr, "%s\n", error.what());
        return 1;
    }
    return 0;
}
