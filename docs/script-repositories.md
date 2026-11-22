# 脚本仓库 / Script repositories

系统和用户脚本根目录下，每个直属子目录都是一个分类。可选 `.wingscripts.json` 只保存分类名称、图标、作者、说明和 `hexmenu`，沿用本地化字符串字段；不再维护 entries 列表。不提供清单时使用目录名和默认图标。
Each direct-child directory of the system/user script stores is a category. Optional `.wingscripts.json` contains category display metadata and `hexmenu`, retaining localized string fields. It no longer controls entries. Without a manifest, directory names and default icons apply.

分类只扫描直属 `.lua`、`.luau`、`.wscr`；排除声明及配置脚本，不递归扫描模块目录。源码使用无后缀文件名和默认图标，bundle 使用内部名称和图标。无效 bundle 单独记录诊断，不影响其他入口。
Categories scan only direct `.lua`, `.luau` and `.wscr` files, excluding declarations and configuration scripts. Module directories are not scanned recursively. Source entries use their filename stem and default icon; bundles use internal metadata. Invalid bundles produce diagnostics without hiding other entries.

独立源码运行不读取工作区配置。需要别名或多文件项目配置时，请打包为 `.wscr`。资源和签名规则见[项目文档](luau-projects.md)。
Standalone source ignores workspace configuration. Package projects as `.wscr` when aliases or project configuration are needed. See the [project guide](luau-projects.md) for resources and signatures.
