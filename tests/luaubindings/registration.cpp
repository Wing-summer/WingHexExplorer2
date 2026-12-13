// Copyright (c) 2026, wingsummer
// SPDX-License-Identifier: BSD-3-Clause
// See 3rdparty/WingLuauQt/LICENSE for license information.

#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenuBar>
#include <QStatusBar>
#include <QToolBar>
#include <QVBoxLayout>

#include "qtluau/execution.hpp"
#include "qtluau/module_values.hpp"

#include "filesystem_checks.h"
#include "generated_bindings.hpp"
#include "luau/runtime/scriptwindowfactory.h"
#include "luau/wingluaurequire.h"
extern "C" int luaopen_cffi(lua_State *L);
#include <array>
#include <cctype>
#include <iostream>
#include <optional>
#include <set>
#include <string>
#include <type_traits>

#include <QAbstractButton>
#include <QApplication>
#include <QColor>
#include <QColorDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QPointer>
#include <QPushButton>
#include <QScopeGuard>
#include <QTimer>

#include "dialog/colorpickerdialog.h"
#include "dialog/framelessdialogbase.h"

namespace {
void inspectMethods(lua_State *L, int index, std::set<const void *> &visited,
                    std::set<std::string> &invalid) {
    const int table = lua_absindex(L, index);
    if (!visited.insert(lua_topointer(L, table)).second) {
        return;
    }
    lua_pushnil(L);
    while (lua_next(L, table)) {
        const bool named = lua_type(L, -2) == LUA_TSTRING;
        const std::string name = named ? lua_tostring(L, -2) : "";
        if (name.rfind("__", 0) != 0) {
            if (table != LUA_REGISTRYINDEX && named && lua_isfunction(L, -1)) {
                // Qt type factories keep native class names, unlike methods.
                const bool typeFactory =
                    name.size() > 1 && name.front() == 'Q' &&
                    std::isupper(static_cast<unsigned char>(name[1]));
                for (const unsigned char character : name) {
                    if (!typeFactory && std::isupper(character)) {
                        invalid.insert(name);
                    }
                }
            } else if (lua_istable(L, -1) &&
                       (named || table == LUA_REGISTRYINDEX)) {
                inspectMethods(L, -1, visited, invalid);
            }
        }
        lua_pop(L, 1);
    }
    if (lua_getmetatable(L, table)) {
        inspectMethods(L, -1, visited, invalid);
        lua_pop(L, 1);
    }
}

bool checkMethodNames(lua_State *L) {
    std::set<const void *> visited;
    std::set<std::string> invalid;
    inspectMethods(L, LUA_REGISTRYINDEX, visited, invalid);
    inspectMethods(L, LUA_GLOBALSINDEX, visited, invalid);
    for (const auto &name : invalid) {
        std::cerr << "Method does not use snake_case: " << name << '\n';
    }
    return invalid.empty();
}

template <typename Dialog, typename Complete>
bool checkDialog(lua_State *L, const QString &script, Complete complete,
                 const QString &title = QStringLiteral("title")) {
    QTimer dismiss;
    dismiss.setSingleShot(true);
    bool correct = false;
    QObject::connect(&dismiss, &QTimer::timeout, &dismiss, [&]() {
        auto *window =
            qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!window) {
            return;
        }
        Dialog *dialog = nullptr;
        if constexpr (std::is_same_v<Dialog, ColorPickerDialog>) {
            dialog = window->findChild<ColorPickerDialog *>();
        } else {
            dialog = qobject_cast<Dialog *>(window);
        }
        if (!dialog || !dialog->isVisible() || window->parentWidget() ||
            (!title.isNull() && window->windowTitle() != title)) {
            window->reject();
            return;
        }
        correct = complete(dialog);
    });
    dismiss.start(0);
    QString error;
    const bool success = qtluau::executeLuau(L, script, &error);
    if (!success || !correct) {
        std::cerr << "Dialog result failed: " << error.toStdString() << '\n';
    }
    return success && correct;
}

bool checkWarning(lua_State *L, const QString &script,
                  QMessageBox::StandardButtons expected,
                  QMessageBox::StandardButton clicked) {
    return checkDialog<QMessageBox>(L, script, [=](QMessageBox *box) {
        const bool correct = box->text() == QStringLiteral("text") &&
                             box->standardButtons() == expected;
        if (auto *button = box->button(clicked)) {
            button->click();
            return correct;
        }
        box->reject();
        return false;
    });
}

