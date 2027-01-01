# Windows 资源管理器的 CPU 和 GPU 亲和力扩展

[English](README.md) · [Русский](README.ru.md) · [Deutsch](README.de.md) · [Français](README.fr.md) · [Español](README.es.md) · [Italiano](README.it.md) · [Português](README.pt.md) · [Polski](README.pl.md) · [Nederlands](README.nl.md) · [简体中文](README.zh.md) · [日本語](README.ja.md) · [한국어](README.ko.md)

**版本 1.0.0**

DeviceAffinity 是面向单个用户的 Windows Shell 扩展（属性页扩展），为可执行文件和快捷方式的“属性”窗口添加一个**设备亲和力**标签页。对于每个应用程序，可以：

- 选择允许应用程序运行的逻辑 CPU（CPU 亲和力）；
- 设置进程线程数的最大值（线程数限制）；
- 选择用于渲染的首选图形处理器（GPU）。

该扩展还为 `.exe` 文件和快捷方式提供一个可选的**以设备亲和力运行**右键菜单命令。后台代理可以自动将已保存的 CPU 亲和力应用到新进程。

一切均**面向单个用户**生效，无需管理员权限：文件安装在用户配置文件中，注册信息写入 `HKEY_CURRENT_USER\Software\Classes`。

## 截图

![DeviceAffinity 属性页](docs/screenshots/device-affinity-page-en.png)

## 功能与可用性

仅在操作系统和硬件支持该功能时才显示标签页及其各个部分：

| 功能 | 要求 |
|---|---|
| CPU 亲和力（`cpuAffinity`） | Windows 7（6.1）或更高版本**且**逻辑处理器数量超过一个 |
| 线程数限制（`threadLimit`） | 支持 CPU 亲和力、x86/x64 进程架构（不是 ARM/ARM64）**且**安装程序选项 `-ThreadLimit`（别名 `-EnableThreadLimit`）已启用 |
| GPU 首选项（`gpuPreference`） | Windows 10 1803（10.0.17134）或更高版本**且**至少两个硬件 GPU |
| 指定 GPU（`specificGpu`） | `gpuPreference`、Windows 11 22H2（10.0.22621）或更高版本，且允许 `SpecificGPUOptionApplicable` 选项 |

- 如果没有任何可用功能，则根本不会向“属性”中添加标签页。
- 不可用的部分会被隐藏，其余部分会向上移动；页脚只描述可用的设置。
- 硬件 GPU 通过 DXGI（`CreateDXGIFactory1`/`EnumAdapters1`）枚举。Microsoft Basic Render Driver 等软件适配器会被排除。指定 GPU 的选项会按 `VendorId&DeviceId&SubSysId` 去重。
- `SpecificGPUOptionApplicable` 先从 `HKLM\Software\Microsoft\DirectX\GraphicsSettings` 读取为 `REG_DWORD`，再从 `HKCU\Software\Microsoft\DirectX\GraphicsSettings` 读取。如果两个值都不存在，则在满足 22621 版本门槛的前提下，该选项被视为允许。
- 线程数限制部分**默认禁用**。仅在安装程序选项启用时，才会为 `exefile` 和 `lnkfile` 注册 `DeviceAffinityLaunch` 右键菜单动词。启动器也会遵守此已保存的选项，因此在禁用期间，之前保存的线程数限制会被忽略。

## 组件

