# Luau 插件 / Luau plugins

## 包和入口 / Packages and entry points

普通插件放在应用或用户数据目录的 `plugin/*.wingplg`，设备插件放在 `devdrv/*.wingdrv`。脚本包与原生插件使用相同扩展名；宿主读取文件开头的 ZIP `PK` 魔数分流：ZIP 走脚本包校验和对应 SDK 适配器，其余文件走原生 QPluginLoader。带 `PK` 魔数但损坏或不满足包协议的文件直接拒绝，不重试原生加载。插件须在插件设置中启用；宿主检查脚本插件的 PUID 和依赖。原生插件继续校验声明的 SDK 版本及适用的证书。

Ordinary packages use `plugin/*.wingplg`; device packages use `devdrv/*.wingdrv`, under the application or user data directory. Script and native plugins share these extensions. A leading ZIP `PK` signature selects script-package validation and the corresponding SDK adapter; other files use native QPluginLoader. A damaged or invalid package with a `PK` signature is rejected without retrying as a native plugin. Enable their IDs in plugin settings. The host validates script plugin IDs and dependencies. Native plugins are checked against their declared SDK version and any applicable certificate requirements.

脚本插件使用统一 bundle 格式：根目录 `bundle.json` 指定精确入口和可执行模块清单，资源保留项目相对路径。项目描述、源码／字节码打包、资源、证书和完整目录结构见 [Luau 项目与 bundle](luau-projects.md)。
Script plugins use the common bundle format: root `bundle.json` declares the exact entry and executable modules; resources keep project-relative paths. See [Luau projects and bundles](luau-projects.md) for the full format, resource and certificate rules.

## 对象和生命周期 / Objects and lifecycle

```luau
local plugin = require("@b/plugin")
local P = assert(plugin.Plugin):extend()
function P:plugin_name() return "My Plugin" end
function P:plugin_comment() return "Example" end
function P:init() return true end
function P:event_closing() return true end
function P:unload() end
return P:new()
```

普通插件和设备插件都通过 `require("@b/plugin")` 获取当前插件 VM 的 API。旧入口中使用全局 `plugin` 的代码需要在文件开头添加 `local plugin = require("@b/plugin")`。普通脚本没有此模块。

Both plugin kinds import their VM's API with `require("@b/plugin")`. Add `local plugin = require("@b/plugin")` to older entry points that used the global. The module is available only in plugin VMs.

普通插件使用 `assert(plugin.Plugin)`，设备插件使用 `assert(plugin.DevicePlugin)`。断言将模块类型收窄到当前 VM 提供的基类。也可直接返回普通表或自行设置 metatable；宿主按 `self` 调用继承查找到的方法。`extend` 建立派生表，`new` 只建实例，初始化由宿主执行。名称和说明是必需方法。回调在入口加载后解析并固定，实例业务字段仍可修改。

Use `assert(plugin.Plugin)` for ordinary plugins and `assert(plugin.DevicePlugin)` for device plugins. The assertion narrows the module type to the base class provided by the current VM. Plain tables and custom metatables are also accepted. The host passes `self`, including for inherited methods. `new` creates an instance; only the host invokes initialization. Name and comment methods are required. Callback references are resolved after entry execution and then fixed; business fields remain mutable.

多个回调共享实例字段时，可定义一个状态类型，用 `function Plugin.init(self: State)` 显式声明接收者。Luau 的冒号方法会为每个方法分别推断 `self`。对于 Qt 控件，`typeof(qt.QToolButton.new())` 直接引用绑定提供的构造结果类型。参见 [Ribbon 插件示例](../examples/luau-project/plugin/main.luau)。

For state shared across callbacks, define a state type and annotate the receiver with `function Plugin.init(self: State)`. Luau infers the receiver of each colon method independently. Use `typeof(qt.QToolButton.new())` to reference the constructor's return type from the Qt binding. See the [Ribbon plugin example](../examples/luau-project/plugin/main.luau).

每插件独立 VM 和模块缓存，运行在 GUI 线程。初始化、关闭确认、UI 注册、绘制及设备回调不可 yield。`plugin.task.spawn(function() ... end)` 创建受管理任务，允许主动 yield，卸载时取消。无返回值事件排队，光标和选区事件合并待处理值，文件事件保持顺序。同步重入被拒绝；未捕获错误会停用插件；不设置脚本执行时限。

Each plugin owns a VM and module cache on the GUI thread. Synchronous callbacks cannot yield. `plugin.task.spawn` creates a managed task which may yield and is cancelled on unload. Void events are queued; pending cursor and selection events are coalesced, while file events retain their order. Synchronous reentry is rejected. Uncaught errors deactivate the plugin. Script execution has no time limit.

