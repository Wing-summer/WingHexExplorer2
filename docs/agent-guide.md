# AI 智能体项目索引与功能指南 / AI Agent Project Index and Feature Guide

本文是供 AI 智能体快速定位代码、理解功能边界及选择验证方式的仓库导航。它描述主要目录和当前架构，不替代具体 API 文档、代码或构建配置；若文档与实现不一致，以当前源码和 CMake 配置为准。

This guide helps AI agents locate code, understand feature boundaries, and
choose validation. It describes the main directories and current architecture;
it does not replace API documentation, source code, or build configuration. If
documentation and implementation disagree, follow the current source and CMake
configuration.

## 开始工作 / Start here

1. Read [`AGENTS.md`](../AGENTS.md) for repository conventions and workspace
   editing constraints.
2. Read [`CONTRIBUTING.md`](../CONTRIBUTING.md) for contribution and commit
   requirements. Check [`CODE_OF_CONDUCT.md`](../CODE_OF_CONDUCT.md) and
   [`SECURITY.md`](../SECURITY.md) when relevant.
3. Use [`src/README.md`](../src/README.md) for source placement and
   [`tests/README.md`](../tests/README.md) for test guidance.
4. Read the focused topic in [`docs/`](./) before changing a documented
   subsystem. Search the code and trace its current call path before editing.

1. 阅读 [`AGENTS.md`](../AGENTS.md)，了解项目规范及工作区改动约束。
2. 阅读 [`CONTRIBUTING.md`](../CONTRIBUTING.md) 了解贡献和提交要求；按需查阅
   [`CODE_OF_CONDUCT.md`](../CODE_OF_CONDUCT.md) 与
   [`SECURITY.md`](../SECURITY.md)。
3. 使用 [`src/README.md`](../src/README.md) 选择源码位置，使用
   [`tests/README.md`](../tests/README.md) 了解测试要求。
4. 修改已有专题前先读 [`docs/`](./) 中对应文档；搜索代码并跟踪实际调用路径后再编辑。

## 项目概览 / Project overview

WingHexExplorer2 is a cross-platform Qt 6 desktop hex editor written primarily
in C++. The main executable combines the editor UI, binary-document support,
plugin hosting, and Luau scripting. Startup also offers standalone comparison,
script-editor, script-build, one-shot headless, and live headless-service modes.
The public native plugin SDK is maintained separately in the `WingPlugin`
submodule.

WingHexExplorer2 是以 C++ 为主、基于 Qt 6 的跨平台桌面十六进制编辑器。主程序集成编辑器
界面、二进制文档、插件宿主和 Luau 脚本；启动入口还支持独立比较、脚本编辑、脚本构建、
一次性无头执行和常驻无头服务。公开原生插件 SDK 位于独立的 `WingPlugin` 子模块。

### 主要执行路径 / Main execution path

- [`main.cpp`](../main.cpp) loads environment configuration first, parses
  startup options, initializes Qt, and routes requests to the full application,
  standalone modes, headless runner, or script build.
- `src/class/application/` owns application lifecycle and services.
  `AppManager` coordinates full-app initialization; startup-mode and headless
  runners keep non-GUI workflows separate from the main window.
- `src/dialog/mainwindow.*` and related `src/dialog/` files assemble the main
  window and feature dialogs. `src/control/` supplies widgets and editor
  controls; `src/model/` supplies Qt Model-View models.
- `src/class/file/` and `3rdparty/QHexView/` provide document/file and hex-view
  behavior. `src/class/diff/` and `src/control/diffrenderer.*` implement
  comparison support.
- `src/luau/` contains the host scripting integration. Runtime and registration
  code is under `runtime/` and `plugin/`; language-server analysis is under
  `lsp/`.
- `src/class/plugin/` is the application-side native plugin host.
  `WingPlugin/` is the public native SDK; `src/luau/plugin/` implements
  script-plugin support.

- [`main.cpp`](../main.cpp) 首先加载环境配置，再解析启动参数并初始化 Qt，随后分派到完整应用、
  独立模式、无头运行器或脚本构建路径。