bool checkColorDialog(lua_State *L) {
    const bool cancelled = checkDialog<ColorPickerDialog>(
        L, QStringLiteral(R"LUA(
local qt = require("@qt")
local result, ok = qt.QColorDialog.get_color(color.new(4, 5, 6), "title", qt.QColorDialog.ColorDialogOption.DontUseNativeDialog)
assert(ok == false and not result:is_valid())
)LUA"),
        [](ColorPickerDialog *picker) {
            const bool correct = picker->color() == QColor(4, 5, 6);
            picker->findChild<QDialogButtonBox *>()
                ->button(QDialogButtonBox::Cancel)
                ->click();
            return correct;
        });
    const auto initial = ColorPickerDialog().color();
    const auto accept = [initial](ColorPickerDialog *picker) {
        const bool correct = picker->color() == initial;
        picker->setColor(QColor(7, 8, 9));
        picker->findChild<QDialogButtonBox *>()
            ->button(QDialogButtonBox::Ok)
            ->click();
        return correct;
    };
    const auto script = QStringLiteral(R"LUA(
local qt = require("@qt")
local result, ok = qt.QColorDialog.get_color(%1)
assert(ok == true and result:red() == 7 and result:green() == 8 and result:blue() == 9)
)LUA");
    return cancelled &&
           checkDialog<ColorPickerDialog>(L, script.arg(QString()), accept,
                                          {}) &&
           checkDialog<ColorPickerDialog>(
               L, script.arg(QStringLiteral("'title'")), accept) &&
           checkDialog<ColorPickerDialog>(
               L, script.arg(QStringLiteral("color.new(), 'title'")), accept);
}

bool checkDialogInstances(lua_State *L) {
    const bool messageOk = checkWarning(L, QStringLiteral(R"LUA(
local qt = require("@qt")
local box = qt.QMessageBox.new()
box:set_window_title("title")
box:set_text("text")
box:set_standard_buttons(qt.QMessageBox.StandardButton.No)
assert(box:exec() == qt.QMessageBox.StandardButton.No)
assert(box:result() == qt.QMessageBox.StandardButton.No)
)LUA"),
                                        QMessageBox::No, QMessageBox::No);
    const bool inputOk =
        checkDialog<QInputDialog>(L, QStringLiteral(R"LUA(
local qt = require("@qt")
local input = qt.QInputDialog.new()
input:set_window_title("title")
input:set_int_range(0, 100)
input:set_int_value(22)
assert(input:exec() == 1 and input:result() == 1 and input:int_value() == 23)
)LUA"),
                                  [](QInputDialog *dialog) {
                                      const bool correct =
                                          dialog->intValue() == 22;
                                      dialog->setIntValue(23);
                                      dialog->accept();
                                      return correct;
                                  });
    const bool colorOk = checkDialog<QColorDialog>(
        L, QStringLiteral(R"LUA(
local qt = require("@qt")
local picker = qt.QColorDialog.new()
picker:set_window_title("title")
picker:set_current_color(color.new(4, 5, 6))
assert(picker:exec() == 1 and picker:result() == 1)
assert(picker:selected_color():red() == 255 and picker:current_color():green() == 0)
)LUA"),
        [](QColorDialog *picker) {
            const bool correct = picker->currentColor() == QColor(4, 5, 6);
            picker->setCurrentColor(Qt::red);
            picker->accept();
            return correct;
        });
    return messageOk && inputOk && colorOk;
}

bool runDialogScript(lua_State *L, const QString &script) {
    QString error;
    if (!qtluau::executeLuau(L, script, &error)) {
        std::cerr << "Async dialog failed: " << error.toStdString() << '\n';
        return false;
    }
    QApplication::processEvents();
    return true;
}

