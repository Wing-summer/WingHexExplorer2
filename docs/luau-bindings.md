# WingLuauQt host configuration / 宿主生成配置

The `codegen/` directory contains only JSON configuration. Framework Python generators produce value bindings, module registration and definitions. Native operations live in `3rdparty/WingLuauQt/support/bindings/`, the host driver in `tools/generate_luau_bindings.py`, and tests in `tests/luaubindings/`. WingLuauQt is the generic framework submodule. Generated WingLuauBind files are disposable build output.

codegen 目录仅维护 JSON 配置；绑定注册及定义由框架 Python 生成，原生操作位于 3rdparty/WingLuauQt/support/bindings，驱动位于 tools，测试位于 tests/luaubindings。通用框架作为 `3rdparty/WingLuauQt` 子模块引入，WingLuauBind 是可删除、可重新生成的构建产物，不再作为第二份维护源码。

## Configuration files / 配置文件

| File / 文件 | Purpose / 用途 |
| --- | --- |
| `generation.json` | Driver, policies, dependencies, registration includes and build-relative output / 驱动、策略、依赖、注册 include 及构建目录内的产物路径 |
| `bindings.json` | Qt baseline/discovery, module ownership, extensions and callback signatures/native symbols / 类型、接口及回调策略 |
| `forwarding.json` | SDK callback routing, defaults, receiver expressions and UI/service assignments / 宿主转发规则及原生适配表达式 |
| `framework_bindings` in `bindings.json` | Select generated framework binding groups / 选择框架自动生成的绑定分组 |
| `wingluauqt_integrate` + `codegen/generation.json` | Automatic configure-time generation and static-library integration / 配置阶段自动生成及静态库接入 |

All native input paths resolve against the host root. `generation.json` selects policy files relative to its own directory and an output path relative to the current CMake build directory. Change its `output` to relocate generated sources; do not edit generated CMake files.

原生输入相对于宿主根目录；generation.json 中 bindings/forwarding 相对于该文件目录，output 相对于当前 CMake 构建目录，相对的 WINGHEX_BINDINGS_OUTPUT_DIR 也按该目录解析。修改 output 即可改变生成位置，也可使用 CMake 变量 `WINGHEX_BINDINGS_OUTPUT_DIR` 临时覆盖。

## Build as a submodule / 子模块构建

Use CMake 3.24+ and Python 3.12+. CMake reuses an environment with the required tsujikiri version or prepares a build-local environment through WingLuauQt. After the SDK target exists, the host calls the framework’s `wingluauqt_integrate` with `codegen/generation.json`; generation runs before the static library is added. No manual generation step is required.

使用 CMake 3.24+、Python 3.12+；框架优先复用依赖完整的 Python 环境，否则在构建目录准备虚拟环境。可通过 Python3_EXECUTABLE 指定已有环境，通过 WINGLUAUQT_BOOTSTRAP_PYTHON=OFF 禁止自动安装。

```sh
# Host root; optionally pass -DPython3_EXECUTABLE=<prepared interpreter>.
cmake -S . -B build -G Ninja
cmake --build build --parallel 3
```

Python and tsujikiri are generation dependencies. Qt, Luau and LuaBridge3 reuse host dependencies; use the same Qt SDK for discovery and compilation. For a temporary external framework checkout, override `WINGLUAUQT_SOURCE_DIR` with a path relative to the host root.

默认生成到 `${CMAKE_BINARY_DIR}/generated/WingLuauBind`，例如 `cmake -B /tmp/winghex-build` 对应 `/tmp/winghex-build/generated/WingLuauBind`，不固定写入源码树的 build。框架位置由 WINGLUAUQT_SOURCE_DIR 配置，默认 3rdparty/WingLuauQt；不要将本机绝对路径写入配置。已有生成工程也能独立编译，此时不需要 Python。

For manual regeneration or a temporary destination, use an interpreter with tsujikiri installed and expose the submodule's Python package:

手动生成时使用已安装 tsujikiri 的解释器，并通过 PYTHONPATH 指向子模块包；不要求子模块内存在 .venv。驱动必须显式指定 --build-dir 或 --out，不默认在源码目录生成。

