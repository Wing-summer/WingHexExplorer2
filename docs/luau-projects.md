# Luau 项目与 bundle / Luau projects and bundles

项目由 `.wluaproj` JSON 文件描述，项目根目录就是该文件所在目录，不使用格式版本字段。
A project is a `.wluaproj` JSON file whose parent directory is the project root. There is no format-version field.

```json
{
  "id": "Example", "name": "Example", "author": "WingSummer",
  "version": "1.0.0", "kind": "script", "entry": "main.luau",
  "resources": ["assets", "samples/input"],
  "scripts": ["modules/dynamic.luau"],
  "icon": "assets/ICON.png", "readme": "assets/README.md",
  "license": "assets/LICENSE", "certificate": "<SHA-256 fingerprint>",
  "build": {"optimizationLevel": 1, "debugLevel": 1, "packageBytecode": false}
}
```

`kind` 为 `script`、`plugin` 或 `device`，产物分别为 `.wscr`、`.wingplg`、`.wingdrv`。插件项目可在「项目属性 → 依赖」中添加所需插件的 ID 和最低版本。最低版本留空表示接受任意版本，设置保存在 `.wluaproj` 的 `Dependencies` 字段。入口缺省为大小写不敏感的 `main.luau`，显式路径按原始大小写解析。
`kind` is `script`, `plugin` or `device`, producing `.wscr`, `.wingplg` or `.wingdrv`. Use **Project properties → Dependencies** to enter each required plugin ID and its optional minimum version. The project stores these settings in the `.wluaproj` file’s `Dependencies` field. The default entry is case-insensitive `main.luau`; explicit paths retain their normal case semantics.

## 文件集合 / File inventory

构建器用 Luau AST 追踪静态 `require`，从入口和 `scripts` 递归收集模块；`scripts` 只用于动态导入。动态导入会提示，无法解析的静态导入会失败。内置和标准库不复制进包，用户模块不得越出项目根目录。
The collector follows static `require` calls using the Luau AST, starting at the entry and optional `scripts` declarations for dynamic imports. Dynamic imports produce hints; unresolved static imports fail. Builtins and standard libraries are not copied. User modules must stay within the project root.

`resources` 列出目录，按项目相对路径递归原样复制，可使用任意目录名，不增加固定的 RESOURCES 层。资源与脚本集合重叠时构建失败。未声明文件不会自动加入。
`resources` lists directories copied recursively at their project-relative paths. Names are unrestricted; there is no fixed RESOURCES layer. Resource/script overlap fails. Undeclared files are excluded.

构建时会对 `.pem` 文件给出警告（大小写不敏感）。
Builds warn about files with the `.pem` extension, regardless of case.

图标、README 和许可证必须属于已声明资源；可显式指定路径，否则自动识别大小写不敏感的 ICON 图片、README(.md/.txt)、LICENSE(.md/.txt)，多个候选要求显式选择。
Icons, README and license files must be declared resources. Select explicit paths or use case-insensitive ICON, README(.md/.txt), LICENSE(.md/.txt) discovery. Multiple candidates require an explicit selection.

## 包结构 / Bundle structure

```text
Example.wscr
├── bundle.json
├── main.luau                 # 字节码模式 / bytecode mode: main.luauc
├── modules/
│   ├── helper.luau           # 字节码模式 / bytecode mode: helper.luauc
│   └── dynamic.luau          # scripts declaration
├── .luaurc                   # 使用到的配置 / configuration used by modules
├── assets/
│   ├── ICON.png
│   ├── README.md
│   └── LICENSE
└── samples/input/example.bin
```

`bundle.json` 保存包标识及展示信息、类型、精确入口、`mode`（source/bytecode）、构建器生成的 `modules` 和资源文件清单 `resources`。未填写的可选字段会省略。只有源码包会记录非默认的编译选项。构建器只复制受支持的项目字段，插件包还会复制依赖声明和宿主识别的展示字段。纯资源不会因扩展名获得执行资格。包不包含项目文件或第二份 manifest.json。缺少 `bundle.json` 的旧脚本插件 ZIP 必须重新打包，原生插件格式不变。
`bundle.json` contains the package identity and display metadata, kind, exact entry, `mode` (source/bytecode), generated `modules`, and resource inventory `resources`. Empty optional fields are omitted. Only source bundles record non-default compiler settings. The builder copies only supported project fields. Plugin bundles also include dependency declarations and display fields recognized by the host. Resource extensions grant no execution permission. There is no project descriptor or second manifest.json in the archive. Rebuild legacy script-plugin ZIP files that lack `bundle.json`. Native plugins use their existing format.

## 构建与签名 / Building and signing

```sh
WingHexExplorer2 --package example.wluaproj -o /tmp/example.wscr
WingHexExplorer2 --package example.wluaproj --bytecode -o /tmp/example.wscr
WingHexExplorer2 --package example.wluaproj --sign-key signer.pem -o /tmp/example.wscr
WingHexExplorer2 --compile main.luau -o /tmp/main.luauc
WingHexExplorer2 --compile example.wluaproj -o /tmp/compiled-project
```

打包默认保留源码，`--bytecode` 编译全部可执行模块，资源始终原样复制。编译等级默认为项目值，显式命令行参数覆盖；Luau 的 `--!optimize`、`--!native` 保持原生语义。裸字节码可以导出，但不能直接运行或从外部导入，只能作为后续处理产物。
Packaging keeps source by default. `--bytecode` compiles executable modules; resources remain unchanged. Project compiler levels apply unless explicitly overridden on the command line. Luau `--!optimize` and `--!native` retain native semantics. Exported loose bytecode cannot execute or be imported externally.