回调名称、签名及默认方法以维护的 [协议输入](../codegen/plugin_protocol.json) 为准，运行时查找表、默认基类、辅助函数注册和定义文件由该输入生成。

The maintained [protocol input](../codegen/plugin_protocol.json) supplies callback names, signatures and defaults. Lookup descriptors, base methods, helper registration and definitions are generated from it.

## 服务和 UI / Services and UI

`plugin.reader`、`plugin.ctl`、`plugin.log`、`plugin.toast`、`plugin.service` 复用 SDK 扫描出的服务签名，绑定所属插件 sender。设备插件不提供普通编辑器的 reader/ctl。`plugin.settings.get/set` 访问插件自己的设置。

Scanned SDK services bind the actual plugin sender. Device plugins do not expose ordinary editor reader/ctl services. Settings belong to the individual plugin.

```luau
local plugin = require("@b/plugin")
plugin.service.export({
    add = function(self, left, right) return left + right end,
})
```

服务可在入口或初始化阶段导出，初始化结束后固定。现有 `service.invoke_service` / `plugin.service.invoke_service` 转发到脚本服务；参数与结果通过 Qt 值转换，不跨 VM 传递 LuaRef。表转换沿用 WingLuauQt 的深度、循环及容器检查，不支持的 userdata 明确失败。

Services may be exported during entry execution or initialization, and freeze afterwards. Existing service invocation routes dispatch to script services. Qt value conversion transfers arguments and results without sharing LuaRef objects; WingLuauQt conversion limits and cycle checks remain in force. Unsupported userdata fails explicitly.

宿主在注册时去除服务名、界面名称及 ID 的首尾空白。导出服务时，空名称、含空字符的名称或清理后重名会使本次 `plugin.service.export` 整批失败。此前已导出的服务仍可使用。

The host trims service names, UI labels and IDs during registration. An empty name, embedded NUL or duplicate after trimming rejects the entire `plugin.service.export` call. Earlier exports remain available.

普通插件的 `init` 成功后，宿主调用 `on_register_events` 取得事件掩码。仅在有主窗口时，宿主才调用 `on_register_host_service` 取得 UI 描述。两个回调都可省略，每次加载各自最多调用一次，均不可 yield。将插件专用控件的构造放在 UI 回调里。只有事件订阅的插件可以省略整个 UI 回调。

After a successful `init`, the host calls `on_register_events` for the event mask. It requests UI descriptions through `on_register_host_service` only when a main window is available. Both callbacks are optional, synchronous and called at most once per load. Construct plugin controls in the UI callback. Event-only plugins can omit it.

- `ribbon_tools`: `{category, display_name, toolboxes = {{name, tools = {QToolButton, ...}}}}` 的列表 / a list of category/toolbox descriptions.
- `dock_widgets`: `{id, name, widget, area}` 的列表 / a list of dock descriptions.
- `hex_context_menu`: QMenu 或 nil / a QMenu or nil.
- `setting_pages` 返回设置页描述列表。可选的 `icon` 提供页面图标，`show_in_ribbon = true` 在 Ribbon 设置入口中显示该页。页面支持 `restore`、`discard`、`contain_unsaved_changes` 和 `highlight_unsaved_change`。 / Returns setting-page descriptions. Optional `icon` supplies the page icon, and `show_in_ribbon = true` includes the page in the Ribbon settings menu. The same restore, discard, dirty-state, and highlight callbacks apply.
- `number_table_items` 返回 `{display_name, format}` 列表。格式化回调 `format(self, bytes, little_endian)` 接收当前光标处最多 32 字节的原始数据及当前端序，必须同步返回显示文本；文件尾可能不足 32 字节。所有回调共享同一次文档读取。 / `number_table_items` is a list of `{display_name, format}` entries. `format(self, bytes, little_endian)` receives up to 32 raw bytes at the current cursor and the active endianness, and must synchronously return display text; fewer bytes may be available at EOF. All formatters share one document read.
- `editor_view_widgets` 返回 `{id, name, create, icon?}` 列表。`create(self, source?)` 返回新视图状态 `{widget, modified_document?, load_state?, save_state?, has_unsaved_state?, set_saved?, toggled?, on_closing?, on_work_space_notify?}`。克隆时 `source` 是原视图状态，可用于共享文本等数据。设置 `modified_document` 后，宿主在该 QTextDocument 的修改状态改变时刷新编辑器的未保存标记。
- `editor_view_widgets` returns a list of `{id, name, create, icon?}`. `create(self, source?)` returns a fresh view state with the fields above. When cloning, `source` is the original view state and can supply shared data such as a text document. Set `modified_document` to refresh the editor's unsaved marker when that QTextDocument's modification state changes.

