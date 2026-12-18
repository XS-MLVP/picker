# 模拟器与语言支持

## 模拟器

`picker export --sim` 接受以下选项：

| 选项 | 工具环境 | 说明 |
| --- | --- | --- |
| `verilator` | Verilator 与 C++ 编译器 | 默认选项；本文教程使用此环境 |
| `vcs` | VCS 及其许可证；FSDB 需要 Verdi | 提供 DPI/VPI、波形和代码覆盖率适配 |
| `gsim` | GSIM `master-2026-12-14-4ffac76` 或更新版本 | 支持 FIRRTL 导出、仿真推进、原生信号访问与 FST 波形 |
| `uvs` | UVS 配套工具链及许可证 | 提供仿真推进和 USDB 波形适配 |

波形和检查点需在导出时启用：

| 功能 | 导出选项 | 支持情况 |
| --- | --- | --- |
| FST 波形 | `-w trace.fst` | Verilator；GSIM release `master-2026-12-14-4ffac76` 或更新版本 |
| VCD 波形 | `-w trace.vcd` | Verilator |
| FSDB 波形 | `-w trace.fsdb` | VCS + Verdi |
| USDB 波形 | `-w trace.usdb` | UVS |
| 代码覆盖率 | `--coverage` | Verilator、VCS；具体指标由编译配置决定 |
| 检查点 | `--checkpoints` | Verilator |
| 原生内存读写 | `--rw mem_direct` | Verilator、GSIM |

`--rw mem_direct` 会为生成的模型头构建一个地址生成器，常规模型使用 C++17。
使用 `--timing` 时，Picker 自动检测模型头的 C++20 协程要求；使用 GCC 时还会加上
`-fcoroutines`。在生成的工程中，CMake 会把已配置的 C++ 编译器、工具链参数以及
Verilator 模型的预处理定义和链接依赖传给地址生成器的 Makefile。

GSIM 导出使用 FIRRTL 输入和 `--rw mem_direct`，支持 Python、C++、Java、Scala、Go 和 Lua 绑定。
FST 文件可以在导出时指定，也可以在运行时切换。GSIM 的 `FlushWaveform()` 会排队，
在后续记录波形的步进中处理；切换输出路径或调用 `Finish()` 会完成当前文件的写入。
GSIM 运行时尚未实现 VCD、DPI/VPI、代码覆盖率和检查点；`RefreshComb()` 目前也不会为 GSIM
重新计算组合逻辑。

使用 GCC 或 Clang 构建 Verilator 地址生成器时，默认使用 `MEM_DIRECT_PCH=auto`。构建会复用已有的
预编译头。GCC 至少有 3 个目标文件待编译，且按 `make -j` 和可用 CPU 数量计算需要分多批
编译、或预计重复解析的 root 头文件规模很大时，会自动生成预编译头。Clang 则在任务量
达到第四批时自动生成。向 `make` 传入
`MEM_DIRECT_PCH=0` 可关闭，传入 `MEM_DIRECT_PCH=1` 可强制启用。

<a id="unpacked-array-versions"></a>

### Unpacked 数组与 Verilator 版本

定长 unpacked 数组的 **DPI 与 mem_direct** 路径支持 **Verilator 5.026 及更新版本**。回归锚点为
5.026、5.052、5.054；其他功能的通用构建最低版本为 5.020。

| 数组访问路径 | RTL 回归覆盖 | 已验证的 Verilator 版本 |
| --- | --- | --- |
| DPI 端口 | Python、C++、Java | 5.026、5.052、5.054 |
| mem_direct 端口 | Python、C++、Java | 5.026、5.052、5.054 |
| mem_direct 内部数组 | Python、C++ | 5.026、5.052、5.054 |

设置 `ARRAY_EXTRA_LANGUAGES=1` 可运行额外的 Go/Lua 端口数组 RTL 回归。Scala 的聚合
fixture 已在 2.13.16 与 Verilator 5.052 上验证 unpacked 容器。

