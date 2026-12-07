# 构建与发行 / Build and release

主分支使用 Qt 6.12.1 检查 Windows、Linux 和 macOS 编译，macOS 由 Linux 交叉编译。推送 `vX.Y.Z` 或
`vX.Y.Z-rc1` 触发完整安装包矩阵。WingSetup 默认取 `main`，可用 Actions 变量 `WINGSETUP_REF` 固定已审阅的提交。
`matrix.json` 声明目标，CMake 安装组件提供应用、语言包、Luau 标准库和定义。
各安装包同时包含 `LICENSE`、`README.md`、`README_en.md` 及相应配图。
`WingHexDiff` 和 `WingHexScript` 是启动入口。Windows 便携 ZIP 自带相对路径
`.lnk` 快捷方式，Linux 生成的 macOS 包为两个模式提供独立 Finder 图标，支持双击和文件拖放。Linux 图标全部为 SVG，
安装至 hicolor 的 `scalable` 和标准尺寸目录。

The main branch checks Windows, Linux and macOS builds with Qt 6.12.1. macOS cross-compiles on Linux.
Pushing `vX.Y.Z` or `vX.Y.Z-rc1` runs the matrix in `matrix.json` with the WingSetup
checkout from `main` by default. Set `WINGSETUP_REF` to pin a reviewed commit. CMake components supply the application, language
packs, Luau modules and definitions. Every package includes `LICENSE`, both READMEs
and their artwork. The additional launch entries are `WingHexDiff` and `WingHexScript`.
Windows portable ZIPs include relative `.lnk` shortcuts, and macOS packages include
separate Finder entries for the two modes. They support double-clicking and dropping files.
Linux installs SVG icons to the scalable and standard size directories of hicolor.

```sh
python packaging/release.py matrix
python packaging/release.py package linux-x86_64 v2.3.9-rc1 --backend archive
```

本地运行需要已安装 WingSetup 的 Python 环境和相应平台工具。单个目标的 CMake
输出、暂存树和包分别位于 `build/packaging/<矩阵任务>/build`、`stage` 和 `dist`。
标签构建会生成固定版本的 AUR 配方归档，里面有 `PKGBUILD` 和 `.SRCINFO`，随 GitHub 和 Gitee
发行版提供。管理脚本可从 Actions 的 `installation-recipes` 下载。macOS 软件包采用临时签名，未公证。

Local builds require WingSetup and the platform tools. Each matrix job stores the
CMake output, staging trees and packages in `build/packaging/<job>/build`, `stage`
and `dist`. The GitHub draft contains the verified packages and checksums.
Tagged builds include a fixed-version AUR recipe archive with `PKGBUILD` and `.SRCINFO` on GitHub and Gitee.
The management scripts are in the `installation-recipes` Actions artifact.
macOS packages are ad-hoc signed and have no notarization ticket.

发行包在程序目录中保留空的 `scripts/` 文件夹。示例脚本可从源码仓库的
[`examples/`](../examples/README.md) 获取。

Release packages include an empty `scripts/` directory next to the executable.
Example scripts are available from [`examples/`](../examples/README.md) in the source repository.

在安装了 `makepkg` 的环境下运行以下命令，为固定标签和跟踪 `dev` 的 `-git` 版本分别生成
`PKGBUILD` 和 `.SRCINFO`，可将它们复制到各自的 AUR Git 仓库。

Run the following command with `makepkg` installed to generate `PKGBUILD` and `.SRCINFO`
for the fixed tag and the `-git` variant tracking `dev`. Copy each pair into its AUR Git checkout.

```sh
python packaging/release.py aur-recipes v3.0.0-rc1 build/aur-recipes/v3.0.0-rc1
```

RISC-V 暂停自动发版。标签构建和草稿汇总共同读取 `matrix.json` 的发布开关。
本地构建仍可使用 `riscv64-ci.sh`，恢复自动发布前应以空编译缓存测量一次完整的编译、打包和校验，
本机目标为 20 分钟内，GitHub Actions 目标为 1 小时内。

