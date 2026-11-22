# Luau 插件回归 / Luau plugin regressions

测试包格式、字节码文件头、内存文件系统、模块解析、绘制生命周期和设备 IO。当前项目、资源收集、CLI 和签名回归见 [scriptproject](../scriptproject/README.md)。
Tests cover bundle validation, bytecode envelopes, the memory filesystem, module resolution, paint lifetimes and device IO. See [scriptproject](../scriptproject/README.md) for project collection, CLI and signing coverage.

```sh
cmake -S tests/luauplugins -B /tmp/wing-plugin-tests -G Ninja
cmake --build /tmp/wing-plugin-tests --target tst_luauplugins
ctest --test-dir /tmp/wing-plugin-tests --output-on-failure
```

真实插件 VM 探针复用完整宿主构建：
The real plugin-VM probe reuses a completed host build:

```sh
python3 tests/luaubindings/build_host_probe.py --build /path/to/build \
  --source tests/luauplugins/host_runtime.cpp --output WingPluginRuntimeProbe
QT_QPA_PLATFORM=offscreen /path/to/build/WingPluginRuntimeProbe
```

项目窗体的入口持久化、关闭取消及属性查看测试见 [项目测试](../scriptproject/README.md)。两类插件的完整源码／字节码示例验证见 [示例测试](../scriptexamples/README.md)。
See the [project tests](../scriptproject/README.md) for entry persistence, cancellation and property dialogs, and [example tests](../scriptexamples/README.md) for source/bytecode plugin integration.

当前宿主插件调试探针覆盖模块断点映射、断点变量、源码可编辑、暂停时重入保护，以及停止后的命名空间、Ribbon、设置页和扩展视图清理、重复启动及打开设备文档时拒绝卸载。
The current-host development probe covers module breakpoint mapping, paused stack inspection, editable source, reentry protection, namespace rollback, Ribbon/settings/view cleanup, repeated runs and open-device unload vetoes.

```sh
python3 tests/luaubindings/build_host_probe.py --build /path/to/build \
  --source tests/luauplugins/development.cpp --output WingDevelopmentPluginProbe
QT_QPA_PLATFORM=offscreen /path/to/build/WingDevelopmentPluginProbe
```