```sh
PYTHONPATH=3rdparty/WingLuauQt/python python3 tools/generate_luau_bindings.py --build-dir build
PYTHONPATH=3rdparty/WingLuauQt/python python3 tools/generate_luau_bindings.py --out build/temporary-bindings
```

## Changing ScriptMachine registration / 修改注册

Each function in `bindings.json` → `callback_sets` supplies its Luau name, parameter/return signature and `native` symbol, for example `&ScriptMachine::print`. That single descriptor generates the C++ callback contract, definition and `callback_initializers.inc`. ScriptMachine includes it through `SCRIPTMACHINE_LUAU_CALLBACKS`; do not maintain another function-pointer list.

修改 print 等接口时在同一处修改 name、parameters/returns 和 native。原生函数实现仍由 ScriptMachine 维护，注册和定义会同步再生成。若修改 SDK 转发，先修改 native_apis 的选择规则，再在 forwarding.json 添加必要的接收者、参数转换或默认返回值；不用定位并修改 tools/generate_luau_bindings.py 中的函数分支。

The registration include macros are configurable: `SCRIPTMACHINE_LUAU_BINDING`, `SCRIPTMACHINE_LUAU_CALLBACKS` and `PLUGINSYSTEM_LUAU_BINDING`.

三个 include 宏分别控制 ScriptMachine 集成头、自动回调初始化片段及 PluginSystem 转发片段，宿主源码不依赖生成文件的具体名字。

The generated binding pipeline is mandatory. ScriptMachine initialization/cleanup, definition loading and PluginSystem forwarding use it directly; there is no legacy registration fallback or `WINGHEX_LUAU_BINDINGS` switch. Superseded AngelScript addon sources and clipboard/file-permission stubs have been removed.

生成绑定链路始终启用；ScriptMachine 初始化、清理、定义加载和 PluginSystem 转发直接使用它，不再保留旧注册回退或条件开关。已移除被替代的 AngelScript addon 源码及剪贴板、文件权限空壳。

## Dialogs / 对话框

`qt.QInputDialog`, `qt.QMessageBox`, `qt.QColorDialog` and `qt.QFileDialog` support static shortcuts and reusable instances. `qt.QProgressDialog` provides an instance API. All five follow the host title bar setting for Qt widgets. Use `exec()` to wait for a result, `open()` for a window-modal dialog that returns immediately, or `show()` for a modeless dialog by default. Keep a reference to the instance in the script or plugin while it is in use.

`qt.QInputDialog`、`qt.QMessageBox`、`qt.QColorDialog` 和 `qt.QFileDialog` 支持静态快捷调用和可重复使用的实例。`qt.QProgressDialog` 提供实例接口。五种对话框使用 Qt 控件时都遵循宿主标题栏设置。`exec()` 等待对话框关闭并返回结果，`open()` 以窗口模态方式显示并立即返回，`show()` 默认以非模态方式显示。异步显示期间，脚本或插件需要保留实例引用。

```luau
local qt = require("@qt")
local input = qt.QInputDialog.new()
input:set_window_title("Rename")
input:set_label_text("Name")
input:connect("text_value_selected", function(name)
    print(name:to_utf8())
end)
input:open()
```

Signal callbacks are queued. Use the value passed to the callback when the dialog may have been reopened. Hiding a dialog does not emit `finished`. For message boxes the result identifies the button, so compare it with `qt.QMessageBox.StandardButton` values.

信号回调排队执行。若对话框可能在回调前再次打开，优先使用信号携带的值。`hide()` 不触发 `finished`。消息框的结果表示所选按钮，可与 `qt.QMessageBox.StandardButton` 中的值比较。

```luau
local qt = require("@qt")
local value, ok = qt.QColorDialog.get_color("Choose a color")
if ok then
    print(value:name())
end
```

`QColorDialog.get_color()` opens the Wing color picker and returns the color and a confirmation flag. Omit the initial color or pass an invalid color to use the picker’s default. Cancelling returns an invalid color and `false`. `QColorDialog.new()` creates a Qt color dialog with its own signals. The system file picker keeps the system title bar. To request a Qt file dialog, set `qt.QFileDialog.Option.DontUseNativeDialog` before configuring the instance.

