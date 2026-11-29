# 最小 Luau 插件示例 / Minimal Luau plugins

`hello/` 导出字节统计服务，`device/` 将文件尾部映射为只读设备。这些示例从文档目录迁入，保留原有插件 ID、接口和清单中的 AGPL-3.0-only 许可证；许可证全文见[项目许可证](../../LICENSE)。构建和安装见 [Luau 插件文档](../../docs/luau-plugins.md)。

`hello/` exports byte statistics; `device/` maps a file tail as a read-only device. These examples moved from the documentation tree and retain their IDs, interfaces and manifest-declared AGPL-3.0-only license; see the [project license](../../LICENSE). See [Luau plugins](../../docs/luau-plugins.md) for building and installation.

需要测试多文件导入、Ribbon 按钮和两类插件打包时，参见[三个独立的 Luau 项目示例](../luau-project/README.md)。

For multi-file imports, Ribbon actions and packaging both plugin kinds, see the [three independent Luau project examples](../luau-project/README.md).

在脚本编辑器打开 `hello/hello.wluaproj` 后运行项目。宿主的「Byte inspector」Ribbon 页会出现「Inspect bytes」按钮。点击可测试普通回调。也可在宿主控制台调用服务，再关闭项目，分别验证取消和确认卸载：

Open and run `hello/hello.wluaproj` in the script editor. The host adds the **Byte inspector** Ribbon tab with an **Inspect bytes** button. Click it to exercise the callback. Call the service from the host console, then close the project and try both responses to the unload prompt:

```lua
local qt = require("@b/qt")
local ok, result = service.invoke_service(
    "LuauByteInspector", "byte_summary", qt.QMetaType.new(qt.QMetaType.Type.QVariant), {"A\0B"})
assert(ok)
print(result)
```

打开并运行 `device/device.wluaproj` 后，从宿主的设备打开菜单选择「File tail (Luau, read-only)」并选取一个文件。它显示文件末尾最多 4096 字节。打开设备文档时关闭项目会被阻止，关闭文档后再关闭项目即可卸载设备。这个示例的项目属性默认将脚本打包为字节码。

Open and run `device/device.wluaproj`, then choose **File tail (Luau, read-only)** in the host's device-open menu and select a file. It displays up to the last 4096 bytes. Close the device document before closing the project to unload the device. This example selects compiled bytecode as its bundle contents.