签名在宿主进程内用 OpenSSL/Ed25519 完成，与 `tools/wingcert.py` 兼容，格式为 `[ZIP][WINGSIG1][64-byte signature]`。项目保存证书指纹，私钥路径仅用于本次构建。可写或权限未知位置的分发包必须通过可信证书校验；明确由管理员保护的位置允许免签。已有证书调试开关保持原有语义。签名或构建失败不会覆盖已有包。
The host signs in-process using OpenSSL/Ed25519, compatible with `tools/wingcert.py`: `[ZIP][WINGSIG1][64-byte signature]`. The project stores the certificate fingerprint; private-key paths are transient. Distributed bundles in writable or unknown-permission locations require trusted signatures; administrator-protected locations may be unsigned. Existing certificate debug controls keep their semantics. Failed builds or signatures preserve prior output.

签名证书通过现有宿主证书库提供：将 `.crt` 放入可执行文件旁的 `certs/`，正式运行时该证书位置须由管理员保护。项目 `certificate` 填写证书 DER 内容的 SHA-256 十六进制指纹。构建时私钥必须与该有效证书匹配；运行时还会验证证书是否可信。包内自带证书不会自动成为信任来源。
Signing uses the existing host certificate store: install `.crt` files in `certs/` beside the executable and protect that location administratively for deployment. Set project `certificate` to the hexadecimal SHA-256 fingerprint of the DER certificate. The build key must match a valid known certificate; execution additionally requires trust. Bundled certificates do not establish their own trust.

## 开发与运行 / Development and execution

项目树显示纳入构建的文件及其上级目录。UTF-8 文本资源可以在脚本编辑器中打开和编辑，按文件名选择默认语法高亮，不参与 Luau 分析。“最近打开”保存项目文件，可从菜单重新打开项目。
The project tree shows files collected for the build and their parent directories. Edit UTF-8 text resources in the script editor with filename-based syntax highlighting. Luau analysis is disabled for resources. The Recent Files menu remembers project files and reopens them as projects.

构建页只有「编译」与「打包」。打开项目时，编译输出一个目录，打包后缀由项目类型决定。没有打开项目时，编译输出一个 `.luauc` 文件，打包输出一个 `.wscr`。在打包对话框可为本次构建选择保留源码或编译为字节码。项目属性中的包内容是打包默认值，命令行的 `--bytecode` 可以为当前构建启用字节码。
The Build tab has Compile and Package actions. Compile emits a directory for a project or a single `.luauc` file for a standalone script. The project type determines the package extension. A standalone script produces a `.wscr`. The Package dialog lets you choose source or bytecode for this build. Project properties set the packaging default, and the CLI flag `--bytecode` enables bytecode for a single build.

关闭开发插件项目会卸载插件。若会话处理过服务调用，停止前会询问确认。设备文档必须先关闭。
Closing a development plugin project unloads it. If the session has handled service calls, the editor asks for confirmation before stopping it. Close device documents first.

脚本窗体可管理一个活动项目。项目属性可编辑入口、资源、动态模块、构建选项和证书。项目树标记入口、依赖、显式脚本、资源和冲突，可通过目录右键菜单修改资源声明。运行和调试以活动项目为目标，未打开项目时以当前独立源码为目标。插件项目在当前宿主中加载，支持调试真实的 UI 和脚本服务。
The script window manages one active project through New/Open project. Properties edit the entry, resources, dynamic modules, build options and certificate. The tree labels entries, dependencies, explicit scripts, resources and conflicts; directory context menus edit resource declarations. Run/Debug targets the active project, or the current standalone source when no project is open. Configure the entry in project properties. Plugin projects load normally in the current host so their UI and script services can be debugged.

独立源码忽略工作区 Luau 配置；显式项目和 bundle 使用根目录内的配置继承，运行和 LSP 共用边界。资源在内存读取，不自动解压。
Standalone source ignores workspace Luau configuration. Explicit projects and bundles inherit configuration within their root, with matching runtime/LSP boundaries. Resources stay in memory without automatic extraction.

```luau
local bundle = require("@s/bundle")
local info = bundle.info() -- nil outside a project/bundle
local bytes = bundle.read("assets/data.bin") -- buffer
local paths = bundle.list("assets")
```

读取只允许已声明资源，拒绝绝对路径和越界路径。开发项目提供相同接口并读取原目录。
Reads are limited to declared resources and reject absolute or escaping paths. Development projects expose the same interface against their original directories.

调试时可以继续编辑源码。运行代码保留加载时的快照，不热重载；修改后会提示断点和当前行位置可能不准确。暂停期间宿主界面仍可响应，同一插件 VM 的同步服务和信号回调不会重入。停止先结束执行中的 Lua 回调，再移除本会话的脚本命名空间、Ribbon 分组、菜单、停靠容器和跟踪资源。设备插件的文档必须先关闭，以避免卸载仍在使用的驱动。
Source remains editable during debugging. Execution retains its loaded snapshot without hot reload; edits warn that breakpoints and current-line positions may be inaccurate. The host UI remains responsive while paused; synchronous services and signal callbacks cannot reenter the same plugin VM. Stopping unwinds the Lua callback before removing session namespaces, Ribbon groups, menu actions, docks and tracked resources. Close a device plugin's documents before unloading its driver.
