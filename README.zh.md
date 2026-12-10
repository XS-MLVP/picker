# Picker

[![PyPI](https://img.shields.io/pypi/v/uc-picker?style=flat-square&logo=pypi&logoColor=white)](https://pypi.org/project/uc-picker/)
[![Python](https://img.shields.io/badge/python-3.11%E2%80%933.14-blue?style=flat-square&logo=python&logoColor=white)](doc/zh/guides/installation.md)
[![PR CI](https://img.shields.io/github/actions/workflow/status/XS-MLVP/picker/ci.yml?event=pull_request&style=flat-square&label=PR%20CI&logo=github)](https://github.com/XS-MLVP/picker/actions/workflows/ci.yml?query=event%3Apull_request)
[![License](https://img.shields.io/badge/license-MulanPSL--2.0-blue?style=flat-square)](https://github.com/XS-MLVP/picker/blob/master/LICENSE)
[![Docs](https://img.shields.io/badge/docs-Guide-0A7EA4?style=flat-square)](doc/zh/index.md)
[![GitHub Stars](https://img.shields.io/github/stars/XS-MLVP/picker?style=social)](https://github.com/XS-MLVP/picker)

中文 | [English](README.md)

Picker 将 Verilog/SystemVerilog 设计导出为 Python、C++、Java、Scala、Go 或 Lua 模块，方便你用熟悉的语言编写硬件测试。测试代码可以读写信号、推进时钟、检查结果和保存波形。Picker 也支持生成连接 Python 与 UVM 的事务桥。

Python 发行包名为 `uc-picker`，命令仍为 `picker`，依赖 `uc-xcomm` 和 SWIG。

Verilator 5.026 及更新版本下，定长 unpacked 数组端口在六种语言绑定中均按 RTL 原始下标访问，可通过带下标的 DPI 访问器或原生内存布局访问。参见[导出 unpacked 数组端口](doc/zh/guides/export.md#unpacked-array-ports)。

## 开始使用

先[安装 Picker](doc/zh/guides/installation.md)，再从包含 `example/Adder/Adder.v` 的仓库根目录执行下面的命令。Picker 会自动编译 Python 模块：

```sh
picker export example/Adder/Adder.v --sname Adder --lang python \
    --sim verilator --tdir build/docs-adder/Adder -j 2
PYTHONPATH=build/docs-adder python3 - <<'PY'
from Adder import DUTAdder
dut = DUTAdder()
dut.a.value, dut.b.value, dut.cin.value = 2, 3, 1
dut.Step(1)
print(f"sum={dut.sum.value}, cout={dut.cout.value}")
dut.Finish()
PY
```

看到 **`sum=6, cout=0`** 就跑通了。现在可以改 Python 里的输入再运行，不用重新编译。[加法器教程](doc/zh/tutorials/first-dut.md)还会演示怎么检查进位和溢出。

## 文档

[完整中文文档](doc/zh/index.md) · [English documentation](doc/en/index.md)

- 使用：[导出 RTL](doc/zh/guides/export.md)、[时钟与波形](doc/zh/guides/simulation.md)、[内部信号](doc/zh/guides/internal-signals.md)、[多语言](doc/zh/guides/languages.md)、[UVM](doc/zh/guides/uvm-tlm.md)。
- 查询：[命令行](doc/zh/reference/cli.md)、[DUT API](doc/zh/reference/dut-api.md)、[故障排查](doc/zh/reference/troubleshooting.md)。
- 开发：[工作原理](doc/zh/explanation/architecture.md)、[贡献与测试](CONTRIBUTING.md)、[文档与 Wiki](doc/zh/development/documentation.md)。

## 社区

问题和建议请提交到 [GitHub Issues](https://github.com/XS-MLVP/picker/issues)。社区 QQ 群：600480230。更多验证资料见 [MLVP 文档](https://open-verify.cc/mlvp/docs/)。

[行为准则](https://github.com/XS-MLVP/picker/blob/master/CODE_OF_CONDUCT.md) · [安全报告](https://github.com/XS-MLVP/picker/blob/master/SECURITY.md) · [许可证](https://github.com/XS-MLVP/picker/blob/master/LICENSE)
