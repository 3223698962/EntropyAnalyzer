# Entropy Analyzer

Native Windows 文件夹熵值分析工具，基于 C++17 和 [WUI](https://github.com/3223698962/EntropyAnalyzer/tree/main/thirdparty/wui) 构建。

## 功能

- 递归扫描文件夹，计算每个文件的 Shannon 熵、卡方分布、可打印字符比、零字节比、RLE 压缩分数
- 三个扫描深度：Level 1（顶层）、Level 2（递归）、Level 3（深度）
- 大文件分段采样策略（头、中、尾），避免完整读取
- 自动识别文件类型：存档、加密、媒体、文档、可执行文件等
- 五级分类：**Suspicious** → **Review** → **Expected High** → **Normal** → **Error**
- GPU 检测（DXGI），显示适配器和显存信息
- 结果筛选：按状态、文件类型、熵值范围过滤
- CSV 导出当前筛选结果
- 最大 5000 行可见渲染，导出不受限制

## 截图

TODO

## 构建

### 环境要求

- Visual Studio 2022+ 或 MinGW-w64
- CMake 3.20+
- Windows SDK 10.0+

### 使用 CMake

```bash
cmake -B build -S .
cmake --build build --config Release
```

### 使用 PowerShell 脚本

```powershell
.\build_wui.ps1
```

## 使用

```powershell
.\build-wui-manual\EntropyAnalyzerWui.exe
```

1. 点击 **Browse...** 选择目标文件夹
2. 选择扫描深度（Level 1/2/3）
3. 点击 **Scan** 开始扫描
4. 使用下拉框和输入框筛选结果
5. 点击 **Export CSV** 导出筛选后的结果

## 算法

扫描器综合以下信号进行判断，而非仅依赖单一熵值：

| 指标 | 说明 |
|------|------|
| Shannon Entropy | 字节分布的信息熵（0–8） |
| Chi-Square | 与均匀分布的偏离程度 |
| Printable Ratio | 可打印 ASCII 字符占比 |
| Zero Ratio | 零字节占比 |
| RLE Score | 游程编码压缩分数 |

已知的压缩/媒体/加密格式（如 `.zip`, `.png`, `.mp4`）被标记为 **Expected High**；未知文件类型中出现高熵 + 类随机分布则标记为 **Suspicious**。

## 项目结构

```
EntropyAnalyzer/
├── src/                    # 应用源码
│   ├── Main.cpp            # WUI 界面入口
│   ├── EntropyCore.cpp     # 熵值计算核心
│   ├── EntropyCore.h       # 数据结构定义
│   └── entropy_wui.rc      # Windows 资源文件
├── thirdparty/
│   └── wui/                # WUI 界面库
├── CMakeLists.txt
├── build_wui.ps1           # 构建脚本
└── README.md
```

## 许可

本项目基于 [Boost Software License 1.0](LICENSE) 开源。依赖的 WUI 库同样使用 BSL-1.0 许可证。
