# 脚本仓库 / Script repositories

系统和用户脚本根目录下，每个直属子目录都是一个分类。可选 `.wingscripts.json` 保存分类名称、图标、作者、版本、说明和 `hexmenu`，沿用本地化字符串字段；不再维护 entries 列表。不提供清单时使用目录名和默认图标。
Each direct-child directory of the system/user script stores is a category. Optional `.wingscripts.json` contains category display metadata, an optional string `version`, and `hexmenu`, retaining localized string fields. It no longer controls entries. Without a manifest, directory names and default icons apply.

在「应用设置 → 脚本」中可以编辑用户分类的名称、图标和十六进制编辑器右键菜单开关。双击图标可更换，右键菜单可更换或重置。确定后清单保存分类目录内图标的相对路径。
In Application settings, open Script to edit the name, icon, and hex editor context menu option for user categories. Double-click the icon to change it or use its context menu to change or reset it. The manifest stores the relative path of an icon inside the category directory.

`name` 可用一个字符串指定所有语言共用的名称，也可用 JSON 对象为各语言分别指定名称，例如 `{"en_US":"Example","zh_CN":"示例","zh_TW":"範例"}`。语言未匹配时，依次使用 `en_US` 和文件夹名。在属性对话框中可按语言名称选择，无需输入语言代码。
The `name` field accepts a single name for all languages or a JSON object keyed by locale, such as `{"en_US":"Example","zh_CN":"示例","zh_TW":"範例"}`. The display name falls back to `en_US` and then to the folder name. Choose languages by name in the properties dialog.

分类只扫描直属 `.lua`、`.luau`、`.wscr`；排除声明及配置脚本，不递归扫描模块目录。源码使用无后缀文件名和默认图标，bundle 使用内部名称和图标。无效 bundle 单独记录诊断，不影响其他入口。
Categories scan only direct `.lua`, `.luau` and `.wscr` files, excluding declarations and configuration scripts. Module directories are not scanned recursively. Source entries use their filename stem and default icon; bundles use internal metadata. Invalid bundles produce diagnostics without hiding other entries.

独立源码运行不读取工作区配置。需要别名或多文件项目配置时，请打包为 `.wscr`。资源和签名规则见[项目文档](luau-projects.md)。
Standalone source ignores workspace configuration. Package projects as `.wscr` when aliases or project configuration are needed. See the [project guide](luau-projects.md) for resources and signatures.