| 组件 | 用途 |
|---|---|
| `DeviceAffinityShell.dll` | COM Shell 扩展服务器（`IShellExtInit` + `IShellPropSheetExt`），提供设备亲和力标签页 |
| `DeviceAffinityLauncher.exe` | x64 启动器，用于 `.exe`/`.lnk` 目标，应用 CPU 亲和力，并在启用时应用线程数限制（包括基于 Hook 的限制） |
| `DeviceAffinityLauncher32.exe` | 32 位启动器；x64 启动器会将带线程数限制的 x86 目标委托给此可执行文件 |
| `DeviceAffinityHook64.dll`、`DeviceAffinityHook32.dll` | x64/x86 Hook DLL，使用对 `ntdll!NtCreateThreadEx` 的内联 Hook（MinHook） |
| `DeviceAffinityAgent.exe` | x64 后台代理，将已保存的 CPU 亲和力应用到新进程 |
| `DeviceAffinityPagePreview.exe` | 不依赖资源管理器的独立属性页预览程序；`--cpu-demo` 仅在 Debug 中可用 |
| `AffinityProbe.exe`、`AffinityProbe32.exe` | 集成测试辅助工具（仅 Debug） |
| `device_affinity_tests.exe`、`shell_smoke_tests.exe` | 核心单元测试和 Shell 冒烟测试（仅 Debug） |

## 快速开始

构建、安装、卸载和测试说明请参阅 **[BUILDING.md](BUILDING.md)**。
若要构建一个自包含的 x86 安装程序，提供带确认对话框的面向单个用户的安装或卸载功能，请按照其中说明，使用
`scripts\build-standalone.ps1` 构建 `artifacts\DeviceAffinitySetup.exe`。无需管理员权限。

安装后，打开 `.exe` 文件或其快捷方式的“属性”窗口，然后选择**设备亲和力**。该页面使用标准的文件属性页大小（96 DPI 下为 356×447 px；203×238 DLU），因此添加标签页不会增大“属性”窗口。

## 使用

### 设备亲和力标签页

1. **CPU 亲和力**
   - 每个物理处理器封装都显示为独立的区块，带有分组复选框和 `CPU0`、`CPU1`、… 标签。在单封装计算机上，所有逻辑处理器都属于 `CPU0`。
   - 逻辑处理器显示为没有文本标签的复选框磁贴。`CPU<N>`、`P<N>`/`E<N>` 和 `T<M>` 标识符以及实际的 Windows 逻辑处理器编号都可在工具提示中查看。
   - CPU 核心按能效等级分组：性能（P）核心使用暗红色边框，能效（E）核心使用暗绿色边框。没有异构核心时，只显示 P 组。
   - 核心中的 SMT 线程显示为纵向的一对。对于带 SMT 的 P 核心，分组复选框会循环切换所有线程、奇数线程、偶数线程和无线程；对于其他分组，它只是选择或清空整个分组。
   - 单个线程复选框以及处理器/分组复选框支持键盘导航（方向键和空格）。
   - 布局会根据可用宽度自适应，优先使用对称的行。当内容在纵向放不下时，可以使用垂直滚动条和鼠标滚轮。
   - 选择所有处理器表示不限制亲和力。应用页面时会拒绝清空所有处理器；请至少选择一个处理器。
2. **进程线程数限制**（仅在安装时启用）
   - 输入 1 到 4096 之间的值。字段为空或为 `0` 表示不限制。
   - 无效值和大于 4096 的值都会被拒绝，并显示错误消息。
   - 限制仅在通过 `DeviceAffinityLauncher.exe` 启动进程时应用，包括可选的右键菜单命令。
3. **首选图形处理器**
   - 选项包括**默认（由 Windows 决定）**、**节能**、**高性能**，以及在支持的系统上显示的特定适配器名称。
   - 如果已保存的特定适配器已不存在，则选择**默认**。

页脚说明何时应用设置。后台代理运行时，新进程会自动获得 CPU 亲和力，线程数限制仅通过启动器/右键菜单应用。没有后台代理时，必须通过启动器启动应用程序才能应用设置。对于 DirectX 应用程序，Windows 会在应用程序重新启动后应用 GPU 首选项。