- `src/class/application/` 管理应用生命周期及服务。`AppManager` 协调完整应用初始化；
  启动模式和无头运行器使非 GUI 工作流与主窗口分离。
- `src/dialog/mainwindow.*` 及其他 `src/dialog/` 文件组装主窗口和功能对话框；
  `src/control/` 提供控件和编辑器控件；`src/model/` 提供 Qt Model-View 数据模型。
- `src/class/file/` 与 `3rdparty/QHexView/` 提供文档/文件及十六进制视图能力；
  `src/class/diff/` 和 `src/control/diffrenderer.*` 实现比较功能。
- `src/luau/` 集成宿主脚本功能。运行时和注册代码位于 `runtime/`、`plugin/`；
  语言服务器分析位于 `lsp/`。
- `src/class/plugin/` 是应用侧原生插件宿主；`WingPlugin/` 是公开原生 SDK；
  `src/luau/plugin/` 实现脚本插件支持。

### 功能定位 / Feature map

| 功能 / Feature | 优先查看 / First places to inspect |
| --- | --- |
| 十六进制文档、编辑、缓冲区、书签 / Hex document, editing, buffer, bookmarks | `3rdparty/QHexView/`, `docs/piecebuffer.md`, `src/model/bookmarksmodel.*`, `WingPlugin/winghexdocument.*` |
| 文件加载、访问、最近文件、工作区 / File loading, access, recent files, workspace | `src/class/file/`, `docs/workspace-format.md`, `tests/workspace/` |
| 二进制比较 / Binary comparison | `src/class/diff/`, `src/control/diffrenderer.*`, `docs/startup-modes.md`, `tests/diff/` |
| 原生插件与 SDK / Native plugins and SDK | `src/class/plugin/`, `WingPlugin/`, `TestPlugin/`, `TestDepPlugin/` |
| Luau 运行时、绑定和库 / Luau runtime, bindings, libraries | `src/luau/runtime/`, `src/luau/scriptbindingengine.*`, `codegen/`, `luaulib/`, `docs/luau-bindings.md`, `docs/luau-modules.md` |
| 脚本编辑器、补全和 LSP / Script editor, completion, LSP | `src/control/editor/`, `src/luau/lsp/`, `docs/luau-projects.md`, `tests/luaulsp/` |
| Luau 插件、设备和包 / Luau plugins, devices, packages | `src/luau/plugin/`, `WingPlugin/`, `docs/luau-plugins.md`, `tests/luauplugins/` |
| 无头执行与脚本服务 / Headless execution and script service | `src/class/application/headlessrunner.*`, `src/class/application/scriptservice.*`, `docs/headless.md`, `tests/headless/` |
| 更新检查与发行包 / Update checks and release assets | `src/class/application/wingupdater.*`, `src/dialog/updateavailabledialog.*`, `docs/update-checks.md`, `tests/updater/` |
| 设置、主题和本地化 / Settings, themes, localization | `src/class/settings/`, `src/settings/`, `theme/`, `lang/`, `docs/i18n.md`, `docs/icons.md` |
| 启动与应用模式 / Startup and application modes | `main.cpp`, `src/class/application/`, `docs/startup-modes.md`, `docs/startup-performance.md` |
| 插件文档 API / Plugin document API | `WingPlugin/winghexdocument.*`, `src/class/file/documentloader.*`, `docs/hexdoc.md`, `tests/plugindocument/`, `tests/hexdoc/` |

## 目录索引 / Directory index

The tree lists maintained project areas. Build directories, generated files,
IDE state, caches, and local-only artifacts are intentionally excluded.

以下目录树列出项目维护的主要区域。构建目录、生成文件、IDE 状态、缓存及其他本地文件不属于
源码索引。