bool checkAsyncDialogs(lua_State *L) {
    if (!runDialogScript(L, QStringLiteral(R"LUA(
local qt = require("@qt")
dialogEvents = {finished = {}, accepted = 0, rejected = 0}
local events = dialogEvents
asyncInput = qt.QInputDialog.new()
asyncInput:set_window_title("input")
asyncInput:connect("finished", function(value) table.insert(events.finished, value) end)
asyncInput:connect("accepted", function() events.accepted += 1 end)
asyncInput:connect("rejected", function() events.rejected += 1 end)
asyncInput:connect("int_value_changed", function(value) events.changed = value end)
asyncInput:connect("int_value_selected", function(value) events.selected = value end)
asyncInput:set_int_value(42)
asyncInput:show()
assert(asyncInput:is_visible() and not asyncInput:is_modal())
asyncInput:hide()
assert(asyncInput:is_hidden())
asyncInput:open()
assert(asyncInput:is_visible() and asyncInput:is_modal())
)LUA"))) {
        return false;
    }

    QPointer<QInputDialog> input =
        qobject_cast<QInputDialog *>(QApplication::activeModalWidget());
    if (!input || !input->close()) {
        return false;
    }
    QApplication::processEvents();
    if (!runDialogScript(L, QStringLiteral(R"LUA(
local events = dialogEvents
assert(events.changed == 42 and events.rejected == 1)
assert(#events.finished == 1 and events.finished[1] == 0)
asyncInput:show()
assert(not asyncInput:is_modal())
asyncInput:accept()
assert(not asyncInput:is_visible() and asyncInput:result() == 1)
)LUA"))) {
        return false;
    }
    if (!runDialogScript(L, QStringLiteral(R"LUA(
local qt = require("@qt")
local events = dialogEvents
assert(events.accepted == 1 and events.selected == 42)
assert(#events.finished == 2 and events.finished[2] == 1)
asyncInput = nil
_test_gc()
asyncBox = qt.QMessageBox.new()
asyncBox:set_standard_buttons(qt.QMessageBox.StandardButton.Ok)
asyncBox:connect("button_clicked", function(button)
    events.clicked = asyncBox:standard_button(button)
end)
asyncBox:open()
)LUA"))) {
        return false;
    }
    auto *window = QApplication::activeModalWidget();
    auto *box = qobject_cast<QMessageBox *>(window);
    if (input || !box || !box->button(QMessageBox::Ok)) {
        return false;
    }
    box->button(QMessageBox::Ok)->click();
    QApplication::processEvents();
    if (!runDialogScript(L, QStringLiteral(R"LUA(
local qt = require("@qt")
local events = dialogEvents
assert(events.clicked == qt.QMessageBox.StandardButton.Ok)
asyncBox = nil
asyncColor = qt.QColorDialog.new()
asyncColor:connect("current_color_changed", function(c) events.current = c:red() end)
asyncColor:connect("color_selected", function(c) events.color = c:red() end)
asyncColor:open()
)LUA"))) {
        return false;
    }
    window = QApplication::activeModalWidget();
    auto *picker = qobject_cast<QColorDialog *>(window);
    if (!picker) {
        return false;
    }
    picker->setCurrentColor(QColor(37, 12, 18));
    picker->accept();
    QApplication::processEvents();
    return runDialogScript(L, QStringLiteral(R"LUA(
assert(dialogEvents.current == 37 and dialogEvents.color == 37)
assert(asyncColor:selected_color():red() == 37)
asyncColor = nil
dialogEvents = nil
_test_gc()
)LUA"));
}

bool checkFileAndProgressDialogs(lua_State *L) {
    if (!runDialogScript(L, QStringLiteral(R"LUA(
local qt = require("@qt")
local file = qt.QFileDialog.new()
file:set_option(qt.QFileDialog.Option.DontUseNativeDialog)
file:set_file_mode(qt.QFileDialog.FileMode.ExistingFiles)
file:set_name_filter("Text (*.txt)")
assert(file:file_mode() == qt.QFileDialog.FileMode.ExistingFiles)
assert(tostring(file:selected_name_filter()) == "Text (*.txt)")
file:open()
assert(file:is_visible() and file:is_modal())
file:reject()
assert(file:result() == 0 and file:is_hidden())

progress = qt.QProgressDialog.new("Working", "Cancel", 0, 100)
progress:set_minimum_duration(60000)
progress:set_auto_close(true)
progress:set_auto_reset(true)
progress:set_value(0)
assert(progress:is_hidden() and progress:minimum_duration() == 60000)
progress:show()
progress:set_value(45)
assert(progress:is_visible() and progress:value() == 45)
progress:set_value(100)
assert(progress:is_hidden() and progress:value() < progress:minimum())
cancelCount = 0
progress:connect("canceled", function() cancelCount += 1 end)
progress:open()
assert(progress:is_modal())
progress:close()
)LUA"))) {
        return false;
    }
    return runDialogScript(L, QStringLiteral(R"LUA(
assert(cancelCount == 1 and progress:was_canceled())
progress:reset()
assert(not progress:was_canceled())
progress = nil
cancelCount = nil
_test_gc()
)LUA"));
}

bool checkCffiExports(lua_State *L, int factoryIndex) {
    QFile file(QString::fromUtf8(WING_CFFI_REPORT));
    if (!file.open(QIODevice::ReadOnly)) {
        return false;
    }
    const auto report = QJsonDocument::fromJson(file.readAll())
                            .object()
                            .value("cffi")
                            .toObject();
    const auto exports = report.value("exports").toObject();
    lua_pushvalue(L, factoryIndex);
    auto check = [&](const QString &group, bool fields) {
        QSet<QString> expected;
        for (const auto &name : exports.value(group).toArray()) {
            expected.insert(name.toString());
        }
        if (fields) {
            for (const auto &name : report.value("fields").toArray()) {
                expected.insert(name.toString());
            }
        }
        QSet<QString> actual;
        lua_pushnil(L);
        while (lua_next(L, -2)) {
            actual.insert(QString::fromUtf8(lua_tostring(L, -2)));
            lua_pop(L, 1);
        }
        if (expected != actual) {
            std::cerr << "cffi export mismatch for " << group.toStdString()
                      << '\n';
            return false;
        }
        return true;
    };
    bool success = check(QStringLiteral("factory"), false);
    lua_getfield(L, -1, "new");
    if (lua_pcall(L, 0, 1, 0) != LUA_OK) {
        lua_pop(L, 2);
        return false;
    }
    success = check(QStringLiteral("instance"), true) && success;
    lua_pop(L, 2);
    return success;
}

int registerEagerBaseline(lua_State *L) {
    bindings::registerAllModules(L, false);
    return 0;
}

int registerBindings(lua_State *L) {
    bindings::registerEagerModules(L);
    return 0;
}
} // namespace

int runRegistrationTest() {
    const std::array<const char *, 4> environmentNames = {
        "WING_LUAU_ENV_EMPTY", "WING_LUAU_ENV_INTEGER", "WING_LUAU_ENV_INVALID",
        "WING_LUAU_ENV_UNICODE"};
    std::array<std::optional<QByteArray>, 4> environmentValues;
    for (size_t index = 0; index < environmentNames.size(); ++index) {
        if (qEnvironmentVariableIsSet(environmentNames[index])) {
            environmentValues[index] = qgetenv(environmentNames[index]);
        }
    }
    auto restoreEnvironment = qScopeGuard([&] {
        for (size_t index = 0; index < environmentNames.size(); ++index) {
            if (environmentValues[index]) {
                qputenv(environmentNames[index], *environmentValues[index]);
            } else {
                qunsetenv(environmentNames[index]);
            }
        }
    });
    qputenv(environmentNames[0], QByteArray());
    qputenv(environmentNames[1], "2147483647");
    qputenv(environmentNames[2], "999999999999999999999999");
    qputenv(environmentNames[3], QString::fromUtf8("中文 😀").toUtf8());
    lua_State *L = luaL_newstate();
    luaL_openlibs(L);
    WingLuauRequire require;
    if (!require.initRequire(L, WingLuauRequire::Options{})) {
        std::cerr << "Cannot initialize require\n";
        lua_close(L);
        return 1;
    }
    require.installRequire();
    require.installProxyRequire();
    QElapsedTimer registrationTimer;
    registrationTimer.start();
    lua_pushcfunction(L, registerBindings, "registerBindings");
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        std::cerr << lua_tostring(L, -1) << '\n';
        lua_close(L);
        return 1;
    }
    std::cout << "Public registration: "
              << registrationTimer.nsecsElapsed() / 1000 << "us\n";
    lua_pushcfunction(L, registerBindings, "registerBindingsAgain");
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        std::cerr << lua_tostring(L, -1) << '\n';
        lua_close(L);
        return 1;
    }
    if (lua_gettop(L) != 0) {
        std::cerr << "Module registration leaked Lua stack values\n";
        lua_close(L);
        return 1;
    }
    const auto modules = bindings::moduleFiles();
    if (!modules.contains(QStringLiteral("qt")) ||
        !modules.contains(QStringLiteral("cffi")) ||
        !modules.contains(QStringLiteral("network"))) {
        std::cerr << "Required module catalog is incorrect\n";
        lua_close(L);
        return 1;
    }
    qtluau::setUiWidgetResolver(ScriptWindowFactory::create);
    qtluau::setUiWidgetCreatedCallback(ScriptWindowFactory::created);
    qtluau::setWidgetContentResolver(ScriptWindowFactory::content);
    qtluau::setWidgetContentMutators(ScriptWindowFactory::setContent,
                                     ScriptWindowFactory::takeContent);
    qtluau::setUiWidgetFinalizer(ScriptWindowFactory::finalize);
    qtluau::setWindowMenuAccessors(ScriptWindowFactory::menu,
                                   ScriptWindowFactory::setMenu);
    int qtLoads = 0;
    if (!require.registerBuiltinLoader("qt", [&](lua_State *state) {
            ++qtLoads;
            QElapsedTimer timer;
            timer.start();
            const int result = qtluau::loadRegisteredModule(
                state, "qt", bindings::registerModule);
            std::cout << "First Qt registration: "
                      << timer.nsecsElapsed() / 1000 << "us\n";
            return result;
        })) {
        return 1;
    }
    require.registerBuiltinLoader("network", [](lua_State *state) {
        return qtluau::loadRegisteredModule(state, "network",
                                            bindings::registerModule);
    });
    luaopen_cffi(L);
    if (!require.registerBuiltinValue("cffi", -1)) {
        return 1;
    }
    if (!checkCffiExports(L, -1)) {
        return 1;
    }
    lua_pop(L, 1);
    int failureLoads = 0;
    require.registerBuiltinLoader("failed_probe", [&](lua_State *) -> int {
        ++failureLoads;
        throw std::runtime_error("expected loader failure");
    });
    lua_getfield(L, LUA_REGISTRYINDEX, "qtluau.registration.states");
    lua_getfield(L, -1, "base.widgets");
    const bool eagerlyRegisteredQt = !lua_isnil(L, -1);
    lua_pop(L, 2);
    if (eagerlyRegisteredQt || qtLoads != 0) {
        std::cerr << "Qt widgets were eagerly registered\n";
        return 1;
    }
    qtluau::NativeCallbacks_0_reader readerCallbacks;
    readerCallbacks.readString = [](qsizetype, const QString &, lua_State *) {
        return QStringLiteral("42");
    };
    bindings::bind_public_reader(L, readerCallbacks);
    bindings::bind_public_ctl(L, qtluau::NativeCallbacks_0_ctl{});
    bindings::bind_public_log(L, qtluau::NativeCallbacks_0_log{});
    bindings::bind_toast_toast(L, qtluau::NativeCallbacks_0_toast{});
    bindings::bind_service_service(L, qtluau::NativeCallbacks_1_service{});
    qtluau::NativeCallbacks_0_service callbacks;
    callbacks.existsServiceHost = [](const QString &puid, lua_State *) {
        return puid == QStringLiteral("example");
    };
    bindings::bind_service_service(L, callbacks);
    if (!checkMethodNames(L)) {
        lua_close(L);
        return 1;
    }
    {
        const QByteArray xml =
            R"XML(<ui version="4.0"><class>Window</class><widget class="QMainWindow" name="Window"><widget class="QWidget" name="centralwidget"><layout class="QVBoxLayout" name="layout"><item><widget class="QPushButton" name="button"/></item></layout></widget><widget class="QMenuBar" name="menubar"/><widget class="QStatusBar" name="statusbar"/><widget class="QToolBar" name="toolbar"/></widget><resources/><connections/></ui>)XML";
        auto *root = qtluau::loadUiWidgetXmlNative(xml);
        auto *window = qobject_cast<FramelessMainWindow *>(root);
        if (!window || !window->centralWidget() || !window->menuBar() ||
            !window->findChild<QToolBar *>(QStringLiteral("toolbar")) ||
            !window->findChild<QStatusBar *>(QStringLiteral("statusbar"))) {
            std::cerr << "UI host window assembly failed\n";
            delete root;
            return 1;
        }
        delete root;
        const QByteArray dialogXml =
            R"XML(<ui version="4.0"><class>Dialog</class><widget class="QDialog" name="Dialog"><layout class="QVBoxLayout" name="layout"><item><widget class="QLabel" name="label"/></item></layout></widget><resources/><connections/></ui>)XML";
        root = qtluau::loadUiWidgetXmlNative(dialogXml);
        auto *dialog = qobject_cast<FramelessDialogBase *>(root);
        if (!dialog || !ScriptWindowFactory::content(dialog) ||
            !ScriptWindowFactory::content(dialog)->layout() ||
            !dialog->findChild<QWidget *>(QStringLiteral("label"))) {
            std::cerr << "UI dialog content assembly failed\n";
            delete root;
            return 1;
        }
        delete root;
    }
    std::cerr << "Window assembly passed\n";
    lua_pushcfunction(
        L,
        +[](lua_State *state) {
            lua_gc(state, LUA_GCCOLLECT, 0);
            return 0;
        },
        "_test_gc");
    lua_setglobal(L, "_test_gc");
    lua_pushstring(L, WING_CFFI_TESTLIB);
    lua_setglobal(L, "_test_library_path");
    luaL_sandbox(L);
    luaL_sandboxthread(L);
    QString error;
    const bool success = qtluau::executeLuau(L, QStringLiteral(R"LUA(
assert(_G.qt == nil)
for attempt = 1, 2 do
    local ok, message = pcall(require, "@b/failed_probe")
    assert(not ok and string.find(message, "expected loader failure", 1, true))
end
local qt = require("@b/qt")
assert(qt == require("@b/qt") and qt == require("@qt") and _G.qt == nil)
local network = require("@network")
assert(network == require("@b/network") and _G.network == nil)
assert(network.tcp_socket == qt.QTcpSocket and network.ssl_socket == qt.QSslSocket)
assert(qt.QMdiArea == nil and qt.QMdiSubWindow == nil and qt.QWizardPage == nil)
assert(qt.QProcessEnvironment == nil and qt.QProcess == nil and qt.QDebug == nil)
assert(exec == nil and printf == nil and warnprintf == nil and infoprintf == nil and errprintf == nil)
assert(env.read_environment_var("WING_LUAU_MISSING_62527", "默认"):to_std_string() == "默认")
assert(not env.is_environment_var_set("WING_LUAU_MISSING_62527"))
local number, ok = env.read_environment_var_int("WING_LUAU_MISSING_62527")
assert(number == 0 and not ok)
assert(env.is_environment_var_set("WING_LUAU_ENV_EMPTY"))
assert(env.is_environment_var_empty("WING_LUAU_ENV_EMPTY"))
assert(env.read_environment_var("WING_LUAU_ENV_EMPTY", "fallback"):to_std_string() == "")
local integer, valid = env.read_environment_var_int("WING_LUAU_ENV_INTEGER")
assert(integer == 2147483647 and valid)
local overflow, valid_overflow = env.read_environment_var_int("WING_LUAU_ENV_INVALID")
assert(overflow == 0 and not valid_overflow)
assert(env.read_environment_var("WING_LUAU_ENV_UNICODE"):to_std_string() == "中文 😀")
assert(env.insert == nil and env.remove == nil and env.clear == nil)
local factory = require("@cffi")
assert(factory == require("@b/cffi"))
local ffi = factory.new()
ffi.cdef("size_t test_strlen(const char *);")
local library = ffi.load(_test_library_path)
assert(ffi.tonumber(library.test_strlen("hello")) == 5)
local other = factory.new()
ffi.cdef("typedef int wing_test_int;")
assert(ffi.sizeof("wing_test_int") == 4)
assert(not pcall(function() other.typeof("wing_test_int") end))
local data = ffi.new("int[1]", {42})
assert(ffi.tonumber(data[0]) == 42)
local bytes = ffi.new("char[4]")
ffi.copy(bytes, "a\0b", 3)
assert(ffi.string(bytes, 3) == "a\0b")
ffi.fill(bytes, 3, 65)
assert(ffi.string(bytes, 3) == "AAA")
local callback = ffi.cast("int (*)(int)", function(value) return value + 1 end)
assert(ffi.tonumber(callback(4)) == 5)
callback:set(function(value) return value + 2 end)
assert(ffi.tonumber(callback(4)) == 6)
callback:free()
assert(type(json) == "table" and type(cbor) == "table")
assert(service.exists_service_host("example"))
assert(not service.exists_service_host("missing"))
assert(service.existsServiceHost == nil)
assert(qt.QString == ustring and qt.QByteArray == bytearray)
assert(qt.QString("text"):to_std_string() == "text")
local plain = qt.QPlainTextEdit.new()
plain:set_plain_text("中文😀")
assert(plain:to_plain_text():equals("中文😀"))
local text_changed = false
plain:connect(ustring("text_changed"), function() text_changed = true end)
plain:set_plain_text(ustring("其他😀"))
assert(text_changed)
assert(plain:set_property(ustring("objectName"), ustring("编辑器")))
assert(plain:property(ustring("objectName")) == "编辑器")
assert(plain:to_plain_text():equals(ustring("其他😀")))
assert(not plain:to_plain_text():equals("其他"))
assert(ustring("a\0😀"):equals("a\0😀"))
assert(not ustring("a\0😀"):equals("a\0😎"))
assert(not ustring("A"):equals("a"))
assert(plain:to_plain_text():to_bytearray():to_hex() == "e585b6e4bb96f09f9880")
assert(bytearray.new("data"):to_std_string() == "data")
assert(variant.new({value = 42}):to_value().value == 42)
assert(variant.new(42, ustring("int")):to_value() == 42)
local form = qt.load_ui_widget_xml(ustring([[<ui version="4.0">
    <class>Form</class>
    <widget class="QWidget" name="Form">
        <widget class="QLabel" name="中文标签"/>
    </widget>
</ui>]]))
assert(form:find_child_widget(ustring("中文标签")):object_name():equals("中文标签"))
assert(not pcall(qt.QDialog))
local dialog = qt.QDialog.new()
dialog:set_window_title("dialog")
local window = qt.QMainWindow.new()
local menu = window:menu_bar()
menu:set_object_name("menu")
assert(window:menu_widget():object_name():to_utf8() == "menu")
local central = qt.QWidget.new()
central:set_object_name("central")
window:set_central_widget(central)
assert(window:central_widget():object_name():to_utf8() == "central")
local taken = window:take_central_widget()
assert(taken:object_name():to_utf8() == "central")
central = nil
_test_gc()
assert(taken:object_name():to_utf8() == "central")
window:set_central_widget(taken)
assert(window:central_widget():object_name():to_utf8() == "central")
local mime = qt.QMimeData.new()
mime:set_data(ustring("application/x-wing-test"), "a\0b")
assert(not pcall(function() mime:set_data("application/x-wing-test", ustring("text")) end))
qt.QClipboard.set_mime_data(mime)
local mime_view = qt.QClipboard.mime_data()
assert(mime_view:data("application/x-wing-test") == "a\0b")
assert(not pcall(function() mime_view:set_data("application/x-wing-test", "changed") end))
assert(ustring("text"):to_std_string() == "text")
assert(reader.read_string(0):equals("42"))
qt.QClipboard.set_text("text")
local subtype = ustring("plain")
assert(qt.QClipboard.text(subtype):to_utf8() == "text")
local image = qt.QImage.new(2, 3, qt.QImage.Format.Format_ARGB32)
image:fill(color.new(4, 5, 6))
qt.QClipboard.set_image(image)
local copied = qt.QClipboard.image()
assert(copied:width() == 2 and copied:height() == 3)
assert(copied:pixel_color(1, 1):red() == 4)
local painter, missing, result = qt.QPainter.use(image, function(active, red)
    assert(active:is_active())
    assert(not pcall(function() qt.QPainter.use(image, function() end) end))
    active:set_render_hint(qt.QPainter.RenderHint.Antialiasing)
    active:save()
    active:translate(1, 1)
    active:fill_rect(0, 0, 1, 1, color.new(red, 20, 10))
    active:restore()
    return active, nil, red
end, 200)
assert(missing == nil and result == 200)
assert(not painter:is_active() and image:pixel_color(1, 1):red() == 200)
assert(image:pixel_color(0, 0):red() == 4)
local failure = {}
local failed_painter
local ok, err = pcall(qt.QPainter.use, image, function(active)
    failed_painter = active
    error(failure)
end)
assert(not ok and err == failure and not failed_painter:is_active())
assert(qt.QPainter.use(image, function(active) return active:is_active() end))
local pixmap = qt.QPixmap.new(2, 2)
qt.QPainter.use(pixmap, function(active)
    active:fill_rect(0, 0, 2, 2, color.new(10, 40, 90))
end)
assert(pixmap:to_image():pixel_color(1, 1):blue() == 90)
local systems = qt.QCalendar.System
assert(type(systems) == "table")
assert(systems == qt.QCalendar.System)
assert(systems.Gregorian == 0)
local calendar = qt.QCalendar.new(systems.Gregorian)
assert(calendar:is_valid() and calendar:is_gregorian())
local date = qt.QDate.from_string(ustring("24-11-28"), "yy-MM-dd", 2000, calendar)
assert(date:is_valid() and date:year() == 2024)
local time = qt.QDateTime.from_string(ustring("24-11-28 14:00"), "yy-MM-dd HH:mm", 2000, calendar)
assert(time:is_valid() and time:date():year() == 2024)
assert(qt.QClipboard.Mode.Clipboard == 0)
assert(qt.QImage.Format.Format_ARGB32 ~= nil)
assert(qt.QJsonDocument.JsonFormat.Compact ~= nil)
assert(not pcall(function() qt.QCalendar.System = {} end))
assert(not pcall(function() qt.QCalendar.System.Gregorian = 99 end))
assert(not pcall(function() rawset(qt.QCalendar, "unsafe_field", true) end))
)LUA"),
                                             &error);
    if (!success) {
        std::cerr << error.toStdString() << '\n';
    }
    std::cerr << "Lazy Qt/FFI execution: " << success << "\n";
    bool dialogs = success;
    if (dialogs) {
        bool overwrite = false;
        bool remove = false;
        ScriptFileSystem::setFileSystemAccessPolicy(
            {[&] { return overwrite; }, [&] { return remove; }});
        const auto restorePolicy = qScopeGuard(
            [] { ScriptFileSystem::setFileSystemAccessPolicy({}); });
        try {
            FilesystemChecks::check(L,
                                    [&](bool allowOverwrite, bool allowRemove) {
                                        overwrite = allowOverwrite;
                                        remove = allowRemove;
                                    });
        } catch (const std::exception &error) {
            std::cerr << error.what() << '\n';
            dialogs = false;
        }
    }
    if (dialogs) {
        dialogs = checkWarning(L, QStringLiteral(R"LUA(
local qt = require("@qt")
assert(qt.QMessageBox.warning("title", "text", qt.QMessageBox.StandardButton.No) == qt.QMessageBox.StandardButton.No)
)LUA"),
                               QMessageBox::No, QMessageBox::No);
    }
    if (dialogs) {
        dialogs = checkWarning(L, QStringLiteral(R"LUA(
local qt = require("@qt")
assert(qt.QMessageBox.warning(nil, "title", "text", qt.QMessageBox.StandardButton.No) == qt.QMessageBox.StandardButton.No)
)LUA"),
                               QMessageBox::No, QMessageBox::No);
    }
    if (dialogs) {
        dialogs =
            checkWarning(L, QStringLiteral(R"LUA(
local qt = require("@qt")
local buttons = bit32.bor(qt.QMessageBox.StandardButton.Yes, qt.QMessageBox.StandardButton.No)
assert(qt.QMessageBox.warning("title", "text", buttons) == qt.QMessageBox.StandardButton.No)
)LUA"),
                         QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    }
    if (dialogs) {
        dialogs = checkWarning(L, QStringLiteral(R"LUA(
local qt = require("@qt")
assert(qt.QMessageBox.warning("title", "text") == qt.QMessageBox.StandardButton.Ok)
)LUA"),
                               QMessageBox::Ok, QMessageBox::Ok);
    }
    if (dialogs) {
        dialogs = checkColorDialog(L) && checkDialogInstances(L) &&
                  checkAsyncDialogs(L) && checkFileAndProgressDialogs(L);
    }
    if (dialogs) {
        dialogs = checkDialog<QInputDialog>(
            L, QStringLiteral(R"LUA(
local qt = require("@qt")
local text, ok = qt.QInputDialog.get_text("title", "label")
assert(ok and text:to_utf8() == "  中文 😀  ")
)LUA"),
            [](QInputDialog *dialog) {
                dialog->setTextValue(QString::fromUtf8("  中文 😀  "));
                dialog->accept();
                return true;
            });
    }
    if (dialogs) {
        dialogs = checkDialog<QInputDialog>(L, QStringLiteral(R"LUA(
local qt = require("@qt")
local value, ok = qt.QInputDialog.get_int("title", "label", 42)
assert(not ok and value == 42)
)LUA"),
                                            [](QInputDialog *dialog) {
                                                dialog->reject();
                                                return true;
                                            });
    }
    if (dialogs) {
        dialogs = checkDialog<QFileDialog>(L, QStringLiteral(R"LUA(
local qt = require("@qt")
local path, selected_filter = qt.QFileDialog.get_open_file_name("title", "", "Text (*.txt)", qt.QFileDialog.Option.DontUseNativeDialog)
assert(path:is_empty() and type(selected_filter) == "userdata")
)LUA"),
                                           [](QFileDialog *dialog) {
                                               dialog->reject();
                                               return true;
                                           });
    }
    lua_pushcfunction(L, registerBindings, "registerEagerAgainAfterSandbox");
    if (lua_pcall(L, 0, 0, 0) != LUA_OK) {
        std::cerr << "Repeated eager registration failed after sandbox\n";
        dialogs = false;
    }
    if (failureLoads != 1) {
        dialogs = false;
    }
    if (qtLoads != 1) {
        std::cerr << "Qt loader ran " << qtLoads << " times\n";
        dialogs = false;
    }
    lua_getfield(L, LUA_REGISTRYINDEX, "qtluau.registration.counts");
    lua_pushnil(L);
    while (lua_next(L, -2)) {
        if (lua_tointeger(L, -1) != 1) {
            std::cerr << "Duplicate registration: " << lua_tostring(L, -2)
                      << '\n';
            dialogs = false;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    qtluau::clearLuaCallbacks(L);
    lua_close(L);
    return dialogs ? 0 : 1;
}

int main(int argc, char **argv) {
    QApplication app(argc, argv);
    if (app.arguments().contains(QStringLiteral("--eager-baseline"))) {
        auto *state = luaL_newstate();
        luaL_openlibs(state);
        QElapsedTimer timer;
        timer.start();
        lua_pushcfunction(state, registerEagerBaseline,
                          "registerEagerBaseline");
        const int status = lua_pcall(state, 0, 0, 0);
        std::cout << "All modules eager registration: "
                  << timer.nsecsElapsed() / 1000 << "us\n";
        if (status != LUA_OK) {
            const char *message = lua_tostring(state, -1);
            std::cerr << (message ? message : "Non-string registration error")
                      << '\n';
        }
        lua_close(state);
        return status == LUA_OK ? 0 : 1;
    }
    for (int attempt = 0; attempt < 3; ++attempt) {
        if (runRegistrationTest() != 0) {
            return 1;
        }
    }
    return 0;
}
