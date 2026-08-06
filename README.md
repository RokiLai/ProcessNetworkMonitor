# ProcessNetworkMonitor

ProcessNetworkMonitor 是 TrafficMonitor 的 Windows 插件：在任务栏显示总上传/下载速度，单击后查看按进程统计的实时网络占用。

## 功能

- 兼容 TrafficMonitor Plugin API v7，提供可替代内置网速项的“应用网速”显示项。
- 任务栏分两行显示上传、下载速度，并沿用 TrafficMonitor 的网卡、单位和刷新设置。
- 通过 Windows 内核网络 ETW 事件按 PID 聚合 TCP/UDP 流量。
- 弹层显示进程名、PID、下载速度、上传速度和相对占用条。
- 使用 EWMA 平滑速率，并通过排名迟滞减少列表频繁跳动。
- 最多保留 50 个活跃进程；窗口可显示约 15 行，支持滚轮和滚动条浏览。
- 自动跟随深色/浅色模式，并使用 TrafficMonitor 的主题色绘制占用条。
- 支持树状展开与右键菜单弹窗双模式查看进程的具体 TCP/UDP 网络连接（协议、本地/远程 IP 及端口、TCP 状态）。
- 右键进程可选择打开文件位置、查看网络连接明细或在二次确认后结束进程；系统关键进程受到保护。
- 提供进程分组、弹窗字体大小、日志保留时间和日志保存目录等插件设置，并支持直接查看诊断日志。

> 按进程采集依赖 Windows 内核 ETW 会话，但正常使用不需要以管理员身份启动 TrafficMonitor。

## 版本状态

- 最新正式版：[`v0.3.3`](https://github.com/RokiLai/ProcessNetworkMonitor/releases/tag/v0.3.3)
- 当前源码版本：`0.3.3`

`0.3.3` 修复进程名空白漏洞，增加网络连接明细弹窗，支持类 Excel 单元格框选/复制（Ctrl+C/Ctrl+A 与最简右键菜单），并优化了层级树状展开交互。

## 安装

1. 完全退出 TrafficMonitor。
2. 从 Release 下载与 TrafficMonitor 架构一致的 `ProcessNetworkMonitor-x64.dll` 或 `ProcessNetworkMonitor-x86.dll`，复制到 `TrafficMonitor.exe` 同级的 `plugins` 目录；文件名可保留，也可改为 `ProcessNetworkMonitor.dll`。
3. 正常启动 TrafficMonitor。
4. 在插件管理中确认 `Process Network Monitor` 已加载。
5. 在任务栏显示设置中勾选“应用网速”；如需避免重复，可隐藏内置上传、下载项目。

插件与 TrafficMonitor 的架构必须一致。默认构建命令生成 x64 DLL。

## 从源码构建

要求：

- Windows 10/11
- Visual Studio 2022 Build Tools（安装“使用 C++ 的桌面开发”）
- CMake 3.24 或更高版本

```powershell
cmake -S . -B build -A x64
cmake --build build --config Release --parallel
```

输出文件位于 `build\Release\ProcessNetworkMonitor.dll`。

如需验证 ETW 采集器，请在 PowerShell 中运行：

```powershell
cmake --build build --config Release --target CollectorSmoke
.\build\Release\CollectorSmoke.exe
```

测试程序运行约 10 秒；期间制造网络活动即可看到按进程输出的上下行字节速率。

也可以直接运行不依赖实时 ETW 权限的核心单元测试：

```powershell
ctest --test-dir build -C Release --output-on-failure
```

## 使用与排错

完整的安装、交互、构建、更新和排错说明见 [docs/使用说明.md](docs/使用说明.md)。

## 实现概览

ETW 后台线程接收网络事件并按 PID 累计字节数。TrafficMonitor 调用 `DataRequired` 时，插件根据两次快照的实际时间间隔换算每秒速率，并生成不可变快照供 UI 使用，不在 UI 路径执行阻塞式采集。任务栏总网速直接读取 TrafficMonitor 的监控值，弹层中的进程速率则来自 ETW，因此两者的统计范围可能受所选网卡和系统网络栈影响而略有差异。

仓库中的 GitHub Actions 会在 x64 和 Win32 架构下构建并运行核心测试；推送 `v*` 标签时还会生成对应架构的 Release DLL 附件。

## 第三方接口

`include/PluginInterface.h` 来自 TrafficMonitor 官方插件仓库，版权和许可遵循上游项目。

除上述第三方接口文件外，本项目采用 [MIT License](LICENSE)。