```text
.
├── main.cpp                  Application entry point / 应用入口
├── CMakeLists.txt            Main build, options, targets and source lists / 主构建配置
├── cmake/                    Build helpers and dependency integration / 构建辅助与依赖集成
├── codegen/                  Luau binding-generation JSON policy / Luau 绑定生成配置
├── docs/                     Architecture and feature guides / 架构与功能文档
├── examples/                 Scripts, plugins, projects and network examples / 脚本示例
│   ├── file-structure/
│   ├── headless/
│   ├── luau-project/
│   ├── network/
│   ├── plugins/
│   └── script-repository/
├── images/                   Application artwork and completion images / 应用图片和补全图
├── .github/                  Issue templates and CI workflows / Issue 模板和 CI 工作流
├── lang/                     Built-in English and Chinese locale resources / 内置语言资源
│   ├── builtin/
│   ├── zh_CN/
│   └── zh_TW/
├── luaulib/                  Luau modules shipped with the app / 随应用部署的 Luau 库
├── ShareMemoryDrv/           Optional shared-memory device plugin / 可选共享内存设备插件
├── src/                      Main application and feature source / 应用与功能源码
│   ├── class/                Application and non-widget services / 应用及非控件服务
│   ├── control/              Widgets, editors, delegates and view helpers / 控件与视图辅助
│   ├── dialog/               Main window and feature/common dialogs / 主窗口与对话框
│   ├── luau/                 Runtime, script plugins and language service / 运行时与语言服务
│   ├── model/                Qt Model-View models / Qt 数据模型
│   ├── settings/             Settings-page UI / 设置页面
│   ├── snippets/             Editor snippets / 编辑器片段
│   └── widgetframe/          Frameless window and title-bar helpers / 无边框窗口辅助
├── TestDepPlugin/            Test plugin dependency / 测试插件依赖
├── TestPlugin/               Native test plugin and UI fixtures / 原生测试插件
├── tests/                    Regression tests and host probes / 回归测试与宿主探针
├── theme/                    Dark/light artwork and stylesheets / 深浅主题资源
├── tools/                    Generators, validators and migration utilities / 生成、校验和迁移工具
├── 3rdparty/                 Third-party submodules and integrated libraries / 第三方组件
└── WingPlugin/               Public native plugin SDK submodule / 公开原生插件 SDK 子模块
```

### `src/` 子目录职责 / `src/` responsibilities

Detailed placement rules are maintained in [`src/README.md`](../src/README.md).
This summary is for navigation; do not move a type into a different layer
merely because it is used by that layer.

详细归类规则维护在 [`src/README.md`](../src/README.md)。下表用于导航；类型被某层调用，并不
意味着它应被移动到该层。

| 目录 / Directory | 职责 / Responsibility |
| --- | --- |
| `src/class/application/` | App lifecycle, logging, crash handling, startup, terminal and script services / 应用生命周期、日志、崩溃、启动、终端和脚本服务 |
| `src/class/diff/` | Binary diff sources, algorithms and constants / 二进制比较数据源、算法和常量 |
| `src/class/file/` | Document loading, access checks, utilities, recent files, workspaces and memory filesystem / 文档加载、访问检查、最近文件、工作区和内存文件系统 |
| `src/class/layout/` | Dock/window layout persistence / 停靠与窗口布局持久化 |
| `src/class/plugin/` | Native plugin loading and host registration / 原生插件加载和宿主注册 |
| `src/class/security/` | Certificate and trust-related support / 证书及信任支持 |
| `src/class/settings/` | Settings persistence, language, theme and metadata / 设置持久化、语言、主题和元数据 |
| `src/class/util/` | Non-widget reusable utilities / 非控件通用辅助 |
| `src/control/common/` | Shared widget helpers / 控件通用辅助 |
| `src/control/console/` | Script console and highlighting / 脚本控制台和高亮 |
| `src/control/delegate/` | Item-view delegates / 项目视图委托 |
| `src/control/docking/` | Docking factories and tab extensions / 停靠工厂和标签页扩展 |
| `src/control/editor/` | Code editor, LSP adapters, completion, project view and editing behavior / 代码编辑器、LSP 适配、补全、项目视图和编辑行为 |
| `src/control/` root | Hex-view controls, search, navigation, diff rendering and reusable widgets / 十六进制控件、搜索、导航、比较绘制和通用控件 |
| `src/dialog/common/` | Common file, input and message dialog wrappers / 通用文件、输入和消息对话框封装 |
| `src/luau/lsp/` | Language-server protocol, type helpers, symbols and semantic analysis / 语言服务器协议、类型、符号和语义分析 |
| `src/luau/plugin/` | Script-plugin packaging, adapters and runtime / 脚本插件包、适配器和运行时 |
| `src/luau/runtime/` | Script execution, machine, scheduler, file system and services / 脚本执行、虚拟机、调度、文件系统和服务 |
| `src/luau/` root | Binding engine, build/configuration, debugger, formatter and Luau types / 绑定、构建配置、调试器、格式化和类型 |
| `src/model/` | Bookmarks, metadata, search, diff, debugger and script-file models / 书签、元数据、搜索、比较、调试和脚本文件模型 |
| `src/settings/` | Settings UI forms and setting declarations / 设置界面表单和设置声明 |
| `src/widgetframe/` | Frameless helper, title bar and window buttons / 无边框辅助、标题栏和窗口按钮 |

