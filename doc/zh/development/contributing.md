# 开发与测试

在源码目录完成[安装步骤](../guides/installation.md)后，即可修改、编译和运行测试。先阅读[生成与运行原理](../explanation/architecture.md)，有助于确定改动位置。

## 源码目录

| 路径 | 内容 |
| --- | --- |
| `src/picker.cpp` | 命令行参数和 export/pack 流程 |
| `src/parser/` | RTL、事务、文件列表和信号布局解析 |
| `src/codegen/` | 整理解析结果，生成模板数据 |
| `include/codegen/render_tags.hpp` | 模板渲染变量的唯一声明处 |
| `template/lib/` | 模拟器包装和构建配置 |
| `template/<语言>/` | 每个语言包都有自己的接口、示例、`build.ninja` 和 `build_inputs.json`。例如，修改 Python 扩展的链接或测试命令只需编辑 `template/python/build.ninja`。 |
| `test/` | 单元测试、导出集成测试和发布脚本测试 |
| `example/` | 可运行的设计与测试示例 |
| `doc/zh/`、`doc/en/` | 中英文文档 |

修改生成的源码时，编辑源码模板并重新导出示例。构建文件直接写原生 Ninja，包需要的输入用普通 JSON 声明，注释放在对应规则旁。`rules/configure_project.py` 读导出配置并选择规则文件，编译侧无需 Inja 标签。`dependence/` 下的库各自维护，修改依赖时在其仓库单独提交。

## 模板变量

模板变量在 `include/codegen/render_tags.hpp` 的 `PICKER_RENDER_TAGS` 列表中声明一次：一行同时给出 `tags::<id>` 常量、模板中的 `__UPPER_SNAKE__` 名称、类型、作用域和双语文档。C++ 侧一律通过常量写 key：

```cpp
data[tags::top_module_name] = dst_module_name;
```

新增、重命名或删除变量时：

1. 修改 `PICKER_RENDER_TAGS` 中的对应行。
2. 修改 `src/codegen/` 中的赋值和 `template/` 中的引用。
3. 运行 `python scripts/check_render_tags.py --docs` 重新生成 `doc/zh/reference/render-tags.md` 和 `doc/en/reference/render-tags.md`。
4. 运行 `python scripts/check_render_tags.py` 校验声明、生产者、模板和文档是否一致，CI 会执行同样的检查。

内部流程键（如 `signal_tree`）用普通 `snake_case` 声明为 `internal` 作用域。

## 运行测试

构建并执行 C++ 单元测试：

```sh
make unit_tests NPROC=4 BUILD_XSPCOMM_SWIG=python,java
```

按改动选择集成测试：

| 修改内容 | 测试命令 |
| --- | --- |
| Python 导出与模板 | `make -C test export_python` |
| 文件列表 | `make -C test export_filelist` |
| 复杂端口解析 | `make -C test export_complex_port` |
| RTL 参数与宏覆盖 | `make -C test export_rtl_params` |
| Unpacked 数组端口与内部原生数组 | `make -C test export_unpacked_array` |
| 递归 struct 与 packed 数组端口视图 | `make -C test export_aggregate_views` |
| 内部信号与 VPI | `make -C test export_vpi_python` |
| 事务打包 | `make -C test pack_transaction` |
| RTL 转事务 | `make -C test pack_from_rtl` |
| 发布脚本 | `python3 -m unittest discover -s test/release -v` |
| 文档 | [检查与预览](documentation.md) |

完整集成测试使用 `make -C test all`，需要对应语言和模拟器环境。preflight 检查并按需构建绑定；需要保留其他构建产物时使用独立 checkout。记录工具版本和测试结果。
安装 Go、Lua、Scala 工具链及对应 xcomm 绑定后，运行 `export_aggregate_views` 时设置
`AGGREGATE_EXTRA_LANGUAGES=1`，即可纳入这些语言的 RTL 测试。
普通 unpacked 数组的额外 Go/Lua 回归使用 `ARRAY_EXTRA_LANGUAGES=1`。

VPI 回归将基础聚合访问与 `test_vpi_unpacked_struct_*` 分开报告。同一语言复用构建产物，
每个用例在独立进程中运行。

## 提交改动

在独立分支修改并向 `master` 提交 PR。说明问题的触发方式、修改后的行为和运行过的测试。接口变更同步更新中英文参考和示例。

每个 PR 选择一个 `release:patch`、`release:minor` 或 `release:major` 标签。合并后的发布过程见[发行维护](releases.md)。问题报告需要的材料见[故障排查](../reference/troubleshooting.md)。
