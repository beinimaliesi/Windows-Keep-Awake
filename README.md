# Keep Awake

[![Build](https://github.com/beinimaliesi/Windows-Keep-Awake/actions/workflows/build.yml/badge.svg?branch=main)](https://github.com/beinimaliesi/Windows-Keep-Awake/actions/workflows/build.yml)

Windows 桌面小工具：一键保持系统与显示器唤醒，阻止空闲休眠与关屏。无托盘、无后台服务，关闭窗口即停止。

## 功能

- 单个开关（点击卡片区域切换；主窗口聚焦时也可按 Space/Enter）
- 键盘导航：Tab 在保活方式之间移动焦点
- 单实例运行：重复启动会恢复并激活已打开的窗口
- 四种可切换的保活方式，默认使用电源管理控制
- 可选开机自启：写入当前用户 Run 键，Windows 登录后自动启动并开启保活
- 关闭窗口前二次确认，避免误停止保活
- 高 DPI 适配（Per-Monitor V2，旧系统回退 Per-Monitor）
- 静态链接 MSVC 运行时，产物为可独立分发的单文件 exe

## 架构

```mermaid
graph TB
    subgraph Entry["进程入口 · main.cpp"]
        Main["wWinMain"]
        Mutex["命名互斥量<br/>Local\KeepAwake.SingleInstance"]
        Activate["激活已有窗口后退出"]
        Main --> Mutex
        Mutex -->|"已存在实例"| Activate
    end

    subgraph UI["界面层 · main_window.cpp"]
        Window["MainWindow<br/>持有当前策略与运行状态"]
        Paint["WM_PAINT / WM_DRAWITEM<br/>GDI+ 自绘 + 双缓冲"]
        Radios["4 × BS_OWNERDRAW 单选按钮<br/>SetWindowSubclass 处理 hover"]
        Window --> Paint
        Window --> Radios
    end

    subgraph Events["事件源"]
        Timer["WM_TIMER 1Hz"]
        Power["WM_POWERBROADCAST<br/>恢复 / 电源变化"]
        Timer -->|"OnTick()"| Window
        Power -->|"OnPowerBroadcast()"| Window
    end

    subgraph Core["策略层 · keep_awake.cpp"]
        Factory["CreateKeepAwakeStrategy"]
        Interface["KeepAwakeStrategy<br/>Start / Stop / Tick / Reapply / RuntimeWarning"]
        Factory --> Interface
    end

    subgraph Impl["四种实现"]
        S1["ThreadExecutionState<br/>SetThreadExecutionState"]
        S2["PowerRequest<br/>PowerCreateRequest / PowerSetRequest"]
        S3["KeySimulation<br/>SendInput + F15"]
        S4["MouseJiggle<br/>SendInput ±1px"]
    end

    Mutex -->|"首个实例"| Window
    Window -->|"StartAwake / StopAwake / SetMode"| Factory
    Window -->|"Tick() / Reapply()"| Interface
    Interface --> S1
    Interface --> S2
    Interface --> S3
    Interface --> S4
```

界面层只依赖 `KeepAwakeStrategy` 抽象接口，四种保活方式可互换；切换方式时先启动新策略、成功后再停止旧策略，失败则保留原策略。

## 四种保活方式

| 方式 | 原理 | 行为 |
|---|---|---|
| 线程保活 | `SetThreadExecutionState(ES_CONTINUOUS \| ES_SYSTEM_REQUIRED \| ES_DISPLAY_REQUIRED)` | 线程级声明系统与显示器保持唤醒；每 30 秒重申，系统恢复/电源变化时立即重申 |
| 电源管理控制 | `PowerCreateRequest` + `PowerSetRequest(SystemRequired / DisplayRequired)` | 进程级电源请求对象；对现代待机（Modern Standby）更可靠；系统恢复/电源变化时重新声明 |
| 按键模拟保活 | `SendInput` 合成 F15 按下/抬起 | 每 50 秒重置系统空闲计时器，类似 Caffeine for Windows |
| 鼠标微动保活 | `SendInput` 相对移动 +1px / -1px | 每 30 秒产生一次 +1/-1 像素往返，净位移为零 |

线程保活与电源管理控制直接请求系统与显示器保持唤醒；按键模拟保活与鼠标微动保活通过周期性合成输入重置空闲计时器。运行时切换方式会先启动新方式，成功后再停止旧方式；新方式启动失败时继续使用原方式。

> **屏保与空闲锁屏**：线程保活只重置显示器和系统空闲计时器，**不能阻止屏保**；如果启用了屏保并勾选「在恢复时显示登录屏幕」，仍可能被锁屏。电源管理控制在 `PowerRequestDisplayRequired` 成功时可阻止屏保和空闲锁屏；按键模拟与鼠标微动通过合成输入重置用户输入空闲计时器，也能阻止空闲屏保。默认方式为电源管理控制。

窗口会处理 `WM_POWERBROADCAST`：在系统恢复（`PBT_APMRESUMEAUTOMATIC` / `PBT_APMRESUMESUSPEND`）或电源状态变化（`PBT_APMPOWERSTATUSCHANGE`）后立即重新应用当前保活方式（线程/电源方式重申；输入模拟方式由下一次定时检查处理），无需等待下一次定时重申。

每种方式的完整原理、时序、失效条件与验证方法见 **[docs/implementation.md](docs/implementation.md)**。

## 系统要求

**最低支持：Windows 10 1607（Anniversary Update）64 位。** Windows 11 完全支持。

| 能力 | 最低版本 | 说明 |
|---|---|---|
| 进程启动 | Windows 10 1607 | `GetDpiForSystem` / `GetDpiForWindow` / `AdjustWindowRectExForDpi` / `GetSystemMetricsForDpi` 为静态导入符号，缺失时加载器直接报「无法定位程序输入点」 |
| Per-Monitor V2 DPI | Windows 10 1703 | 1703 之前自动回退到 Per-Monitor |
| 圆角窗口与浅色标题栏 | Windows 11 | 通过 `DwmSetWindowAttribute` 动态加载，Windows 10 上静默忽略 |

### 为什么不支持 Windows 7 / 8.1

不是设计取舍，而是**静态链接的硬性限制**。程序直接静态导入上表中的 DPI API；这些符号在 Windows 7 上不存在，exe 会在加载阶段失败，来不及执行任何回退代码。

若需要支持 Windows 7，必须做以下改造（当前未实施）：

1. 将四个 DPI API 改为 `LoadLibraryW` + `GetProcAddress` 运行时动态解析，缺失时回退到 `GetDeviceCaps(LOGPIXELSX)` 与 `AdjustWindowRectEx`；
2. `CMakeLists.txt` 中 `_WIN32_WINNT` 从 `0x0A00` 降至 `0x0601`；
3. `assets/app.manifest` 的 `supportedOS` 增加 Windows 7 GUID。

`PowerCreateRequest`、`SetThreadExecutionState`、`SendInput`、GDI+ 在 Windows 7 上均可用，不是障碍；主要成本在 DPI 封装层，且无法在当前开发环境（Windows 11）实测验证。

## 构建

依赖：

- Visual Studio 2022（MSVC v143）及 Windows 10/11 SDK
- CMake ≥ 3.21

```bash
cmake --preset vs2022-x64
cmake --build --preset vs2022-x64-release
```

产物：`build/vs2022-x64/Release/KeepAwake.exe`

### 安装包

安装包使用 [Inno Setup](https://jrsoftware.org/isinfo.php) 6.3+ 构建（需要 `x64compatible` 架构标识）。版本号自动取自 `CMakeLists.txt` 的 `project()` 声明，与 exe 内嵌的 `VERSIONINFO` 同源。

```powershell
./tools/build_installer.ps1              # 先构建再打包
./tools/build_installer.ps1 -SkipBuild   # 复用已有 Release exe
```

产物：`dist/KeepAwake-<version>-x64-setup.exe`

安装包特性：

- **全机安装**：安装时请求管理员权限（UAC），默认目录 `C:\Program Files\Keep Awake`，所有用户可用，卸载入口在「设置 → 应用」中可见；程序本身运行仍不需要管理员权限；
- 安装/卸载前检测单实例互斥量，程序运行中会提示先关闭；
- 支持静默安装（`/VERYSILENT`）与静默卸载（安装目录下 `unins000.exe /VERYSILENT`）；
- 仅允许在 Windows 10 1607 及以上、x64 或 ARM64（x64 仿真）系统安装。

GitHub Release 在推送 `v*` 标签时同时发布便携版 exe 与安装包。裸 exe 仍然是完全自包含的单文件，安装包只是额外分发形式。

### 校验下载文件

Release 附带 `SHA256SUMS.txt`，可校验产物完整性：

```bash
sha256sum -c SHA256SUMS.txt          # Linux / macOS / Git Bash / WSL
```

```powershell
Get-Content SHA256SUMS.txt | ForEach-Object {
    $hash, $file = $_ -split '  ', 2
    if ((Get-FileHash $file -Algorithm SHA256).Hash.ToLower() -eq $hash) { "$file OK" } else { "$file FAILED" }
}
```

产物未做代码签名，因此下载时 SmartScreen 会提示「未知发布者」。校验和只能证明文件在下载过程中未被篡改或损坏，不能证明发布者身份。

## 图标

`assets/app.ico` 包含 16/20/24/28/32/40/48/56/64/128/256 共 11 个尺寸；128 及以下使用 32 位 BMP + AND 掩码，256 使用 PNG。图标已通过资源脚本嵌入 exe，并在窗口创建和 DPI 变化时按系统尺寸设置标题栏与任务栏图标。

重新生成：

```bash
uv run --with pillow --python 3.12 tools/generate_icon.py --preview-dir agent-work
```

`--preview-dir` 可选，输出 256px 预览及 16/24/32/48px 放大预览。

## 实测

2026-11-29，在 Windows 11 上使用 v1.0.0 Release（默认“电源管理控制”方式）连续运行约 8 小时：

- 应用与系统保持运行；
- 系统未因空闲休眠；
- 未出现空闲锁屏。

这是单次手工验证，不是自动化回归测试；不同电源计划、屏保策略或组策略仍可能影响结果。线程保活方式的屏保限制见“已知限制”。

## 已知限制

所有方式都无法阻止以下情况：

- 手动 `Win+L` 锁屏
- 合盖 / 电源键触发的睡眠（取决于电源计划设置）
- 动态锁、Windows Hello 离开检测等系统级锁屏机制
- 注销、关机、重启

不能保证阻止：

- 组策略「交互式登录: 计算机不活动限制」或安全软件强制锁屏；是否受合成输入影响取决于策略实现。

方式差异：

- **线程保活不能阻止屏保**：`SetThreadExecutionState` 只重置显示器和系统空闲计时器；微软文档明确该函数不阻止屏保。若启用了屏保并勾选「在恢复时显示登录屏幕」，仍可能被锁屏。需要阻止屏保时请使用电源管理控制（`DisplayRequired` 成功时）、按键模拟或鼠标微动。

补充说明：

- 按键模拟保活发送的 F15 对绝大多数程序无副作用，但在个别对按键敏感的全屏软件中可能被识别。
- 鼠标微动保活会产生 1 像素往返移动，对依赖原始鼠标输入的程序（部分游戏、远程控制）可能有轻微影响。
- 若使用线程保活且屏幕保护程序勾选了「在恢复时显示登录屏幕」，建议将屏保设置为「无」，或改用电源管理控制/按键模拟/鼠标微动，避免空闲触发锁屏。
- 线程保活使用 `ES_DISPLAY_REQUIRED` 保持屏幕常亮，在部分 Windows 版本上可能影响任务计划程序的空闲判定，从而推迟 SSD TRIM、磁盘整理等空闲维护任务（PowerToys Awake 亦有相同说明；该说明源自 Windows 7 文档，Windows 8+ 的空闲检测机制不同，实际影响需按系统验证）；电源管理控制同样保持屏幕常亮，可能产生类似影响。需要时可手动执行维护。
- 程序运行无需管理员权限；使用安装包时，安装/卸载本身需要管理员权限（全机安装），便携版 exe 直接双击即可。
- 程序启动后默认开启保活；开机自启按当前 Windows 用户生效，只在该用户登录后启动，不是登录前启动。任务管理器的「启动应用」可以单独禁用该条目，禁用状态不会反映到本程序的复选框。卸载安装版时仅清理指向该安装目录的自启项，多用户机器上的其他用户需要各自取消。

## 许可证

[MIT](LICENSE) © 2026 Keep Awake contributors