Automatic RISC-V releases are paused. Both the tagged build and the draft collector read the
release switch in `matrix.json`. The `riscv64-ci.sh` local entry point remains available.
Before enabling automatic releases, time a complete build, packaging, and verification run
with an empty compiler cache. The targets are 20 minutes locally and one hour on GitHub Actions.

标签发布在同一个 Ubuntu runner 构建 macOS arm64 和 x86_64，再合并为 universal2 并分别打包，最低系统版本为 macOS 14.4。CI 使用 CMake 4.1.3 在 Linux 上处理 Darwin 的 `@rpath`。SDK 默认使用已校验的 26.1 归档，`MACOS_SDK_URL` 和 `MACOS_SDK_SHA256` 可一起替换下载来源。完整模式和两个 Finder 入口共用一套主应用和 Qt 依赖。Linux 使用临时签名并回读产物检查签名数据、架构和包内容。原生 macOS 打包仍可在 Mac 上手动执行 `packaging/release.py package`。

One Ubuntu runner builds both macOS slices, combines them into universal2,
and packages each of the three targets. The minimum macOS version is 14.4.
CI uses CMake 4.1.3 for Darwin `@rpath` support on Linux.
Set both `MACOS_SDK_URL` and `MACOS_SDK_SHA256` to override the verified
26.1 SDK archive. The full mode and two Finder entries share one main app and
one copy of Qt. Linux ad-hoc signs the bundles and extracts the packages to
check signature data, architectures, and contents. On a Mac, use
`packaging/release.py package` for native packaging.

DMG 挂载后，Finder 窗口展示 `WingHexExplorer2` 安装文件夹和 `Applications` 链接。
将整个文件夹拖到 `Applications`。安装文件夹内有完整模式、`WingHexDiff` 和 `WingHexScript`
三个入口，需留在同一目录。主应用的语言包、Luau 标准库和定义等数据封签在
`Contents/Resources`，原有的可执行文件相对路径通过 bundle 内的相对符号链接访问。
Linux 与原生 macOS 均用 `rsvg-convert` 渲染可编辑的 SVG，再用 Pillow 生成含
1× 和 2× 两个分辨率的隐藏 TIFF，用 `ds-store` 和 `mac-alias` 写入 Finder 布局。
发布默认使用浅色背景。将 GitHub Actions 仓库变量或本地环境变量
`WINGHEX_DMG_APPEARANCE` 设为 `dark` 即可生成深色版。每份 DMG 使用打包时选定的背景。

The mounted DMG presents the `WingHexExplorer2` installation folder and the
`Applications` link. Drag the entire folder into `Applications`. Keep the
full app, `WingHexDiff`, and `WingHexScript` together in that folder.
Language packs, Luau modules and definitions are sealed under
`Contents/Resources` in the main app. Relative symlinks inside the bundle
preserve executable-relative lookups. Both Linux and native macOS packaging
use `rsvg-convert` to render the editable SVG, Pillow to save a hidden
TIFF with 1× and 2× representations, and `ds-store` and `mac-alias` to
write the Finder layout. The light artwork is the default. Set the GitHub
Actions repository variable or local environment variable
`WINGHEX_DMG_APPEARANCE` to `dark` to build the dark edition. Each DMG
uses the background chosen at packaging time.

原生任务使用 Qt 6.12.1。Windows x64 直接从 Qt 官方分架构仓库安装，
其他原生任务通过 install-qt-action 安装。RISC-V 和 FreeBSD 使用系统软件包
提供的 Qt，绑定生成使用系统 LLVM 21。Linux ARM64 的绑定生成使用 LLVM 20。
RISC-V 使用系统 libffi。构建前准备与 SDK 版本一致的五份 QDoc 索引，供 WingLuauQt 核对
Qt API 的引入版本。CMake 配置失败时，Actions 会保留 `build/configure.log`。