Key boundaries: `src/class/settings/` owns settings data/services while
`src/settings/` owns settings UI; `src/luau/lsp/` owns language-service logic
while `src/control/editor/` connects it to editor UI. Keep shared document
loading independent from widget installation. Preserve SDK, plugin metadata,
resource, translation, and script API contracts.

边界提示：`src/class/settings/` 管理设置数据和服务，`src/settings/` 管理设置界面；
`src/luau/lsp/` 实现语言服务逻辑，`src/control/editor/` 将其接入编辑器。共享文档加载能力应
与控件安装分离。保持 SDK、插件元数据、资源、翻译及脚本 API 契约不变。

### 根目录资源 / Root resources

| 路径 / Path | 用途 / Purpose |
| --- | --- |
| `resources.qrc`, `resource.h`, `favicon.rc` | Qt resources, resource identifiers and Windows icon / Qt 资源、资源标识符和 Windows 图标 |
| `lang/` | Built-in locale descriptions and `zh_CN`/`zh_TW` translation catalogs / 内置语言说明及简繁中文翻译 |
| `images/` | Application graphics and editor completion illustrations / 应用图片和编辑器补全插图 |
| `theme/dark/`, `theme/light/` | Theme stylesheets and icons; `theme/breeze.qrc` embeds theme resources / 主题样式和图标；`theme/breeze.qrc` 嵌入主题资源 |
| `luaulib/` | Built-in Luau library modules and vendored module sources / 内置 Luau 库和随附模块源码 |
| `codegen/` | JSON inputs to generated Luau binding integration / Luau 绑定集成的 JSON 输入 |
| `cmake/` | Project CMake helper modules / 项目 CMake 辅助模块 |

### 插件和工具 / Plugins and tools

- `WingPlugin/` is a git submodule and the public native SDK. Inspect its
  submodule worktree before editing; its API and license differ from the host
  application.
- `TestPlugin/` and `TestDepPlugin/` are optional native test plugins. The
  shared-memory device plugin is `ShareMemoryDrv/`; it is not part of the
  default target unless its CMake option is enabled.
- `tools/` contains Luau binding and library generators, translation checks,
  startup benchmarking, certificate tooling, plugin packaging/protocol
  helpers, and the optional `wingpro-migrate` workspace migration tool.
- `examples/` contains binary-format scripts, headless RPC/timer examples,
  Luau project layouts, plugin examples, script-repository samples, and TCP,
  UDP, TLS and local-socket examples. Read the directory READMEs before running
  them.

- `WingPlugin/` 是公开原生 SDK 的 git 子模块。编辑前检查子模块自身工作区；其 API 和许可证
  与应用宿主不同。
