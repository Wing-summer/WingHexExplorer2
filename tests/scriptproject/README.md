# 项目与 bundle 回归 / Project and bundle regressions

覆盖项目解析、依赖收集、资源隔离、源码／字节码包、签名交叉验证和并发配置边界。
Covers project parsing, dependency collection, resource isolation, source/bytecode bundles, signature interoperability and concurrent configuration boundaries.

```sh
cmake -S tests/scriptproject -B /tmp/wing-project-tests -G Ninja \
  -DWINGHEX_BUILD_BINARY=/path/to/build/WingHexExplorer2
cmake --build /tmp/wing-project-tests --target tst_scriptproject
ctest --test-dir /tmp/wing-project-tests --output-on-failure
```

并发测试需要允许绑定本机回环端口。签名测试使用隔离的可执行文件及证书目录，不修改宿主的真实证书库。
The parallel test needs a localhost listening port. Signing tests use an isolated executable and certificate directory and do not alter the host's certificate store.

```sh
python3 tests/luaubindings/build_host_probe.py --build /path/to/build \
  --source tests/scriptproject/editor.cpp --output WingProjectEditorProbe
QT_QPA_PLATFORM=offscreen /path/to/build/WingProjectEditorProbe
```

界面探针检查项目操作、属性、入口持久化、关闭取消、文本资源编辑和从历史记录重开项目，预览写入 `/tmp/wing-project-*.png`。离屏检查不能替代原生桌面验收。
The UI probe checks project actions, properties, entry persistence, close cancellation, text resource editing, and reopening projects from history. Previews are written to `/tmp/wing-project-*.png`. Offscreen checks do not replace native desktop acceptance.