Verilator 5.054 修改了生成模型的文本形式，Picker 用独立的 5.054 解析实现处理：
状态区段改名为 `TRIVIALLY CONSTRUCTIBLE STATE`，存储类型增加全局限定符
（例如 `::CData`、`::VlUnpacked<::QData, 1>`），状态区段前多出 `TOP LEVEL PORTS`
union，被 decompose 的数组还会生成 `__BRA__N__KET__` 分量成员。存储布局本身未变。
Adder 的 mem_direct/FST 路径、unpacked 数组内部信号访问和 Python 聚合回归已在
Verilator 5.054 与 5.055 开发版上验证。

六种语言生成器使用同一套共享数组绑定实现，公开数组统一使用 xcomm 的递归 `XArray` API。
Picker 与 xcomm 使用匹配的工具链；升级后重新生成并编译 DUT 和单文件 `.xscfg` 配置。

原生元素地址及步长由 C++ 编译器根据生成模型计算。
更换 Verilator 或模型构建选项时，需要重新生成并一起编译访问代码、模型和布局元数据。

生成的辅助代码格式可以独立于存储布局发生变化。Picker 根据实际生成格式选择 trace
解析器，允许常量数组选择中的空白；DPI 优先使用声明的 C 符号。下标接口见
[数组端口访问](../guides/export.md#unpacked-array-ports)和
[内部原生数组](../guides/internal-signals.md#native-arrays)。

### Struct 与 packed 数组端口视图

packed/unpacked struct 与多维 packed 数组使用[聚合类型导出](../guides/export.md#struct-packed)
中介绍的递归 xcomm 容器。packed 对象绑定一个完整 `XData`，unpacked 对象绑定独立
字段或元素。布局从 RTL 自动派生，原生成员地址与步长由生成的 C++ 模型计算。
这些功能要求 **Verilator 5.048 及更新版本**。
上文普通 unpacked 数组仍保留 5.026 的最低版本。

| 访问路径 | RTL 回归语言 | 已验证的 Verilator 版本 |
| --- | --- | --- |
| DPI 与 mem_direct | Python、C++、Java | 5.052、5.054 |
| DPI 与 mem_direct | Go、Lua | 5.052、5.054 |
| VPI packed 聚合与 unpacked 数组 | Python、C++、Java、Go、Lua | 5.052、5.054 |
| VPI 递归访问 unpacked struct | Python、C++、Java、Go、Lua | 5.052、5.054 |
| DPI、mem_direct、VPI 聚合 fixture | Scala 2.13.16 | 5.052、5.054 |

5.048 仍是聚合视图的功能门槛（生成的 CMake 会校验），但 CI 回归锚点已收敛为
5.052 与 5.054，前者覆盖 5.050 的 `alignas` 与 unpacked struct 的 VPI 视图。

测试覆盖嵌套 struct、struct 数组、混合方向边界、65 位字段及原始 packed 整体值。
Python 还覆盖 packed struct 数组、多维 packed/unpacked 组合、多实例、enum 与整数
字段。VPI 视图使用 VPI 句柄和 Picker 从 RTL 得到的类型布局。访问 unpacked struct
需要 Verilator 5.052 或更新版本。VPI 聚合端口 fixture 已在六语言绑定上验证，
注册的 packed 类型布局来自端口。

使用原生 ABI 6 的匹配 xcomm SDK，并重新编译生成的 DUT。DPI setter 与 mem_direct
写入均直接访问所选独立字段或数组元素。

## 语言

| `--lang` | 运行或编译环境 |
| --- | --- |
| `python` | Python 及匹配的开发头文件 |
| `cpp` | C++20 编译器 |
| `java` | JDK |
| `scala` | JDK、Scala |
| `golang` | Go 和 C++ 编译器 |
| `lua` | Lua 及开发头文件 |

生成时需要已安装对应语言的绑定资源。检查方法和示例命令见[多语言指南](../guides/languages.md)。

## 平台与分发

Linux 是主要构建环境，macOS 可使用 Verilator 和源码构建。Picker wheel 按操作系统和架构选择，配套的 `uc-xcomm` wheel 还需匹配 Python 小版本，例如 `cp312` 表示 CPython 3.12。

生成的模型与导出时的工具链和运行库一起使用。更换这些依赖后，重新生成并编译模型。分发前在目标环境运行[加法器教程](../tutorials/first-dut.md)中的短测试，可以检查导入、宽信号和仿真推进。