设置通过标准的 `PSN_APPLY` 机制，使用**确定**/**应用**保存。

### 右键菜单与启动器

使用 `-ThreadLimit` 安装时，**以设备亲和力运行**命令会启动：

```text
DeviceAffinityLauncher.exe "<target>"
```

启动器：

- 通过 `IShellLinkW`/`IPersistFile` 解析 `.lnk` 目标、参数、工作目录和显示命令；
- 读取目标完整可执行路径的已保存设置；
- 将目标路径之后的附加命令行参数传递给应用程序；
- 立即将 CPU 亲和力应用到挂起的进程；
- 仅在已保存的安装程序选项启用时应用线程数限制。

## 语言

界面使用翻译目录；代码中的源字符串仍为俄语。支持的语言为**英语、俄语、乌克兰语、德语、法语、西班牙语、意大利语、葡萄牙语、波兰语、荷兰语、简体中文、日语和韩语**（`en`、`ru`、`uk`、`de`、`fr`、`es`、`it`、`pt`、`pl`、`nl`、`zh`、`ja`、`ko`）。英语是后备语言。

语言选择顺序：

1. `DEVICE_AFFINITY_LANG`（`en`、`ru-RU`、`de-DE` 等；接受简短代码以及 Windows/BCP-47 文化名称）；
2. Windows 界面语言（`GetUserDefaultUILanguage`）；
3. 如果语言不受支持或缺少翻译，则使用英语。

标签页标题、页面控件、标准属性页按钮、CPU 工具提示、页脚说明、验证消息、预览帮助和右键菜单标题都有本地化翻译。动态路径、文件名、GPU 名称和处理器名称会保留。技术启动器、注册表和 DLL 注入消息使用完整的英语目录作为后备。诊断日志保留原始技术消息，以便 Hook DLL 不依赖目标进程内的 `user32`。

安装程序使用相同的 Win32 LANGID 和 `DEVICE_AFFINITY_LANG` 覆盖，因此会以所选语言注册右键菜单标题。更改 Windows 语言或覆盖后，请重新运行安装程序以更新已注册的标题。`build.ps1` 会以英语输出辅助消息。

## 注册表格式

### 应用程序设置：`HKCU\Software\DeviceAffinity\Applications`

- 值名称：`.exe` 文件的完整路径，如路径规范化后返回的结果。
- 类型：`REG_SZ`。
- 格式：一系列 `key=value;` 令牌，末尾带分号：

```text
v=1;affinity=0:000000000000000F;threads=4;
```

| 令牌 | 含义 |
|---|---|
| `v` | 格式版本；仅支持 `1`。任何其他值都会使该条目无效。 |
| `affinity` | 每个处理器组的 CPU 亲和力，格式为 `group:mask`。组号为十进制，掩码最多包含 16 个十六进制数字（64 位）。多个组用 `;` 分隔（解析时也接受 `,`，例如 `0:00000000000000FF;1:0000000000000003`）。 |
| `threads` | 线程数限制，为 1 到 4096 之间的整数。`0` 或缺少该令牌表示不限制。 |

规则：

- 缺少值，或同时缺少 `affinity` 和 `threads` 令牌，表示默认设置。
- 保存默认设置（选择所有处理器且不限制）会删除该值。
- 不存在的逻辑处理器对应的位会被丢弃；选择每个组中的所有处理器会被视为不限制亲和力。
- `threads=0` 被视为不限制。
- 格式错误的设置或未知的 `v` 版本会被视为默认设置；页面和启动器仍可正常工作。
- 未知令牌会被忽略。

### 安装程序选项：`HKCU\Software\DeviceAffinity\Install`

- `ThreadLimitEnabled`：`REG_DWORD`；`1` 会启用线程数限制部分和右键菜单动词，缺少该值或为 `0` 会禁用它们。
- 不使用 `-ThreadLimit` 安装会写入 `0`，并删除先前安装留下的右键菜单动词。
- 卸载只删除此安装程序选项；应用程序设置和 GPU 首选项会保留。

### GPU 首选项：`HKCU\Software\Microsoft\DirectX\UserGpuPreferences`

这是官方的面向单个用户的 Windows 图形设置键。值名称是 `.exe` 文件的完整路径，类型为 `REG_SZ`。扩展只更改 `GpuPreference` 和 `SpecificAdapter` 令牌，并按原始顺序保留其他令牌（`AutoHDREnable=...`、`SwapEffectUpgradeEnable=...`、`AppStatus=...` 等）。

| 界面选项 | 写入的值 |
|---|---|
| 默认（由 Windows 决定） | 删除 `GpuPreference` 和 `SpecificAdapter`；如果没有其他令牌剩余，则删除整个值 |
| 节能 | `GpuPreference=1;` |
| 高性能 | `GpuPreference=2;` |
| 指定 GPU | `SpecificAdapter=VVVV&DDDD&SSSSSSSS;GpuPreference=1073741824;` |

特定适配器 ID 由 `DXGI_ADAPTER_DESC1` 按 `VendorId:04X&DeviceId:04X&SubSysId:08X` 生成（例如 `1002&164E&00000000`），使用大写。`GpuPreference=1073741824`（`0x40000000`）标记 Windows 11 22H2 及更高版本使用的特定适配器选择。读取时也支持 `GpuPreference=0;`（默认）。

## 设置应用方式

### CPU 亲和力

**后台代理**（`DeviceAffinityAgent.exe`）：

- 通过 `HKCU\...\Run`（或手动）在用户登录时启动；
- 使用 `Local\DeviceAffinityAgent` 互斥量仅允许一个实例；如果 CPU 亲和力不可用，则立即退出；
- 启动时记录现有 PID，并且**从不修改已经运行的进程**；
- 每 80 ms 轮询一次进程（Toolhelp），对于新 PID，以 `PROCESS_SET_INFORMATION | PROCESS_SET_LIMITED_INFORMATION | PROCESS_QUERY_LIMITED_INFORMATION` 打开它们，读取完整映像路径，并在存在已保存的亲和力时应用；
- 当选择位于单个处理器组中且与进程组匹配时，使用 `SetProcessAffinityMask`；否则使用 CPU 集（针对进程使用 `SetProcessDefaultCpuSets`，针对现有线程使用 `SetThreadSelectedCpuSets`，新线程继承进程集）。CPU 集要求 Windows 10 2004 或更高版本；
- 静默跳过无法访问的进程（系统、受保护或已提升的进程）；启用日志时，错误会写入日志。

**启动器**（`DeviceAffinityLauncher.exe`）：

- 在目标代码运行前，立即将 CPU 亲和力应用到挂起的进程（使用 CPU 集时也应用到主线程），因此限制从最初一刻即生效，且不需要后台代理；
- 支持 32 位应用程序，应用亲和力时无需委托。

### 线程数限制

仅在通过启动器启动进程且已保存的安装程序选项启用时，才应用线程数限制。

1. 启动器读取目标设置。如果 `threadLimit` 可用且已设置限制，它将：
   - 检查目标 PE 架构；
   - 将 x64 上的 x86 目标委托给 `DeviceAffinityLauncher32.exe`，并使用相同参数（32 位启动器和 `DeviceAffinityHook32.dll` 必须与它位于同一位置）；
   - 对于 x64 目标（或面向 x86 的 32 位启动器），检查自身旁边是否存在相应的 `DeviceAffinityHook64.dll`/`DeviceAffinityHook32.dll`。
2. 目标以挂起状态创建（`CREATE_SUSPENDED | CREATE_UNICODE_ENVIRONMENT`），并带有自己排序后的环境块，以及 `DEVICE_AFFINITY_THREAD_LIMIT=<N>`。
3. 如果已配置，则将 CPU 亲和力应用到挂起的进程。
4. 启动器为每次启动创建唯一的就绪事件 `Local\DeviceAffinityHookReady_<GUID>`，通过 `DEVICE_AFFINITY_HOOK_READY_EVENT` 将事件名称传给目标进程，并拒绝已存在的事件。随后，启动器使用 `VirtualAllocEx`/`WriteProcessMemory`/`CreateRemoteThread` 注入对 `LoadLibraryW("<hook DLL path>")` 的调用。成功需要线程返回代码非零和就绪事件两者。
5. Hook DLL 在 `DllMain(PROCESS_ATTACH)` 中读取 `DEVICE_AFFINITY_THREAD_LIMIT`，检查限制，安装对 `ntdll!NtCreateThreadEx` 的 MinHook Hook，并且只有在 Hook 成功启用后才发出就绪信号。
6. 如果注入、DLL 加载或 Hook 安装失败，启动器会终止挂起的进程并报告错误——**应用程序不会在未满足所请求限制的情况下运行**。如果 Hook 在 DLL 内部失败，就不会发出就绪信号，启动器会在 1.5 秒后超时。
7. Hook 安装成功后，恢复主线程。

`NtCreateThreadEx` Hook：

- 维护一个原子计数器（`InterlockedCompareExchange`），主线程的初始值为 1；
- 在调用原函数前保留一个槽位；如果 `counter >= limit`，则返回 `STATUS_TOO_MANY_THREADS`（`0xC0000129`；`CreateThread` 报告错误 565）；
- 如果原调用失败，则释放保留的槽位；
- 包装每个新线程的启动例程，并在 `__finally` 中释放计数器保留的槽位，无论是正常返回还是 SEH 展开都如此；
- 调用 `DisableThreadLibraryCalls`，因为不再需要线程退出通知；

UI、设置解析器、启动器和 Hook DLL 都使用相同的 `4096` 最大值。

### GPU 首选项

扩展只写入或删除 `HKCU\Software\Microsoft\DirectX\UserGpuPreferences`。Windows 决定何时应用首选项：在下次启动应用程序时，并且仅对使用 DirectX/DXGI 的应用程序（Windows 图形设置）生效。它可能不影响 OpenGL/Vulkan 或其他 API，也不会立即应用到正在运行的进程。

## 限制与已知行为

- **线程数限制**仅应用于通过 `DeviceAffinityLauncher.exe` 启动的进程（可选的右键菜单或直接命令行）。后台代理不应用线程数限制。
- 只 Hook 目标进程内的 `NtCreateThreadEx`。以下线程不计入：
  - Hook DLL 加载前创建的线程（例如，由较早加载的辅助 DLL 创建的线程）；
  - 由其他进程远程创建的线程（例如外部的 `CreateRemoteThread`），或通过其他机制创建的线程（一些由内核创建的系统和池线程）；
  - 绕过 `ntdll!NtCreateThreadEx` 创建的线程（例如直接系统调用）。
- 在 Hook 安装前挂起进程时，由于主线程未运行，应用程序无法创建新线程。
- **受保护和反作弊应用程序**、在启动器未提升权限时以管理员身份启动的进程，以及阻止 `CreateRemoteThread` 或第三方 DLL 的应用程序都无法获得线程数限制。启动器会报告错误且不启动应用程序。后台代理无法将亲和力应用到它无法访问的进程。
- **ARM64/ARM**：不支持线程数限制，相关部分会被隐藏（Hook DLL 仅为 x86/x64 构建）。CPU 亲和力和 GPU 设置仍可能按照一般规则显示，但不会注入 Hook。
- **代理延迟**：每 80 ms 轮询一次新进程。短生命周期进程可能在应用掩码前退出或运行；后台代理不会限制已存在进程中的新线程（该设置是进程亲和力）。两次快照之间理论上可能发生 PID 复用（后台代理可能将新进程误认为已知 PID 并跳过；实际窗口很小）。
- **多个处理器组**：跨组的 CPU 亲和力使用 CPU 集（软亲和力，Windows 10 2004+）；只有一个组（最多 64 个逻辑处理器）的系统使用硬掩码。
- **GPU**：该设置用于 DirectX/DXGI 应用程序，在重新启动应用程序后生效；可能不适用于其他 API 或正在运行的进程。`SpecificAdapter` 要求 Windows 11 22H2+；在较旧系统上，只保留默认、节能和高性能。
- **Shell 扩展**：只为一个选定的 `.exe` 或指向 `.exe` 的 `.lnk` 显示标签页。对于快捷方式，会在打开“属性”时解析目标；如果目标不可用，则不添加标签页。
- 对于快捷方式，会读取窗口显示模式（`ShowCommand`），但启动器不使用它。
- 设置应用于完整的 `.exe` 路径。重命名或移动文件需要重新设置选项；旧注册表值仍与旧路径关联。
- 安装和注册都是面向单个用户的；其他账户必须单独安装扩展。

## 日志与调试

- `DEVICE_AFFINITY_LOG=<file path>` 在指定文件中启用诊断行（UTF-8）。行标签标识组件：`agent`、`launcher`、`hook` 或 `page`。请在启动进程（代理、启动器、预览程序或资源管理器）的环境中设置该变量。
- `DEVICE_AFFINITY_NO_UI=1` — 在 Debug 中，启动器不显示错误的 `MessageBox`（供测试使用）；此测试变量不会编译到 Release 中。
- 启动器开关：
  - `--wait` — 等待应用程序并返回其退出代码；
  - `--quiet` — 抑制错误窗口和 stderr 输出（仍返回错误代码）；
  - `--help` — 显示帮助。
- `DeviceAffinityPagePreview.exe [path to .exe] [--cpu-demo hybrid|dual|many]` 在独立进程中打开页面。`--cpu-demo` 仅限 Debug，并替换为合成的 CPU 拓扑（一个 P+E 处理器、两个 CPU0/CPU1 处理器或多个核心），用于检查分组、`CPU<N>` 标签和滚动。

## 构建、安装和测试

有关先决条件、Release 和 Debug 构建、安装/卸载参数、注册表注册以及完整测试命令，请参阅 **[BUILDING.md](BUILDING.md)**。

## 项目结构

```text
CMakeLists.txt              x64/x86 构建配置和版本 1.0.0
VERSION                     当前版本（1.0.0）
build.ps1                   构建；测试和探针仅限 Debug
install.ps1                 面向单个用户的安装/移除
scripts/integration-test.ps1 集成测试
scripts/build-standalone.ps1 构建独立 x86 SFX 安装程序
scripts/standalone-*         内嵌开关和原生 PowerShell 启动器
dist/                       就绪的二进制文件（由 build.ps1 创建）
artifacts/                  独立 SFX 输出（DeviceAffinitySetup.exe）
docs/screenshots/           属性页截图
src/
  common/                   错误、控制台、日志、注册表、字符串、环境、类型
  core/                     CPU 拓扑、GPU/DXGI、GPU 首选项、设置、
                            进程亲和力、能力门控
  hook/                     HookMain.cpp — NtCreateThreadEx Hook DLL
  launcher/                 LauncherMain.cpp, LaunchOptions.cpp — 启动器和快捷方式解析
  agent/                    AgentMain.cpp — 后台代理
  shell/                    ShellExt.cpp, ShellDll.cpp, PropertyPage.cpp, CpuView.h/.cpp,
                            shell.rc, shell.def
  preview/                  PreviewMain.cpp — 独立属性页预览宿主
  probe/                    ProbeMain.cpp — 测试探针（仅 Debug）
tests/
  TestMain.cpp              核心单元测试
  ShellSmokeTests.cpp       COM 服务器和属性页冒烟测试
third_party/minhook/        随项目附带的 MinHook（BSD-2-Clause）
third_party/7zip/           x86 7-Zip SFX 宿主和公共领域声明
```

## 第三方组件

- [MinHook](https://github.com/TsudaKageyu/minhook) — 函数 Hook 库，BSD-2-Clause 许可证（请参阅 `third_party/minhook/LICENSE.txt`）。仅用于 Hook DLL。
- [7-Zip / LZMA SDK](https://www.7-zip.org/) — 可选独立安装程序的 x86 `7zSD.sfx` 自解压宿主，由 Igor Pavlov 置于公共领域。DeviceAffinity 的 `asInvoker` 清单和脚本是独立的，请参阅 `third_party/7zip/`。

## 许可证与署名

DeviceAffinity 在**MIT 许可证**下分发；请参阅 [LICENSE](LICENSE)。

项目代码由 **DeepSeek V4.1 Flash 1214** 和 **NemoChonk Nano 95B** 生成。署名和第三方通知请参阅 [NOTICE.md](NOTICE.md)。