`QColorDialog.get_color()` 打开 Wing 取色器，返回颜色和确认状态。省略初始颜色或传入无效颜色时，使用取色器的默认颜色。取消时返回无效颜色和 `false`。`QColorDialog.new()` 创建带有原生 Qt 信号的颜色对话框。系统文件选择器保留系统标题栏。如需使用 Qt 文件选择器，在配置实例前设置 `qt.QFileDialog.Option.DontUseNativeDialog`。

```luau
local qt = require("@qt")
local progress = qt.QProgressDialog.new("Loading", "Cancel", 0, 100)
progress:set_minimum_duration(500)
progress:connect("canceled", function()
    print("Canceled")
end)
progress:set_value(0)
-- Call from the task's progress callback / 在任务进度回调中调用
local function update(value: number)
    if not progress:was_canceled() then
        progress:set_value(value)
    end
end
```

## Modules and type files / 模块与类型文件

Globals are reader, ctl, log, hex and ScriptMachine output functions. hex contains HexPosition, MetadataInfo, ErrFile and SelectionMode. QColor is color. Containers become tables with no List/Map aliases. Qt dialog names remain QMessageBox, QInputDialog, QFileDialog, QColorDialog and QProgressDialog. Methods follow snake_case.

Native value userdata uses `qtluau::QtValueRef<QString>` and `qtluau::QtValueRef<QByteArray>`; the Luau names remain `ustring` and `bytearray`. Use the framework's conversion API for ordinary strings and containers, with explicit UTF-8 at host text boundaries.

Native `QString` results return `ustring`, and `std::string` results return Luau `string`. Text parameters bound as `QString` or `std::string` accept `string | ustring`. A `string` passed to `QString` is decoded as UTF-8, and a `ustring` passed to `std::string` is encoded as UTF-8. A Luau `string` passed to `std::string` keeps its original bytes. Binary parameters use `QByteArray` and its existing byte representations. Use `text:size()` to count UTF-16 code units, `text:to_bytearray()` for UTF-8 bytes, and `text:to_utf8()` for a plain string table key.

Concatenation with `..` accepts either text type on either side and returns a UTF-8 Luau `string`. Use `text:equals("example")` to compare Qt text with a UTF-8 string or another `ustring`. The comparison is case-sensitive.

The host accepts `ustring` in the message passed to `assert`, the input to `tonumber`, the separator of `table.concat`, and the text arguments of `string` and `utf8` functions. For example, `string.find(text, pattern)` accepts either text type in both positions. String indices count UTF-8 bytes. Use `utf8.len(text)` to count Unicode code points. Binary packing, buffer operations and table keys follow the native Luau rules.

原生值 userdata 使用上述 QtValueRef 模板，Luau 名称仍为 ustring 和 bytearray；普通字符串及容器复用框架转换接口，宿主文本边界明确使用 UTF-8。

C++ 的 `QString` 返回值映射为 `ustring`，`std::string` 返回值映射为 Luau `string`。绑定中的 `QString` 和文本 `std::string` 入参都接受 `string | ustring`。传入 `QString` 的 `string` 按 UTF-8 解码，传入 `std::string` 的 `ustring` 按 UTF-8 编码。直接传入 `std::string` 的 Luau `string` 保留原始字节。二进制参数沿用 `QByteArray` 及其字节表示。使用 `text:size()` 计算 UTF-16 代码单元数，使用 `text:to_bytearray()` 获取 UTF-8 字节，使用普通字符串作为表键时调用 `text:to_utf8()`。

用 `..` 拼接时，两侧均可使用 `string` 或 `ustring`，结果为 UTF-8 Luau `string`。使用 `text:equals("示例")` 将 Qt 文本与 UTF-8 字符串或另一个 `ustring` 比较。比较区分大小写。

宿主的 `assert` 消息、`tonumber` 输入、`table.concat` 分隔符，以及 `string`、`utf8` 的文本参数均可直接传入 `ustring`。例如 `string.find(text, pattern)` 的两个参数都能混用两种文本类型。`string` 的位置按 UTF-8 字节计算，`utf8.len(text)` 按 Unicode 码点计数。二进制打包、缓冲区操作和表键沿用 Luau 原生规则。

