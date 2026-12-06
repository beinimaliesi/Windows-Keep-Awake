# Keep Awake 实现原理

本文描述四种保活方式在 Windows 上的工作机理、生效范围、失效条件和验证方法。对应实现位于 `src/keep_awake.cpp` 与 `src/main_window.cpp`。

## 1. 背景：Windows 的空闲计时与锁屏

Windows 电源管理根据多个空闲计时器决定何时关屏、睡眠或触发屏保：

| 计时器 | 主要作用 | 影响因素 |
|---|---|---|
| 用户输入空闲计时器 | 屏保、空闲锁屏；部分版本的 Task Scheduler 空闲判定 | 键盘/鼠标输入，包括 `SendInput` 合成输入 |
| 系统空闲计时器 | 电源计划中的“睡眠”超时 | 用户输入、`ES_SYSTEM_REQUIRED`、系统电源请求 |
| 显示器空闲计时器 | 电源计划中的“关闭显示器”超时 | 用户输入、`ES_DISPLAY_REQUIRED`、显示电源请求 |

电源计划通常配置两项超时：关闭显示器 X 分钟、进入睡眠 Y 分钟。

> 屏保和空闲锁屏由**用户输入空闲计时器**驱动，不是显示器空闲计时器。`ES_DISPLAY_REQUIRED` 只重置显示器空闲计时器，因此不能阻止屏保；只有按键/鼠标合成输入和 `PowerRequestDisplayRequired` 才能阻止空闲屏保。

锁屏可能来自：

- 手动 `Win+L`
- 屏幕保护程序 + “在恢复时显示登录屏幕”
- 关闭显示器 + “唤醒时需要登录”
- 组策略“交互式登录: 计算机不活动限制”
- 动态锁、Windows Hello 存在检测
- 合盖 / 电源键（取决于电源计划）
- 注销、关机、重启

四种保活方式分为两类：

- **直接请求**（线程保活、电源管理控制）：直接向电源管理器声明系统与显示器需要保持工作。
- **重置空闲**（按键模拟保活、鼠标微动保活）：周期性合成输入，使空闲计时器不断归零，间接阻止空闲休眠、关屏和空闲锁屏。

三种计时器与四种保活方式的作用关系如下：

```mermaid
graph LR
    subgraph M["两类机制"]
        Direct["直接请求<br/>线程保活 / 电源管理控制"]
        Reset["重置空闲<br/>按键模拟 / 鼠标微动"]
    end

    subgraph T["三个空闲计时器"]
        T1["用户输入空闲<br/>屏保 / 空闲锁屏"]
        T2["系统空闲<br/>睡眠"]
        T3["显示器空闲<br/>关闭显示器"]
    end

    Direct ==>|"声明需求"| T2
    Direct ==>|"声明需求"| T3
    Direct -.->|"线程保活在此无效"| T1
    Reset -->|"归零全部计时器"| T1
    Reset --> T2
    Reset --> T3

    style T1 fill:#E8F0FE,stroke:#1A73E8,stroke-width:2px
    style Direct fill:#E6F4EA,stroke:#1E8E3E
    style Reset fill:#F1F3F4,stroke:#5F6368
```

机制级抽象只表达结构关系；每种方式对各计时器的精确作用见下方矩阵。

关键差异：

| 保活方式 | 用户输入空闲 | 系统空闲 | 显示器空闲 |
|---|---|---|---|
| 线程保活 | ✗ 不生效 | ✓ `ES_SYSTEM_REQUIRED` | ✓ `ES_DISPLAY_REQUIRED` |
| 电源管理控制 | ✓ `DisplayRequired` | ✓ `SystemRequired` | ✓ `DisplayRequired` |
| 按键模拟保活 | ✓ 合成输入 | ✓ 间接 | ✓ 间接 |
| 鼠标微动保活 | ✓ 合成输入 | ✓ 间接 | ✓ 间接 |