- `TestPlugin/` 与 `TestDepPlugin/` 是可选原生测试插件。共享内存设备插件位于
  `ShareMemoryDrv/`；除非启用对应 CMake 选项，否则它不属于默认目标。
- `tools/` 包含 Luau 绑定和库生成器、翻译检查、启动基准、证书工具、插件打包/协议辅助及可选
  `wingpro-migrate` 工作区迁移工具。
- `examples/` 包含二进制格式脚本、无头 RPC/定时任务、Luau 项目布局、插件、脚本仓库及 TCP、
  UDP、TLS、本地 socket 示例。运行前阅读各目录说明。

### 第三方组件 / Third-party components

The following four directories are integrated, non-submodule code treated as
project-owned for repository maintenance: `3rdparty/QHexView/`,
`3rdparty/QConsoleWidget/`, `3rdparty/QWingRibbon/`, and
`3rdparty/qtsingleapplication/`. Other entries are submodules; respect their
upstream boundaries, licenses, and local changes.

以下四个目录是按项目自有代码维护的非子模块集成代码：`3rdparty/QHexView/`、
`3rdparty/QConsoleWidget/`、`3rdparty/QWingRibbon/` 和
`3rdparty/qtsingleapplication/`。其余条目是子模块；遵守其上游边界、许可证并保留本地改动。

| 目录 / Directory | 用途 / Role |
| --- | --- |
| `3rdparty/CRaC/` | Compile-time oriented CRC calculation library / 编译期优化的 CRC 计算库 |
| `3rdparty/LuaBridge3/` | Lua C++ binding library used by the host / 宿主使用的 Lua C++ 绑定库 |
| `3rdparty/QConsoleWidget/` | Integrated scripting console widget / 集成脚本控制台控件 |
| `3rdparty/QHexView/` | Hex document and view implementation / 十六进制文档和视图实现 |
| `3rdparty/QWingRibbon/` | Ribbon UI components / Ribbon 界面组件 |
| `3rdparty/Qt-Advanced-Docking-System/` | Docking framework / 停靠框架 |
| `3rdparty/WingCodeEdit/` | Code editor component / 代码编辑器组件 |
| `3rdparty/WingLuauQt/` | Generic Luau/Qt integration and binding generator / 通用 Luau/Qt 集成和绑定生成框架 |
| `3rdparty/cffi-luau/` | Luau FFI integration / Luau FFI 集成 |
| `3rdparty/cpptrace/` | C++ stack-trace support / C++ 堆栈跟踪支持 |
| `3rdparty/luau/` | Luau language/runtime / Luau 语言和运行时 |
| `3rdparty/qmicroz/` | Compression/archive support / 压缩与归档支持 |
| `3rdparty/qtsingleapplication/` | Single-instance Qt integration / Qt 单实例集成 |
| `3rdparty/qwindowkit/` | Optional frameless-window platform support / 可选无边框窗口平台支持 |

## 专题文档索引 / Topic documentation index

| 主题 / Topic | 文档 / Guide |
| --- | --- |
| 启动模式、独立比较/脚本/无头执行 / Startup and standalone modes | [`startup-modes.md`](./startup-modes.md), [`headless.md`](./headless.md) |
| 启动计时和性能分析 / Startup timing and profiling | [`startup-performance.md`](./startup-performance.md) |
| 十六进制文档脚本 API / Hex document scripting API | [`hexdoc.md`](./hexdoc.md) |
| Piece Tree 缓冲区、内存、线程和撤销 / Piece-tree buffer, memory, threading, undo | [`piecebuffer.md`](./piecebuffer.md) |
| 工作区与旧格式迁移 / Workspaces and legacy migration | [`workspace-format.md`](./workspace-format.md) |
| Luau 宿主绑定、模块、项目和仓库 / Luau bindings, modules, projects, repositories | [`luau-bindings.md`](./luau-bindings.md), [`luau-modules.md`](./luau-modules.md), [`luau-projects.md`](./luau-projects.md), [`script-repositories.md`](./script-repositories.md) |
| Luau 插件、文件系统和网络 / Luau plugins, filesystem and networking | [`luau-plugins.md`](./luau-plugins.md), [`luau-filesystem.md`](./luau-filesystem.md), [`luau-network.md`](./luau-network.md) |
| Luau/文档集成验证 / Luau and document integration validation | [`luau-validation.md`](./luau-validation.md) |
| 表格视图扩展 / Table-view extensions | [`qtableviewext.md`](./qtableviewext.md) |
| 界面文案、翻译、主题和图标 / UI text, translations, themes and icons | [`i18n.md`](./i18n.md), [`icons.md`](./icons.md) |