公共值类型还有 bytearray、url、char、variant、regex。Qt 采用可配置的 6.9.0 API 基准；用较新 SDK 扫描旧基准时需要匹配的 QDoc 索引，仍应使用基准 SDK 进行最终兼容验证。
日期解析沿用接受 `ustring` 的四参数重载。绑定策略过滤映射到同一 Luau 签名的 `QStringView` 入口。

Named utilities json/xml/cbor/env/crypto/toast/service are globals by default; their optional require mode uses canonical builtin paths such as `require("@b/json")`. Select Qt binding groups with `framework_bindings`. Python scans SDK declarations to generate methods, constructors, conversions, dependency classes and matching definitions. Concrete document and service callbacks remain in host forwarding configuration. The Qt API baseline is 6.9.0. Scanning a newer SDK requires QDoc indexes that match that SDK. The binding policy keeps the four-argument date parsers that accept `ustring` by filtering the competing `QStringView` overloads.

构造生成绑定中的类时使用 `类型.new(...)`，例如 `qt.QPushButton.new("Open")` 和 `network.tcp_socket.new()`。全局值转换使用 `int64(value)`、`uint64(value)` 和 `ustring(value)`。实例方法使用冒号调用，例如 `button:set_text("Close")`。

Construct generated binding classes with `Type.new(...)`, for example `qt.QPushButton.new("Open")` and `network.tcp_socket.new()`. Use `int64(value)`, `uint64(value)`, and `ustring(value)` for global value conversions. Use colon syntax for instance methods, such as `button:set_text("Close")`.

原生插件通过 C++ SDK 的 `addConstructor` 注册构造函数。脚本使用 `TestPlugin.TestObj.new(7)`，插件的 `.d.luau` 在类表的 `new` 字段声明构造签名。

Native plugins register constructors with the C++ SDK's `addConstructor`. Scripts call `TestPlugin.TestObj.new(7)`. The plugin's `.d.luau` declares constructor signatures on the class table's `new` field.

剪贴板位于 `qt.QClipboard`，其扫描得到的实例方法通过 `QGuiApplication::clipboard()` 作为静态接口调用，例如 `qt.QClipboard.set_image(image)` 和 `qt.QClipboard.image()`；不提供独立的 clipboard 模块。`QImage` 等签名依赖由生成器递归发现。该实例提供者策略同样适用于其他 Qt 单例。

Clipboard is exposed as static `qt.QClipboard` functions through the configured `QGuiApplication::clipboard()` instance provider. Signature dependencies such as `QImage` are discovered recursively; no separate clipboard module is registered.

运行时通过 `registerBuiltinValue` 注册模块值。`definitionFiles()` 只返回公共定义，直接交给 LSP 初始化；`moduleFiles()` 返回精简模块类型入口，通过 LuauLanguageServer::InitializationOptions::builtinModuleFiles 交给语言服务器实例。运行时仅通过 registerBuiltinValue 注册值，不修改 WingLuauRequire 的文件解析路径，也不维护全局模块路径表。

CMake copies the shared definition and all module type entries beside the executable under luaudef. Change `WingLuauBind_DEFINITIONS_DIR` to choose another directory. Definitions are not Qt resources; the runtime resolves deployed paths relative to the executable directory.

Installation also deploys these files with their generated names through the `LuauDefinitions` component. On macOS they reside beside the executable inside the application bundle.

安装时通过 LuauDefinitions 组件部署相同名称的定义文件；macOS 放在应用包内的可执行文件旁。

## Add native classes / 增加原生类

Add an extensions rule with a header glob, explicit classes and public/access policy. For host-owned implementation/MOC, retain reference mode and compile_moc=false. Restricted members require meta-object or friend access. Use QDialog as the base for custom dialogs that expose dialog methods.

新增类可将 headers 设为整个目录的 glob，classes 维护暴露策略。private/protected 不绕过 C++ 权限；公共默认 public。容器属性赋值使用 table 快照，宿主保留 QObject 所有权和线程规则。需要暴露对话框方法的自定义窗口使用 QDialog 作为基类。详见框架的 docs/extensions.md。

## Validation / 验证

```sh
cmake -S tests/luaubindings -B build/bindings-tests -G Ninja
cmake --build build/bindings-tests --parallel 3
ctest --test-dir build/bindings-tests --output-on-failure
```