线程保活是唯一**不能阻止屏保**的方式，原因就是 `SetThreadExecutionState` 没有针对用户输入空闲计时器的机制。

> 所有方式都无法阻止手动锁屏、合盖/电源键、注销/关机等系统级行为。组策略或安全软件强制的锁屏/休眠是否受合成输入影响取决于策略实现，不能保证。

## 2. 线程保活：SetThreadExecutionState

### 2.1 API 与标志

```c
EXECUTION_STATE SetThreadExecutionState(EXECUTION_STATE esFlags);
```

| 标志 | 值 | 含义 |
|---|---|---|
| `ES_SYSTEM_REQUIRED` | `0x00000001` | 重置系统空闲计时器，阻止自动睡眠 |
| `ES_DISPLAY_REQUIRED` | `0x00000002` | 重置显示器空闲计时器，保持屏幕常亮 |
| `ES_CONTINUOUS` | `0x80000000` | 让状态持续有效，直到显式清除 |
| `ES_AWAYMODE_REQUIRED` | `0x00000040` | 离开模式（本项目未使用） |

本项目调用：

```cpp
SetThreadExecutionState(ES_CONTINUOUS | ES_SYSTEM_REQUIRED | ES_DISPLAY_REQUIRED);
```

停止时清除状态：

```cpp
SetThreadExecutionState(ES_CONTINUOUS);
```

返回值为 0 表示调用失败。

### 2.2 线程级语义

`SetThreadExecutionState` 的执行状态属于**调用线程**，不是进程：

- 设置与清除必须在同一线程上完成；
- 线程退出后，该线程的执行状态自动失效；
- 本项目在 UI 线程上 Start/Stop，而 UI 线程的生命周期等于进程生命周期，因此状态可以稳定保持；
- 停止时由同一线程调用 `ES_CONTINUOUS` 复位。

PowerToys Awake 使用一个专用的 monitor 线程持有状态，目的是让电源状态与 UI/定时器线程解耦。对本项目这种单窗口应用，UI 线程调用在行为上等价。

### 2.3 本项目的时序

| 时机 | 行为 |
|---|---|
| 开启 | 设置 `ES_CONTINUOUS \| ES_SYSTEM_REQUIRED \| ES_DISPLAY_REQUIRED` |
| 运行中 | 每 30 秒重新调用一次，覆盖电源策略变化等边界情况 |
| 系统恢复 / 电源状态变化 | 收到 `WM_POWERBROADCAST` 的 `PBT_APMRESUMEAUTOMATIC`、`PBT_APMRESUMESUSPEND`、`PBT_APMPOWERSTATUSCHANGE` 时立即重申 |
| 停止 | `SetThreadExecutionState(ES_CONTINUOUS)` |

### 2.4 生效范围

- 阻止系统因空闲进入睡眠；
- 阻止显示器因空闲关闭；
- **不阻止屏保，也不阻止由屏保或“交互式登录: 计算机不活动限制”策略造成的空闲锁屏**。`ES_DISPLAY_REQUIRED` 只重置显示器空闲计时器；屏保/空闲锁屏依赖用户输入空闲计时器。微软文档明确说明：“This function does not stop the screen saver from executing.”；
- 不阻止 `Win+L`、组策略强制锁屏、动态锁、合盖/电源键、注销/关机。

### 2.5 注意事项

- `ES_DISPLAY_REQUIRED` 在部分 Windows 版本上可能影响任务计划程序的空闲判定，从而推迟 SSD TRIM、磁盘整理等空闲维护任务（该说明源自 Windows 7 文档，Windows 8+ 的空闲检测机制不同，实际影响需按系统验证）。
- 该 API 不需要管理员权限。
- 本项目启动失败时会在界面显示“启动失败”；运行中的周期重申失败会切换为“保持异常”并在底部显示警告。

## 3. 电源管理控制：PowerCreateRequest / PowerSetRequest

### 3.1 对象模型