## 测试套件索引 / Test-suite index

All tests live under [`tests/`](../tests/). Use the suite README where one
exists; otherwise inspect its CMake and test files for configure/build/run
commands and required Qt modules. A standalone regression target passing does
not imply that the full GUI application was built or manually exercised.

所有测试位于 [`tests/`](../tests/)。有测试套件 README 时以其为准；没有 README 时检查该套件的
CMake 和测试文件以确认配置、构建、运行命令及 Qt 模块依赖。独立回归目标通过，不代表完整
GUI 应用已构建或完成人工交互检查。

| 目录 / Directory | 主要覆盖 / Primary coverage |
| --- | --- |
| `tests/ads/` | Docking serialization, restore and layout performance / 停靠状态序列化、恢复和布局性能 |
| `tests/background/` | Background script environments and output panel / 后台脚本环境和输出面板 |
| `tests/diff/` | Binary comparison, read sessions, budgets and host integration / 二进制比较、读取会话、预算和宿主集成 |
| `tests/headless/` | Startup modes, headless execution, service protocol and process behavior / 启动模式、无头执行、服务协议和进程行为 |
| `tests/hexdoc/` | Hex-document binding generation, forwarding and runtime probes / 十六进制文档绑定生成、转发和运行探针 |
| `tests/i18n/` | Language loading, fallback, plugin catalogs and UI probes / 语言加载、回退、插件目录和界面探针 |
| `tests/luaubindings/` | Generated binding contracts, native callbacks and registration / 生成绑定契约、原生回调和注册 |
| `tests/luauindentation/` | Luau indentation, editor transactions and console handling / Luau 缩进、编辑器事务和控制台处理 |
| `tests/luaulib/` | Standard Luau library generation and integration / Luau 标准库生成和集成 |
| `tests/luaulsp/` | Diagnostics, completion, types, themes and module resolution / 诊断、补全、类型、主题和模块解析 |
| `tests/luauplugins/` | Script-plugin build, packaging, runtime and device behavior / 脚本插件构建、打包、运行时和设备行为 |
| `tests/plugindocument/` | Plugin document handles, lifecycle and host integration / 插件文档句柄、生命周期和宿主集成 |
| `tests/qhexview/` | Hex-view behavior, piece buffer, editing and undo / 十六进制视图、Piece Tree、编辑和撤销 |
| `tests/qtableviewext/` | Search, asynchronous sorting and column sizing / 搜索、异步排序和列宽 |
| `tests/scriptexamples/` | Luau examples and multi-target project behavior / Luau 示例和多目标项目行为 |
| `tests/scriptintegration/` | Shared script MIME and signature behavior / 脚本 MIME 和通用签名 |
| `tests/scriptproject/` | Script project and bundle behavior / 脚本项目和 bundle |
| `tests/scriptrepository/` | Script repository resolution and host behavior / 脚本仓库解析和宿主行为 |
| `tests/settings/` | Settings persistence and payload round trips / 设置持久化和载荷往返 |
| `tests/startup/` | Startup profiling gates and isolated UI measurements / 启动性能开关和隔离界面测量 |
| `tests/theme/` | Theme manager, icon states, high DPI and SDK use / 主题管理、图标状态、高 DPI 和 SDK 使用 |
| `tests/toast/` | Toast overlays, input, lifetime and platform handling / Toast 浮层、输入、生命周期和平台处理 |
| `tests/workspace/` | Workspace binary format, validation and migration / 工作区二进制格式、校验和迁移 |