Native jobs use Qt 6.12.1. Windows x64 installs from Qt's official per-architecture
repository. The other native jobs use install-qt-action. RISC-V and FreeBSD use
the Qt SDK and LLVM 21 from their package managers. Linux ARM64 uses LLVM 20
for binding generation, and RISC-V uses the system libffi. The build prepares five QDoc indexes
matching the SDK so WingLuauQt can check when Qt APIs were introduced. Actions
retains `build/configure.log` on CMake configuration failures.

`CFFI_USE_SYSTEM_LIBFFI=AUTO` 优先使用能为目标架构链接的系统 libffi，否则构建项目自带版本。也可用 `ON` 或 `OFF` 显式选择。

`CFFI_USE_SYSTEM_LIBFFI=AUTO` prefers the target platform's libffi when it links for all requested architectures and builds the bundled version otherwise. Use `ON` or `OFF` to select explicitly.

## 文件用途 / File reference

### 构建、验证与发布 / Build, verification, and publishing

| 文件 / File | 用途 / Purpose |
| --- | --- |
| [`matrix.json`](matrix.json) | 声明发布目标、运行器、架构、Qt SDK 和包格式。 / Declares release targets, runners, architectures, Qt SDKs, and package formats. |
| [`release.py`](release.py) | 提供本地和 CI 入口。读取矩阵，调用 CMake 和 WingSetup，校验各任务的产物清单及 SHA-256，并筛选 Gitee 附件。 / Provides the local and CI entry point. Reads the matrix, calls CMake and WingSetup, verifies each job’s manifest and SHA-256 hashes, and selects Gitee attachments. |
| [`build.py`](build.py) | 通过 WingSetup Hook 将 CMake 安装结果整理成各平台的包内目录，并补齐语言、脚本、文档、图标和运行依赖。也负责生成 Windows 便携包的相对路径快捷方式。 / Uses WingSetup hooks to arrange CMake’s installed files, stage runtime assets, and generate relative shortcuts for the Windows portable ZIP. |
| [`appimagetool.sh`](appimagetool.sh) | 在 AppImage 输出目录调用 appimagetool，让更新索引与镜像保存在同一目录。 / Runs appimagetool in the output directory so it writes the update index beside the image. |
| [`qt_sdk.py`](qt_sdk.py) | 查询当前 Qt SDK，安装 Windows x64 SDK 和绑定生成所需的 QDoc 索引。 / Queries the selected Qt SDK and installs the Windows x64 SDK and QDoc indexes for binding generation. |
| [`install-qt/action.yml`](../.github/actions/install-qt/action.yml) | 主分支编译与原生发行任务共用的 Qt 安装步骤。 / Shares the Qt installation steps between main-branch builds and native release jobs. |
| [`verify.py`](verify.py) | 按产物格式检查文件和适用的签名。发布 CI 不运行应用或安装器。 / Checks package contents and applicable signatures. Release CI does not launch applications or run installers. |
| [`provision.sh`](provision.sh) | 为 Linux、macOS 和 RISC-V 任务准备构建依赖及打包工具。 / Prepares build dependencies and packaging tools for Linux, macOS, and RISC-V jobs. |
| [`riscv64-ci.sh`](riscv64-ci.sh) | 注册 Ubuntu 的 QEMU，在 RISC-V 容器内构建、打包及验证，并在任务超时前退出以保存编译缓存。 / Registers Ubuntu's QEMU, builds and verifies packages in a RISC-V container, and exits before the job deadline so CI can save the compiler cache. |
| [`windows-dependencies.ps1`](windows-dependencies.ps1) | 加载所选架构的 MSVC 环境，并使用运行器的 vcpkg 安装 OpenSSL 和静态 libffi。 / Loads MSVC for the selected architecture and uses the runner's vcpkg to install OpenSSL and static libffi. |
| [`universal-openssl.sh`](universal-openssl.sh) | 为 macOS universal2 分别编译 arm64 和 x86_64 静态 OpenSSL，再合并两个架构。 / Builds static OpenSSL for arm64 and x86_64 and combines both slices for macOS universal2. |
| [`macos-linux.cmake`](macos-linux.cmake) | 在 Linux 配置 Darwin SDK、Clang 和 LLVM 链接工具。 / Selects the Darwin SDK, Clang, and LLVM linker tools on Linux. |
| [`macos-dependencies.sh`](macos-dependencies.sh) | 准备目标 Qt、OpenSSL 源码和 Darwin 版本检查源码。 / Prepares target Qt, OpenSSL sources, and the Darwin version-check source. |
| [`macos_cross.py`](macos_cross.py) | 在 Linux 构建两个架构、合并 universal2，并通过 WingSetup 生成各架构发行包。 / Builds both architectures on Linux, merges universal2, and creates release packages through WingSetup. |
| [`macos-mode.m`](macos-mode.m) | 为两个 Finder 模式入口接收双击和拖入的文件，并向同目录主应用传参。 / Receives Finder launches and dropped files and forwards their arguments to the sibling main app. |
| [`macos-dmg-background.svg`](macos-dmg-background.svg)、[`macos-dmg-background-dark.svg`](macos-dmg-background-dark.svg) | DMG 的浅色和深色可编辑 Finder 背景，包含标题、拖放箭头与中英安装提示。 / Editable light and dark Finder backgrounds with the title, drag arrow, and bilingual instructions. |
| [`github-draft.sh`](github-draft.sh) | 创建或续传 GitHub Release 草稿，核对同名附件的摘要并上传缺失附件。 / Creates or resumes a GitHub Release draft, checks hashes for existing attachments, and uploads missing files. |
| [`release-notes.md`](release-notes.md) | 新建 GitHub 草稿时使用的中英双语模板。`{{SHA256SUMS}}` 将校验和转成 Markdown 表格，`SHA256SUMS.txt` 留在构建产物中供流水线校验。 / Bilingual template for new GitHub drafts. `{{SHA256SUMS}}` renders the checksums as a Markdown table. `SHA256SUMS.txt` stays in the build artifacts for workflow verification. |
| [`gitee-notes.md`](gitee-notes.md) | Gitee 的中文发行模板，自动生成 Gitee 上的版本比较链接。 / Chinese release template for Gitee, with a comparison link on Gitee. |
| [`gitee_publish.py`](gitee_publish.py) | 使用独立说明在 Gitee 发布版本，并同步选定的 GitHub 附件。 / Publishes a Gitee release with its own notes and selected GitHub attachments. |