```c
HANDLE PowerCreateRequest(REASON_CONTEXT *Context);
BOOL   PowerSetRequest(HANDLE PowerRequest, POWER_REQUEST_TYPE RequestType);
BOOL   PowerClearRequest(HANDLE PowerRequest, POWER_REQUEST_TYPE RequestType);
```

- `PowerCreateRequest` 创建一个电源请求对象句柄。`REASON_CONTEXT` 中的原因字符串会出现在 `powercfg /requests` 中，便于诊断。
- `PowerSetRequest` 按类型添加请求；同一个对象可以同时持有多个请求。
- `PowerClearRequest` 清除单个请求；`CloseHandle` 释放对象并清除其全部请求。

常用请求类型：

| 类型 | 作用 |
|---|---|
| `PowerRequestDisplayRequired` | 保持显示器开启 |
| `PowerRequestSystemRequired` | 阻止系统自动睡眠 |
| `PowerRequestExecutionRequired` | 阻止进程被挂起（Windows 8+） |
| `PowerRequestAwayModeRequired` | 离开模式（媒体场景） |

本项目使用 `PowerRequestSystemRequired` + `PowerRequestDisplayRequired`，未使用 Execution/AwayMode。

### 3.2 本项目的实现

```cpp
static wchar_t reason[] = L"Keep Awake 正在保持系统与显示器唤醒";

POWER_REQUEST_CONTEXT context{};
context.Version = POWER_REQUEST_CONTEXT_VERSION;
context.Flags = POWER_REQUEST_CONTEXT_SIMPLE_STRING;
context.Reason.SimpleReasonString = reason;

HANDLE request = PowerCreateRequest(&context);
PowerSetRequest(request, PowerRequestSystemRequired);
PowerSetRequest(request, PowerRequestDisplayRequired);
```

| 时机 | 行为 |
|---|---|
| 开启 | 创建请求对象；`SystemRequired` 失败则启动失败；`DisplayRequired` 失败时保留系统请求，并在界面显示“保持异常” |
| 系统恢复 / 电源状态变化 | 对现有请求对象重新 `PowerSetRequest`，不重建对象；失败时界面显示降级警告 |
| 停止 | `PowerClearRequest` 清除两个请求，然后 `CloseHandle` |

电源请求对象不依赖调用线程，句柄有效期间请求持续生效。进程退出时系统也会释放该对象。

微软 `POWER_REQUEST_TYPE` 文档说明，`PowerRequestDisplayRequired` 请求生效时会保持显示器开启、阻止屏保启动（并停止已运行的屏保），并阻止会话在空闲后自动锁定。因此电源管理控制是四种方式中唯一直接阻止空闲锁屏的方式。

### 3.3 与线程保活的区别

| 维度 | 线程保活 | 电源管理控制 |
|---|---|---|
| 作用域 | 线程 | 进程 / 句柄对象 |
| 生命周期 | 线程退出即失效 | 句柄关闭前持续 |
| 诊断信息 | 进程名 | 可携带原因字符串 |
| Modern Standby | 可用 | 更直接、更易诊断 |

两者都直接请求系统与显示器保持工作，不依赖输入事件。功能上高度重叠；电源管理控制更适合需要明确原因、对象生命周期或现代待机诊断的场景。

## 4. 按键模拟保活：SendInput + F15

### 4.1 原理

`SendInput` 把键盘事件插入系统输入流。合成输入会更新系统记录的最后输入时间，效果与真实按键相同：

- 系统空闲计时器归零 → 延迟自动睡眠；
- 显示器空闲计时器归零 → 延迟关屏；
- 屏保与空闲锁屏的计时器归零 → 避免空闲触发。

它**不直接请求电源状态**。如果系统已被其他程序或策略置于睡眠/关屏，合成输入无法“顶住”这些请求；它的作用是让空闲计时器永远达不到超时阈值。

### 4.2 为什么选 F15

