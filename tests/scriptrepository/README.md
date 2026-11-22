# 脚本仓库测试 / Script repository tests

直接测试生产清单读取、只读发现、仓库路径识别、Luau require 配置和字节码执行，不构造主窗口。覆盖本地化、入口顺序和模块排除、损坏及缺失清单、空仓库、刷新删除、重复及越界路径、符号链接、子目录配置继承、父目录隔离、配置冲突、公共模块导入和同一 VM 交替使用不同仓库。字节码由当前生产编译函数生成。

Exercises production manifest parsing, read-only discovery, repository path recognition, require configuration and bytecode execution without constructing a main window. Covers localization, entry order and module exclusion, damaged/missing manifests, empty repositories, deletion on refresh, duplicate/escaping paths, symlinks, nested configuration inheritance, parent isolation, conflicts, public module imports and interleaved repositories in one VM. Bytecode fixtures use the production compiler.

```sh
cmake -S tests/scriptrepository -B build/script-repository-tests -G Ninja
cmake --build build/script-repository-tests
ctest --test-dir build/script-repository-tests --output-on-failure
```

默认 C++17；使用 `-DCMAKE_CXX_STANDARD=20` 验证 C++20。LSP 配置诊断和别名补全回归包含在 `tests/luaulsp` 的 `modules` 场景。完整宿主的无头执行还应验证用户仓库内未列为入口的源码与字节码文件。Ribbon、右键菜单及原生控件仍需人工检查。

Defaults to C++17; use `-DCMAKE_CXX_STANDARD=20` for C++20. LSP configuration diagnostics and alias completion are covered by the `modules` scenario in `tests/luaulsp`. Full-host headless checks should also execute source and bytecode files inside a user repository that are not manifest entries. Ribbon, context menus and native controls still require manual inspection.

真实宿主验证 / Production host verification:

```sh
python3 tests/scriptrepository/test_host.py --binary build/WingHexExplorer2
```

该测试使用临时 XDG 设置及数据目录，验证未列入清单的源码／字节码入口和并行常驻回调配置隔离，不读取或修改用户配置。可配置 `-DWINGHEX_HOST_BINARY="$PWD/build/WingHexExplorer2"` 将其注册到 CTest。
The test isolates XDG settings and data in temporary directories, checks unlisted source/bytecode entrypoints and parallel resident callbacks, and does not read or modify user settings. Register it with CTest using `-DWINGHEX_HOST_BINARY="$PWD/build/WingHexExplorer2"`.

模块查询接口可独立于运行时头文件使用，`modulequery.cpp` 专门检查这一依赖边界，并覆盖共享配置发现、文件路径边界、符号链接、限长读取、本地化字段及脚本后缀规则。
The module-query API is usable independently of the runtime header. `modulequery.cpp` checks that dependency boundary and covers shared configuration discovery, path containment, symlinks, bounded reads, localized metadata and script suffix rules.