### 安装器与桌面入口 / Installers and desktop entries

| 文件 / File | 用途 / Purpose |
| --- | --- |
| [`com.wingsummer.winghexexplorer2.appdata.xml`](com.wingsummer.winghexexplorer2.appdata.xml) | AppImage 的 AppStream 元数据，安装到 `usr/share/metainfo`。 / Provides the AppImage's AppStream metadata under `usr/share/metainfo`. |
| [`installer.iss`](installer.iss) | Windows Inno 安装器模板，定义安装向导、三个开始菜单入口及按安装器语言打开 README 的选项。 / Inno Setup template for the Windows wizard, three Start menu entries, and the option to open the README in the installer’s language. |
| [`ChineseSimplified.isl`](ChineseSimplified.isl) | Inno 安装向导的简体中文文案。 / Simplified Chinese messages for the Inno installer. |
| [`macos-shortcut.applescript`](macos-shortcut.applescript) | Finder 快捷入口模板。将 `--diff` 或 `--script` 与用户拖入的文件路径传给同目录下的主应用。 / Finder shortcut template. Passes `--diff` or `--script` and dropped file paths to the main application in the same directory. |
| [`com.wingsummer.winghexexplorer2.desktop`](com.wingsummer.winghexexplorer2.desktop) | Linux 完整模式的桌面入口模板，提供显示名称、命令、图标和工作区 MIME 声明。 / Linux desktop entry template for the full application, with its display name, command, icon, and workspace MIME type. |
| [`com.wingsummer.winghexexplorer2.WingHexDiff.desktop`](com.wingsummer.winghexexplorer2.WingHexDiff.desktop) | Linux 比较模式入口，传入 `--diff`，使用 `shared/app-diff.svg` 对应的桌面图标。 / Linux comparison entry, passing `--diff` and using the desktop icon from `shared/app-diff.svg`. |
| [`com.wingsummer.winghexexplorer2.WingHexScript.desktop`](com.wingsummer.winghexexplorer2.WingHexScript.desktop) | Linux 脚本编辑器入口，传入 `--script`，使用 `shared/app-script.svg` 对应的桌面图标。 / Linux script editor entry, passing `--script` and using the desktop icon from `shared/app-script.svg`. |
| [`x-winghex.xml`](x-winghex.xml) | 将 `.wingpro` 识别为 `application/x-winghex`，并指定工作区文档图标。 / Maps `.wingpro` to `application/x-winghex` and specifies its document icon. |
| [`register-shortcuts.sh`](register-shortcuts.sh)、[`unregister-shortcuts.sh`](unregister-shortcuts.sh) | 按便携包的解压位置，为当前用户注册或移除三个桌面入口。 / Register or remove the three desktop entries for the current user using the extracted package’s location. |
| [`self-extract.sh`](self-extract.sh) | Makeself 解包后执行的安装入口，将应用目录复制到用户指定位置。 / Runs after Makeself extraction and copies the application directory to the user’s chosen location. |
| [`recipes/PKGBUILD.in`](recipes/PKGBUILD.in)、[`recipes/script/install.sh`](recipes/script/install.sh) | 分别提供 AUR 正式版及 `-git` 配方模板，以及为已解压的便携包注册入口的管理脚本。 / Provide the template for tagged and `-git` AUR recipes and a helper that registers entries for an extracted portable package. |

