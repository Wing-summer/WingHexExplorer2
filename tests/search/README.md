# 查找测试 / Search tests

独立测试使用真实的 QHexReadSession 和输入控件，覆盖五种模式、分页、变长匹配、字符边界及大小限制。宿主探针复用已构建的主程序对象，检查标签页、多选区、跳转和结果列。插件与 Luau 探针分别验证同一组接口。
The standalone tests exercise the real read session and pattern editor, including all five modes, paging, variable matches, character boundaries and limits. The host probe reuses the application build to check tabs, multiple selections, navigation and columns. The SDK and Luau probes exercise the same APIs.

```sh
cmake -S tests/search -B build/search-tests -G Ninja
cmake --build build/search-tests
ctest --test-dir build/search-tests --output-on-failure
```

先完成主程序 Ninja 构建并启用 CMAKE_EXPORT_COMPILE_COMMANDS，再按顺序运行以下命令。三个探针复用同一输出文件。
Complete a Ninja application build with CMAKE_EXPORT_COMPILE_COMMANDS enabled, then run these commands sequentially. The probes share one output path.

```sh
python3 tests/plugindocument/host_probe.py --build build --source tests/search/host_probe.cpp
python3 tests/plugindocument/host_probe.py --build build
python3 tests/plugindocument/host_probe.py --build build --source tests/hexdoc/host_probe.cpp
```