从 `qt.Qt` 按枚举类型选取 Qt 常量。用 `bit32.bor` 组合标志。
文本编辑器的 `document()` 返回 `QTextDocument`，可直接读取和更新修改状态。

Select Qt constants by enum type under `qt.Qt`. Combine flags with `bit32.bor`.
A text editor’s `document()` returns a `QTextDocument` with methods for reading
and updating its modification state.

```luau
local qt = require("@b/qt")
local align = qt.Qt.AlignmentFlag
local label = qt.QLabel.new()
label:set_alignment(bit32.bor(align.AlignRight, align.AlignVCenter))

local editor = qt.QPlainTextEdit.new()
local document = editor:document()
if document:is_modified() then
    print(document:character_count())
end
```

使用 `@s/ribbon` 创建标签页、按钮组和按钮。内置分类使用 `ribbon.Category`，自定义分类提供稳定 ID 和显示名称。按钮选项支持标准图标、tooltip 和快捷键。创建按钮需要 GUI。

Use `@s/ribbon` to create tabs, groups, and buttons. Use `ribbon.Category` for built-in tabs. Pass a stable ID and display name for a custom tab. Button options support standard icons, tooltips, and shortcuts. Button creation requires a GUI.

```luau
local hostservice = require("@s/hostservice")
local ribbon = require("@s/ribbon")

function P:on_register_events()
    return hostservice.events(hostservice.Event.AppReady, hostservice.Event.AppClosing)
end

function P:on_register_host_service(): plugin.HostServices
    local button = ribbon.create_tool_button("Inspect", function()
        self:inspect()
    end)
    local services = hostservice.create()
    hostservice.add_ribbon_toolbox(services,
        ribbon.create_ribbon_toolbox(ribbon.Category.Plugin,
            ribbon.create_toolbox("Inspection", button)))
    return services
end
```

注册自定义数值行时，使用 `create_number_table_item(display_name, format)` 构建描述，再通过 `add_number_table_item(services, item)` 添加。格式化函数同步运行且不可 yield；返回空文本会显示占位符 `-`。卸载或停用插件时，宿主会移除其注册行。

下面的示例按有符号 32 位 `time_t` 读取 Unix 时间戳，并以 UTC 显示。
The example reads a signed 32-bit `time_t` Unix timestamp and displays it in UTC.

```luau
local hostservice = require("@s/hostservice")

local function format_time(self: hostservice.NumberTableItem, bytes: string, little_endian: boolean): string
    if #bytes < 4 then
        return ""
    end
    local seconds = string.unpack(little_endian and "<i4" or ">i4", bytes)
    return os.date("!%Y-%m-%dT%H:%M:%SZ", seconds) or ""
end

function P:on_register_host_service(): plugin.HostServices
    local services = hostservice.create()
    local item = hostservice.create_number_table_item("time_t", format_time)
    hostservice.add_number_table_item(services, item)
    return services
end
```

用 `hostservice.create()` 创建描述，依次调用 `add_ribbon_toolbox`、`add_dock_widget`、`set_hex_context_menu`、`add_setting_page`、`add_number_table_item` 或 `add_editor_view_widget`。按需使用 `ribbon.create_button_options(icon?, tooltip?, shortcut?)`、`hostservice.create_setting_page(id, name, widget)` 和 `editorview.create_view_state(widget, document?)`，在返回的对象上设置回调。完整示例见[字节摘要插件](../examples/luau-project/plugin/main.luau)。

To register a custom number row, build a description with `create_number_table_item(display_name, format)` and add it using `add_number_table_item(services, item)`. The formatter is synchronous and cannot yield; an empty result displays the `-` placeholder. The host removes a plugin's rows when it is unloaded or deactivated.

Start with `hostservice.create()`. Add UI items individually using the helpers above. Use `ribbon.create_button_options`, `hostservice.create_setting_page`, `hostservice.create_number_table_item` and `editorview.create_view_state` to construct typed descriptions, then assign optional callbacks as shown in the [byte summary plugin](../examples/luau-project/plugin/main.luau).

使用 `@s/dock` 的 `create_dock_widget(id, label, widget, area)` 创建停靠窗口描述，也可省略 `label`。使用 `dock.Area` 选择位置。`@s/url` 提供 `file_url`、`device_url` 和 `workspace_url`，返回可直接传给宿主 API 的 `QUrl`。

Use `@s/dock` to create dock descriptions with `create_dock_widget(id, label, widget, area)`. The label is optional. Use `dock.Area` to choose a location. The `@s/url` functions `file_url`, `device_url`, and `workspace_url` return `QUrl` values for host APIs.

使用 `@s/editorview` 的 `create_editor_view_widget(id, name, create, icon?)` 创建编辑器视图工厂，在 `editor_view_widgets` 中返回工厂列表。