Linux 安装包和 Flatpak 安装三个桌面入口。便携包解压后可用
`register-shortcuts.sh` 将三个入口注册到当前用户的应用菜单。AppImage
包含完整模式的桌面入口，可从命令行传入 `--diff` 或 `--script`。
AppImage 根目录的 `.DirIcon` 使用打包时由 SVG 生成的 256×256 PNG 缩略图，
桌面入口图标使用 SVG。

Linux system packages and Flatpak install all three desktop entries. After
extracting a portable package, run `register-shortcuts.sh` to add them to the
current user’s application menu. AppImage includes the full application entry
and accepts `--diff` or `--script` on the command line. Packaging renders the
256×256 PNG thumbnail for the AppImage’s root `.DirIcon` from the SVG artwork.
Desktop entries use SVG icons.

Flatpak 会随包部署 Qt 的 XDG 桌面门户插件，以便 Qt 读取宿主的深浅色偏好。
OpenSSL 优先使用 Flatpak 运行时提供的兼容 `libssl.so.3` 和 `libcrypto.so.3`。
需要随包部署时，两者均取自构建环境的同一个 OpenSSL 安装。
发布校验从最终 Flatpak 回读完整模式的 desktop 文件、导出图标、Qt 门户插件和 OpenSSL 库。

Flatpak ships Qt's XDG Desktop Portal plugin so Qt can read the host's color
scheme preference. It uses the runtime's compatible `libssl.so.3` and
`libcrypto.so.3` when available. A bundled pair comes from the same OpenSSL
installation on the build host. Release verification reads the full-mode
desktop entry, exported icon, Qt portal plugin and OpenSSL libraries back
from the finished Flatpak.

### 工作流入口 / Workflow entry points

| 文件 / File | 用途 / Purpose |
| --- | --- |
| [`qt-build-test.yml`](../.github/workflows/qt-build-test.yml) | 执行 `main` 的三平台编译检查。 / Compiles the application on three platforms for `main`. |
| [`package-release.yml`](../.github/workflows/package-release.yml) | 由版本标签触发，运行打包矩阵、汇总产物并上传 GitHub 草稿。 / Runs the packaging matrix for version tags, collects the artifacts, and uploads them to a GitHub draft. |
| [`gitee-review.yml`](../.github/workflows/gitee-review.yml) | 在标签打包工作流成功后筛选附件并生成 Gitee 待审包。 / Selects attachments and prepares the Gitee review bundle after the tagged release workflow succeeds. |
| [`gitee-publish.yml`](../.github/workflows/gitee-publish.yml) | GitHub Release 发布后，在 Gitee 发布同一个版本。 / Publishes the same version on Gitee after the GitHub Release is published. |