The tests generate a fresh project through the same CMake function, compile the real host resolver/LSP, check the shared definition and module file paths, and execute all utility modules. This does not replace a complete host build or a build with the baseline Qt SDK.

The generated host library omits execution and require helpers by default. Tests explicitly compile the framework execution support and use the real `WingLuauRequire`, registering module values under canonical `@b/` paths just like the application.

生成库默认不导出执行及 require 助手；测试显式编译框架执行支持，并使用真实宿主 WingLuauRequire 和 @b/ 模块路径，与应用保持一致。

独立测试与完整宿主构建分别验证、分别报告；静态库测试中的文档回调不等同于所有 GUI 文档操作已覆盖。

## Module exposure / 模块暴露

Modules keep their names in both modes. They are globals by default. Set `modules.<name>.require` to `true` to hide that global and import it through the host builtin require path. This project selects:

模块名称在两种模式下保持一致，默认直接公开为全局；将 `modules.<name>.require` 设为 `true` 后，只能通过宿主 builtin require 路径导入。本项目配置：

```json
"modules": { "qt": { "require": true } }
```

```luau
local qt = require("@b/qt")
qt.QClipboard.set_text("example")
local doc, error = json.from_json('{}')
```

`moduleFiles()` lists only require modules; the host registers these values through `WingLuauRequire::registerBuiltinValue`. Public globals and module type entries follow the same exposure policy. The existing cffi registration remains host-owned.

`moduleFiles()` 仅列出 require 模块，宿主通过 `WingLuauRequire::registerBuiltinValue` 注册模块值；全局声明与模块类型入口遵循同一暴露配置。既有 cffi 注册由宿主维护。

For fast registration regression checks, see `tests/luaubindings/smoke/README.md`. It reuses built dependencies and does not download or build the application.

快速注册自测见 `tests/luaubindings/smoke/README.md`，复用已构建依赖，不下载依赖或编译应用本体。

The module directory, main migration matrix, readonly env contract and generated reports are documented in [Luau modules](luau-modules.md).

完整模块目录、main 迁移矩阵、只读 env 契约及生成报告见 [Luau 模块](luau-modules.md)。


`generation.json` owns driver/output paths, source dependency patterns, native dependency roots and registration include settings. The framework CMake function implements the shared generation/link/copy/install steps. The former host-only CMake integration file has been removed.

`generation.json` 保存驱动与产物路径、源码依赖模式、原生依赖目录和注册 include 设置；框架通用函数负责生成、链接、复制和安装，已移除宿主专用 CMake 集成文件。

Exports serialize writers for the same output directory and generate in a private staging directory. Successful exports publish individual files atomically, keep unchanged timestamps and remove stale generated assets. Generation failures leave compiler inputs intact; host forwarding is included in the same staging step.

同一输出目录的生成任务互斥执行，并在隔离目录完成生成。成功后逐文件原子发布，保留未变文件时间戳并清理过期产物；生成失败不会破坏编译输入，宿主转发也在同一暂存步骤完成。

`scriptserviceapi.h/.cpp` is a native host service adapter, not generated binding code. The generator scans its real declaration and derives the callback contract, definitions and forwarding from configuration. Its implementation stays in the host; the native signature is not duplicated in configuration.

`scriptserviceapi.h/.cpp` 是宿主原生服务适配，不是生成绑定。generator 扫描真实声明，并按配置生成回调契约、定义和转发；原生行为保留在宿主，不在配置重复维护签名。

The generated symbol directory also records public type presentation names for all modules, including shared host values, callable namespaces and cffi types. Browse pages use those names at generation time. LSP hover, completion details and signature help use an optional Luau type-rendering callback, selected by the named type's identity and definition origin. This does not rename bindings, mutate frozen types or rewrite rendered text; unrelated plugin/user types and string singleton types retain their original names.

生成的符号目录同时记录所有模块的公开类型显示名，包括宿主共享值、可调用命名空间及 cffi 类型。浏览页在生成时使用这些名称；LSP 的 hover、补全详情和参数提示通过 Luau 可选类型渲染回调，依据命名类型及定义来源选择显示名。不重命名绑定、不修改冻结类型图，也不替换渲染后的文本；插件及用户的无关类型和字符串单例类型保持原样。