Use `create_editor_view_widget(id, name, create, icon?)` from `@s/editorview` to create a factory and return it in the `editor_view_widgets` list.

绘制回调得到作用域受限的 PaintContext 和借用控件，提供 draw_text、draw_line、fill_rect、set_pen；PaintContext 在回调结束后失效。不得复用同一 QWidget 作为多个编辑器视图的内容。

Painting receives a scoped PaintContext and borrowed widget. The paint facade expires after the callback. A view factory must create fresh content for each editor instance.

## 设备 IO / Device IO

**仅设备插件**有 `plugin.IODevice` 和 `plugin.io`。普通插件及普通脚本继续使用现有 WingLuauQt 文件系统路径，原有覆盖限制不变。

**Only device plugins** receive the dedicated IO type and factories. Ordinary plugins and scripts retain the existing filesystem restrictions.

```luau
local plugin = require("@b/plugin")
local backend = plugin.io.open_file(path, 3) -- QIODevice::ReadWrite
local bytes = backend:read(256)
backend:seek(0)
backend:write(bytes)
backend:close()
```

包装层使用独立 QFile 后端，显式打开模式决定能否覆盖，不隐式添加截断模式。通用方法包括 read、read_all、write、seek、pos、size、at_end、is_open、is_readable、is_writable、is_sequential、open_mode、error_string、close。flush/resize 只用于支持它们的文件后端。

The facade uses an independent QFile backend. Explicit open modes control overwriting; truncation is not added implicitly. File-specific operations reject incompatible backends.

生成的 `_plugin_device_io`、`_plugin_device_types`、`_plugin_paint` 模块与其他绑定模块一样开放导入和类型补全，不根据模块名称判断权限。IO 工厂始终由宿主绑定到所属 VM 的真实上下文；普通脚本或普通插件调用时返回设备插件上下文不可用错误。设备专用 IO 和绘制包装不可自由构造，实例操作继续检查上下文、线程和有效期。

Generated `_plugin_device_io`, `_plugin_device_types` and `_plugin_paint` modules support imports and type completion like other binding modules, without name-based permission filtering. IO factories are bound by the host to their VM's actual context and reject ordinary scripts and plugins with an unavailable device-plugin context error. Device IO and painting wrappers cannot be freely constructed; operations continue to validate context, thread and lifetime.

`plugin.io.wrap(handle)` 只接受宿主授予当前设备插件的不透明句柄。底层销毁、授权撤销、插件停用或跨插件使用均不能继续访问；借用后端不改变宿主所有权，关闭能力单独授权。该包装不可作为普通 qt.QIODevice 或跨 VM 值传递。

Wrapping requires an opaque host grant for the current device plugin. Destruction, revocation and deactivation invalidate access. Borrowed devices retain host ownership and require an explicit close grant. The wrapper is not an ordinary qt.QIODevice and cannot cross VMs.

`on_open_file(self, path)` 返回设备表：read、size 必需，可写设备提供 write，随机访问设备提供 seek；close 可选。writable、sequential、keep_size、locked、overwrite 是设备状态字段。读返回字节数据；空字节表示 EOF，nil 与 error_string 表示读取失败；写返回数量或 -1。宿主校验长度并维护 QIODevice 状态。

The returned device table supplies read/size and capability-dependent write/seek methods, with an optional close callback. Empty bytes indicate EOF; nil plus error_string indicates read failure. Writes return a count or -1. The host validates sizes and maintains QIODevice state.

## 构建和打包 / Building and packaging

```sh
WingHexExplorer2 --package examples/plugins/hello/hello.wluaproj -o /tmp/hello.wingplg
WingHexExplorer2 --package examples/plugins/device/device.wluaproj --bytecode -o /tmp/device.wingdrv
```

默认打包源码，字节码模式必须显式指定 `--bytecode`。不再支持旧 manifest.json 包或目录直接打包。完整流程见 [项目文档](luau-projects.md)。
Source is the default; use `--bytecode` explicitly to compile modules. Legacy manifest.json archives and directory-only packaging are no longer supported. See the [project guide](luau-projects.md).

## 资源接口 / Resource APIs

`plugin.info` 为只读插件元数据，`plugin.resources.read/path` 保留原有接口。统一标准库 `@s/bundle` 的 `info/read/list` 同时适用于脚本项目、脚本包及两类插件；读取路径相对于包根目录，资源无需释放到磁盘。
`plugin.info` is read-only metadata and `plugin.resources.read/path` retain their interfaces. Shared standard-library `@s/bundle` functions `info/read/list` support projects, script bundles and both plugin kinds, using root-relative resource paths without disk extraction.