## Gitee 同步发布 / Gitee release mirroring

Gitee 通过仓库镜像 Webhook 同步 Git 标签。发行工作流会等待对应标签到达 Gitee。在 GitHub 的
Settings → Secrets and variables → Actions → Secrets 中保存 `GITEE_TOKEN`，使用对
目标仓库拥有发行版写权限的 Gitee 私人令牌（仓库权限）。默认目标是
`wing-cloud/WingHexExplorer2`，可以设置仓库变量 `GITEE_REPOSITORY` 覆盖。

GitHub 草稿使用 [`release-notes.md`](release-notes.md) 生成中英双语说明，可在草稿里直接编辑。
点击发布后，Gitee 同步同一标签和预发行状态，使用中文标题及 [`gitee-notes.md`](gitee-notes.md) 中的说明。
发布脚本和模板都从发行标签指向的提交读取。如需为某个版本单独写中文说明，在打标签前提交
`packaging/gitee-notes/<标签>.md`，例如 `packaging/gitee-notes/v3.0.0-rc1.md`。普通 Markdown 即可，
也可用 `{{TAG}}`、`{{STATUS}}`、`{{GITHUB_RELEASE_URL}}`、`{{SHA256SUMS}}` 和 `{{CHANGELOG}}`
自动填入标签、版本类型、对应的 GitHub 发行页、所选 Gitee 附件的校验和表格和 Gitee 比较链接。
比较链接的起点是 Gitee 上较早且版本号最高的正式发行版。没有这样的版本时省略链接。

附件筛选范围为固定版本 AUR 配方、Windows x86_64 安装器、Linux x86_64 AppImage 和 macOS arm64 DMG。
AUR 配方优先占用附件配额。
可用仓库变量 `GITEE_ASSET_LIMIT` 与 `GITEE_REMAINING_BUDGET` 设置单件上限和实际剩余配额，
单位为字节。超限的附件会跳过并列在任务摘要中。发布 GitHub 草稿前仍可在
`gitee-review` 产物中审阅筛选结果。

The Gitee mirror webhook syncs Git tags. The release workflow waits for the matching tag
to reach Gitee. Store `GITEE_TOKEN` in GitHub Actions Secrets
using a Gitee personal access token with repository permissions and release write access.
The default destination is `wing-cloud/WingHexExplorer2`. Override it through
the `GITEE_REPOSITORY` repository variable.

GitHub drafts start with the bilingual [`release-notes.md`](release-notes.md) template and can
be edited on GitHub. Publishing the draft triggers a Gitee release with the same tag and
prerelease status, a Chinese title, and notes from [`gitee-notes.md`](gitee-notes.md).
The workflow reads the publishing script and templates from the tagged commit.
To supply Chinese notes for a specific version, commit `packaging/gitee-notes/<tag>.md`
before creating the tag. For example, use
`packaging/gitee-notes/v3.0.0-rc1.md`. Plain Markdown works, with optional `{{TAG}}`,
`{{STATUS}}`, `{{GITHUB_RELEASE_URL}}`, `{{SHA256SUMS}}`, and `{{CHANGELOG}}` placeholders.
The checksum table lists the selected Gitee attachments. The comparison starts at the highest
earlier stable version published on Gitee. When none exists, the link is omitted.

Attachment candidates are the fixed-version AUR recipe, Windows x86_64 installer, Linux x86_64 AppImage,
and macOS arm64 DMG. The AUR recipe is checked against the quota first.
Set the individual attachment limit and remaining repository quota in bytes with
`GITEE_ASSET_LIMIT` and `GITEE_REMAINING_BUDGET`. Skipped files appear in the job summary.
The `gitee-review` artifact remains available before publication.