- `VK_F15`（`0x7E`）是绝大多数应用不会使用的功能键；
- 即使被识别，通常也没有可见行为；
- Caffeine for Windows 也采用“每 59 秒发送一次 F15”的方案；本项目使用 50 秒，为常见的 1 分钟最小空闲超时留出更多余量。

### 4.3 本项目的时序

```cpp
INPUT inputs[2]{};
inputs[0].type = INPUT_KEYBOARD;
inputs[0].ki.wVk = VK_F15;
inputs[1] = inputs[0];
inputs[1].ki.dwFlags = KEYEVENTF_KEYUP;
SendInput(2, inputs, sizeof(INPUT));
```

| 时机 | 行为 |
|---|---|
| 开启 | 立即发送一次 F15（按下 + 抬起）；发送失败则启动失败 |
| 运行中 | 每 50 秒发送一次（由 1 秒 UI 定时器驱动，使用 `GetTickCount64` 计算实际间隔） |
| 停止 | 停止定时器，无额外清理 |

50 秒留出余量，低于常见的 1 分钟最小空闲超时。运行中的发送失败会切换为“保持异常”并在底部显示警告，下次发送成功后恢复。

### 4.4 失效条件与副作用

- 工作站锁定/安全桌面激活时，`SendInput` 通常无法向该桌面注入输入；
- UIPI（用户界面权限隔离）可能阻止低完整性进程向高完整性窗口注入输入；
- 个别全屏游戏、远程控制或宏软件可能识别 F15；
- 不产生电源请求，`powercfg /requests` 中看不到它。

## 5. 鼠标微动保活：SendInput 相对移动

### 5.1 原理

每 30 秒发送两个相对鼠标移动事件：

```text
dx = +1 像素
dx = -1 像素
```

两次移动的净位移为 0，光标最终回到原位，但系统处理了两次鼠标输入事件，用户输入空闲计时器被重置。与按键模拟一样，它通过“重置空闲计时器”间接阻止空闲休眠、关屏和空闲锁屏。

### 5.2 本项目的时序

| 时机 | 行为 |
|---|---|
| 开启 | 仅启动计时，不立即移动 |
| 运行中 | 每 30 秒执行一次 +1/-1（由 1 秒 UI 定时器驱动，使用 `GetTickCount64` 计算实际间隔） |
| 停止 | 停止定时器，无额外清理 |

30 秒远低于常见的关屏/睡眠超时。运行中的发送失败会切换为“保持异常”并在底部显示警告，下次发送成功后恢复。

### 5.3 失效条件与副作用

- 与按键模拟相同：不直接请求电源状态，系统已被其他程序/策略休眠时无效；
- 依赖原始鼠标输入的程序（部分游戏、远程桌面、自动化工具）可能感知到事件；
- 若光标位于屏幕边缘，`+1` 可能被裁剪，`-1` 会造成 1 像素的净偏移（概率较低）；
- `powercfg /requests` 中不可见；可用 `GetLastInputInfo` 观察空闲计时被重置。

## 6. 四种方式对比

| 维度 | 线程保活 | 电源管理控制 | 按键模拟保活 | 鼠标微动保活 |
|---|---|---|---|---|
| 核心 API | `SetThreadExecutionState` | `PowerCreateRequest` / `PowerSetRequest` | `SendInput`（F15） | `SendInput`（相对移动） |
| 作用层次 | 线程执行状态 | 进程电源请求对象 | 合成输入 | 合成输入 |
| 直接阻止系统睡眠 | 是 | 是 | 间接 | 间接 |
| 保持显示器开启 | 是 | 是 | 间接 | 间接 |
| 阻止屏保/空闲锁屏 | 否 | 是（`DisplayRequired` 成功时） | 是（重置输入空闲） | 是（重置输入空闲） |
| 依赖输入事件 | 否 | 否 | 是 | 是 |
| `powercfg /requests` 可见 | 通常可见（进程） | 是（含原因） | 否 | 否 |
| Modern Standby | 可用 | 更直接 | 取决于空闲策略 | 取决于空闲策略 |
| 主要副作用 | 可能影响任务计划程序空闲检测（系统版本相关） | 同左 | F15 可能被个别程序识别 | 原始输入程序可能感知微动 |