## 构建与验证 / Build and validation

The root build requires CMake 3.20+, Qt 6.6.2+, OpenSSL, and initialized
submodules. CMake selects C++20 when available and supports the explicit
`WINGHEX_FORCE_CPP17` fallback. Dependencies and optional targets are defined
in [`CMakeLists.txt`](../CMakeLists.txt); do not infer availability from an
existing local build directory.

根构建要求 CMake 3.20+、Qt 6.6.2+、OpenSSL 和已初始化的子模块。CMake 在可用时选择 C++20，
并支持显式启用 `WINGHEX_FORCE_CPP17` 回退。依赖及可选目标以
[根 CMake 配置](../CMakeLists.txt) 为准；不要依据本地已有构建目录推断其当前有效性。

```sh
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug
cmake --build build
```

Root options include `WINGHEX_BUILD_WORKSPACE_MIGRATOR`,
`WINGHEX_BUILD_TEST_PLUGIN`, `WINGHEX_BUILD_HEADLESS_TEST_PLUGINS`,
`WINGHEX_BUILD_SHARED_MEM_EXT`, `WINGHEX_USE_FRAMELESS`,
`WINGHEX_ENABLE_STARTUP_PROFILE`, and `WINGHEX_FORCE_CPP17`. For focused
changes, run the relevant suite described in [`tests/README.md`](../tests/README.md)
and the suite's README or test/build files. Keep build outputs out of the source
tree.

根选项包括 `WINGHEX_BUILD_WORKSPACE_MIGRATOR`、`WINGHEX_BUILD_TEST_PLUGIN`、
`WINGHEX_BUILD_HEADLESS_TEST_PLUGINS`、`WINGHEX_BUILD_SHARED_MEM_EXT`、
`WINGHEX_USE_FRAMELESS`、`WINGHEX_ENABLE_STARTUP_PROFILE` 和
`WINGHEX_FORCE_CPP17`。局部修改优先运行 [`tests/README.md`](../tests/README.md) 及对应
测试说明中的测试套件。构建产物应留在源码树之外。

## 智能体改动边界 / Agent change boundaries

- Preserve unrelated staged, unstaged, and untracked work. Inspect `git status`
  before editing; do not reset, clean, or mass-format unrelated files.
- Treat `WingPlugin/` and third-party submodules as separate repositories.
  Inspect their status before editing; do not rewrite generated binding output
  or generated/upstream sources.
- Search for existing helpers, managers, tests, and call sites before adding
  code. Keep service logic out of widgets/dialogs where the existing layers
  already separate it; update direct callers and focused docs/tests together.
- Public SDK signatures, plugin IDs, script APIs, resource aliases, settings
  keys, Qt meta-object contracts, and workspace/protocol formats are
  compatibility boundaries. Change them only when requested and update
  consumers and fixtures.
- Run the smallest relevant test/build plus `git diff --check`. Report exactly
  what ran; a focused or static check is not a full build or manual UI
  validation.

- 保留无关的已暂存、未暂存和未跟踪工作。编辑前检查 `git status`；不得重置、清理或批量格式化
  无关文件。
- 将 `WingPlugin/` 和第三方子模块视为独立仓库。编辑前检查其状态；不改写生成绑定产物、
  上游代码或生成源码。
- 新增代码前搜索既有辅助函数、管理器、测试及调用方。已有分层将服务与界面分离时，不要把服务
  逻辑塞入控件或对话框；同步更新直接调用方及相关文档/测试。
- 公开 SDK 签名、插件 ID、脚本 API、资源别名、设置键、Qt 元对象契约和工作区/协议格式均为
  兼容性边界。只有任务明确要求时才修改，并同步更新调用方和测试样例。
- 运行最小相关测试/构建及 `git diff --check`，如实说明实际执行范围；针对性或静态检查不能
  代替完整构建或 UI 人工验证。
