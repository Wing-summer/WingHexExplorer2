# Luau 项目示例 / Luau project examples

每个目录都是一个独立项目，可在脚本编辑器中打开对应的项目文件。
Each directory is a self-contained project. Open its project file in the script editor.

| 类型 / Kind | 项目文件 / Project file | 示例内容 / Features |
| --- | --- | --- |
| 普通脚本 / Script | [script/luau-project.wluaproj](script/luau-project.wluaproj) | 相对导入、别名导入和字节统计 / Relative imports, alias imports, and byte statistics |
| 普通插件 / Plugin | [plugin/summary.wluaproj](plugin/summary.wluaproj) | 字节检查器、界面集成和统计服务 / Byte inspector, UI integration, and statistics service |
| 设备插件 / Device plugin | [device/memory.wluaproj](device/memory.wluaproj) | 含 NUL 字节的只读虚拟设备 / Read-only virtual device with NUL bytes |

[script/scripts/standalone.luau](script/scripts/standalone.luau) 可独立运行。
[script/scripts/standalone.luau](script/scripts/standalone.luau) can run as a standalone script.

```sh
WingHexExplorer2 --headless examples/luau-project/script/luau-project.wluaproj
WingHexExplorer2 --package examples/luau-project/script/luau-project.wluaproj -o /tmp/example.wscr
WingHexExplorer2 --package examples/luau-project/plugin/summary.wluaproj -o /tmp/summary.wingplg
WingHexExplorer2 --package examples/luau-project/device/memory.wluaproj --bytecode -o /tmp/memory.wingdrv
```

在内置「插件」标签页中点击「检查样本」，或在「字节统计」标签页中点击「检查文档」。检查器可读取与写入当前文档中的字节、文本和数值，并提供文件、输入、颜色对话框及日志和通知测试。用可编辑的测试文件验证写入。
Click **Inspect sample** on the built-in Plugin tab or **Inspect document** on the Byte summary tab. The inspector reads and writes bytes, text, and numbers in the current document. It also exercises file, input and color dialogs, logging, and notifications. Use an editable test file to try writes.

普通脚本会校验包元数据及资源访问。在插件检查器的「宿主工具」中点击「检查包」可查看插件 ID、资源清单和许可证。
The script checks bundle metadata and resource access. In the plugin inspector, open **Host tools** and choose **Inspect bundle** to see the plugin ID, resource list, and license.

示例跟随宿主界面语言，支持英文、简体中文、繁體中文。用「字节统计」设置页启用绘制标签，用附加视图的备注测试工作区状态保存。共享内存和主动崩溃用例由原生 TestPlugin 提供。
The example follows the host language and supports English, Simplified Chinese, and Traditional Chinese. Enable the editor label from the Byte summary settings page and use the notes view to test workspace state. The native TestPlugin provides the shared-memory and intentional-crash cases.

正式分发须按位置策略签名，详见[项目与 bundle 文档](../../docs/luau-projects.md)。
Sign distributed packages according to location policy as described in the [project and bundle guide](../../docs/luau-projects.md).