> 本项目默认使用电源管理控制：`SystemRequired` 成功时阻止系统睡眠，`DisplayRequired` 成功时还能阻止屏保和空闲锁屏；若 `DisplayRequired` 失败，界面会显示降级警告。

## 7. 与 PowerToys Awake 的对照

PowerToys Awake 是同类实现中的参考实现，其核心同样使用 `SetThreadExecutionState`：

- 标志：`ES_CONTINUOUS | ES_SYSTEM_REQUIRED`，开启“保持屏幕常亮”时追加 `ES_DISPLAY_REQUIRED`；
- 使用专用 monitor 线程持有状态；
- 在系统恢复/电源状态变化时重新应用状态。

本项目的“线程保活”与它属于同一机制。差异点：

- 本项目在 UI 线程调用，UI 线程生命周期等于进程生命周期；
- 额外使用每 30 秒周期重申，作为事件重放的补充；
- 不提供 PowerToys 的定时/过期模式、托盘、CLI 和“锁屏后允许关闭显示器”策略。

参考：<https://github.com/microsoft/PowerToys/blob/main/src/modules/awake/README.md>

## 8. 验证方法

### 8.1 查看电源请求

在管理员终端执行：

```powershell
powercfg /requests
```

开启“线程保活”或“电源管理控制”后，通常可以看到对应进程；电源管理控制还会显示原因字符串。关闭应用后条目应消失。

### 8.2 观察输入空闲

按键模拟与鼠标微动不会出现在 `powercfg /requests` 中。可以用 `GetLastInputInfo` 观察空闲秒数是否被周期性重置：

```powershell
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class IdleInfo {
    [StructLayout(LayoutKind.Sequential)]
    public struct LASTINPUTINFO { public uint cbSize; public uint dwTime; }
    [DllImport("user32.dll")]
    public static extern bool GetLastInputInfo(ref LASTINPUTINFO plii);
    [DllImport("kernel32.dll")]
    public static extern uint GetTickCount();
}
"@

$info = New-Object IdleInfo+LASTINPUTINFO
$info.cbSize = [Runtime.InteropServices.Marshal]::SizeOf($info)
while ($true) {
    [IdleInfo]::GetLastInputInfo([ref]$info) | Out-Null
    "idle = {0:N1}s" -f (([IdleInfo]::GetTickCount() - $info.dwTime) / 1000)
    Start-Sleep -Seconds 1
}
```

开启按键模拟后，空闲秒数应每约 50 秒回到 0 附近；开启鼠标微动后应每约 30 秒回到 0 附近。

### 8.3 实际行为测试

可临时把电源计划的“关闭显示器”和“睡眠”超时改为 2 分钟，分别开启四种方式，观察系统是否保持唤醒。

> 这会修改系统电源设置。测试前请记录原值，测试后恢复。

### 8.4 恢复与释放

- 点击关闭按钮会进行二次确认；确认后停止当前方式并释放电源状态/请求；
- 取消关闭时，保活状态保持不变；
- 运行中切换方式时，先启动新方式，成功后再停止旧方式，界面计时保持连续；新方式启动失败时保留旧方式并提示；
- 运行中发送/重申失败时，界面显示“保持异常”和具体警告；下次成功后恢复。

### 8.5 屏保/空闲锁屏

线程保活无法阻止屏保。可临时启用 1 分钟屏保并勾选「在恢复时显示登录屏幕」，分别测试四种方式：

- 线程保活：屏保仍会启动；
- 电源管理控制：`DisplayRequired` 成功时屏保不启动；
- 按键模拟/鼠标微动：通过合成输入重置用户输入空闲计时器，屏保不启动。

> 这会修改系统屏保设置。测试前请记录原值，测试后恢复。

### 8.6 单实例启动

启动第一个实例后再次运行 exe，第二个进程应在约 1 秒内退出（退出码 0），并把已有窗口恢复到前台；任务管理器中只保留一个 `KeepAwake.exe`。

实现上使用 `Local\KeepAwake.SingleInstance` 命名互斥量（按登录会话隔离）；第二个进程通过 `EnumWindows` 按窗口类名查找已有主窗口，恢复/置前并退出。

## 9. 平台基线与 UI 实现

### 9.1 最低系统版本

最低支持 Windows 10 1607 64 位。程序静态导入以下 DPI API，它们在 Windows 10 1607 之前不存在，缺失会导致加载器拒绝启动：

| 符号 | 引入版本 | 使用位置 |
|---|---|---|
| `GetDpiForSystem` | Windows 10 1607 | `MainWindow::Create` |
| `GetDpiForWindow` | Windows 10 1607 | `MainWindow::Create` / `OnCreate` |
| `AdjustWindowRectExForDpi` | Windows 10 1607 | `MainWindow::Create` / `ResizeToClientDip` |
| `GetSystemMetricsForDpi` | Windows 10 1607 | `MainWindow::UpdateWindowIcon` |

Per-Monitor V2（`app.manifest` 中的 `dpiAwareness`）需要 Windows 10 1703；更早版本自动回退到 `dpiAware true/pm`。

`ApplyWindowFrameStyle` 中的圆角、浅色标题栏等 `DwmSetWindowAttribute` 属性需要 Windows 11，采用运行时动态加载，Windows 10 上属性调用被系统忽略，不影响其余功能。

保活相关的 `SetThreadExecutionState`、`PowerCreateRequest`、`SendInput` 最低支持 Windows 7，不构成版本约束；GDI+ 1.0 同样自 Windows XP 起可用。**因此平台下限完全由 DPI API 决定，而非保活能力。**

### 9.2 如需下探到 Windows 7

必须改造而非仅改 manifest：

1. 将 9.1 表中的四个 API 改为运行时动态解析（参照 `ApplyWindowFrameStyle` 的 `LoadLibraryW` + `GetProcAddress` 模式），缺失时回退到 `GetDeviceCaps(LOGPIXELSX)` / `AdjustWindowRectEx`；
2. `CMakeLists.txt` 的 `_WIN32_WINNT` 由 `0x0A00` 改为 `0x0601`，否则编译期仍会引用不可用声明；
3. `assets/app.manifest` 的 `supportedOS` 增加 Windows 7 GUID `{35138b9a-5d96-4fbd-8e2d-a2440225f93a}`。

未实施的原因：Windows 7 已于 2020 年结束支持；`WM_POWERBROADCAST` 的 `PBT_APMRESUMEAUTOMATIC` 语义在 Windows 7 与 Windows 10 存在差异，现代待机相关行为也不完整；且开发环境为 Windows 11，无法实测验证回退路径。

### 9.3 UI 绘制架构

界面为单窗口、纯 GDI+ 自绘，不依赖 WinUI / WPF / Qt：

- 背景、卡片、开关、单选行全部在 `WM_PAINT` 与 `WM_DRAWITEM` 中绘制；
- 全量 DIP 坐标，`WM_DPICHANGED` 时重建字体并重排；
- 使用双缓冲（内存 DC + `BitBlt`）避免闪烁；
- 单选按钮为 `BS_OWNERDRAW` 子窗口，鼠标消息直接进入子窗口，因此 hover 需要 `SetWindowSubclass` 子类化处理 `WM_MOUSEMOVE` / `WM_MOUSELEAVE`，而非依赖主窗口消息。

视觉规范（Material 风格）：纯色底 `#F8F9FA`、卡片白底 + 1px `#DADCE0` 描边 + 8px 圆角、强调色 `#1A73E8`、全 Regular 字重，层级由字号（24/16/14/13/12）与颜色区分。GDI+ 仅提供 Regular 与 Bold 两档字重，无法实现 Material 的 500 字重。

### 9.4 验证 hover 的注意事项

用 `SendMessage` 合成 `WM_MOUSEMOVE` 无法验证 hover：`TrackMouseEvent` 会检测真实光标位置，不在窗口内时立即投递 `WM_MOUSELEAVE` 清空状态。必须使用 `SetCursorPos` 移动真实光标，并通过读取屏幕像素或 `GetCursorInfo` 的 `hCursor` 形状判定结果。

## 10. 开机自启

### 10.1 实现方式

程序在 `HKCU\Software\Microsoft\Windows\CurrentVersion\Run` 下写入名为 `Keep Awake` 的 `REG_SZ` 值：

```text
"C:\Program Files\Keep Awake\KeepAwake.exe"
```

- 只影响当前 Windows 用户，无需管理员权限，与程序 `asInvoker` 的权限模型一致；
- 路径必须加双引号，避免含空格的安装目录被命令行解析成多个参数；
- 微软文档规定该值是不超过 260 个字符的命令行，超长时程序提示失败而不写入；
- 勾选时写入当前 exe 的绝对路径；取消勾选时删除该值。

程序启动时读取该值并与当前 exe 路径比较（大小写无关）：

- 值不存在：复选框未勾选；
- 值与当前路径一致：勾选；
- 值指向其他路径（便携版被移动或旧安装）：显示未勾选，重新勾选即可把路径更新为当前位置。

### 10.2 语义与边界

- “开机自启”实际是**当前用户登录后启动**，不是登录界面出现前启动；后者需要服务或计划任务，与本程序“无后台服务”的定位冲突。
- 程序每次启动都会开启默认保活方式，开机自启也会立即开启保活；关闭窗口仍然停止保活。
- Windows 可能延迟执行 Run 项，不保证启动时间点。
- 任务管理器「启动应用」可以禁用该条目，状态记录在未公开的 `StartupApproved\Run` 二进制值中；本程序只读取 Run 键，复选框表示“已注册”，不表示“实际未被系统禁用”。
- 安装包卸载时仅在该值指向本次安装目录时删除，避免误删便携版或其他安装位置的自启项；多用户机器上其他用户的自启项需要各自取消。

### 10.3 验证

勾选后重新登录，确认程序自动启动；或直接查询注册表：

```powershell
Get-ItemProperty "HKCU:\Software\Microsoft\Windows\CurrentVersion\Run" -Name "Keep Awake"
```

取消勾选后该值应消失。便携版移动 exe 后重新启动程序，复选框应显示未勾选，重新勾选后值应指向新路径。

## 11. 参考资料

- [SetThreadExecutionState](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-setthreadexecutionstate)
- [Run and RunOnce Registry Keys](https://learn.microsoft.com/windows/win32/setupapi/run-and-runonce-registry-keys)
- [PowerCreateRequest](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-powercreaterequest)
- [PowerSetRequest](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-powersetrequest)
- [PowerClearRequest](https://learn.microsoft.com/windows/win32/api/winbase/nf-winbase-powerclearrequest)
- [POWER_REQUEST_TYPE](https://github.com/MicrosoftDocs/windows-driver-docs-ddi/blob/staging/wdk-ddi-src/content/ntpoapi/ne-ntpoapi-_power_request_type.md)
- [SendInput](https://learn.microsoft.com/windows/win32/api/winuser/nf-winuser-sendinput)
- [WM_POWERBROADCAST](https://learn.microsoft.com/windows/win32/power/wm-powerbroadcast)
- [Task Scheduler idle conditions](https://learn.microsoft.com/windows/win32/taskschd/task-idle-conditions)
- [powercfg command-line options](https://learn.microsoft.com/windows-hardware/design/device-experiences/powercfg-command-line-options)
- [PowerToys Awake](https://github.com/microsoft/PowerToys/blob/main/src/modules/awake/README.md)
- [Caffeine for Windows](https://zhornsoftware.co.uk/caffeine/)
