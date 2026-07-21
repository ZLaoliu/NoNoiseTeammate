# Ponytail Audit — 不吵队友 (NoNoiseTeammate)

Repo-wide scan for over-engineering. One-shot: lists findings, applies nothing.
Scope: complexity / dead code only. Bugs, security, perf out of scope.

Ranked biggest cut first. Tags: `delete:` kill it · `stdlib:` platform ships it ·
`native:` OS already does it · `yagni:` one-use abstraction · `shrink:` same logic fewer lines.

---

`delete:` 整个遗留蓝牙设备模型层——`app::BluetoothDevice` 结构体(含 `devicePath/addressU64/connected/a2dpSupported` 字段)、`DeviceList` 类型别名、4 个 `WM_BT_*` 自定义消息(`WM_BT_DEVICE_FOUND/SCAN_DONE/CONN_CHANGED/AUDIO_STATE_CHANGED`)、以及 `AddressToString`/`StringToAddress` 两个函数。全部被 `bt_audio::BtAudioDevice` 取代，grep 确认零引用。 [src/app.h, src/app.cpp] (~40 行)

`delete:` CMake 里 7 个从未被代码引用的链接库：`bthprops`/`bluetoothapis`(无旧版 BT API 调用，bt_audio 走 WinRT+setupapi)、`comdlg32`(无通用对话框)、`winmm`(无波形/定时器)、`avrt`(无 AvSetMmThreadCharacteristics)、`ksuser`(无内核流)、`comctl32`(无 comctl32 控件，仅有可删的 InitCommonControlsEx)。 [CMakeLists.txt]

`delete:` `#pragma comment(lib,"uxtheme.lib")`(window.cpp:9) 与 `#pragma comment(lib,"comctl32.lib")`(window.cpp:8, main.cpp:10)——全仓无任何 uxtheme/comctl32 符号调用。 [src/window.cpp, src/main.cpp]

`delete:` `InitCommonControlsEx` 调用 + `ICC_BAR_CLASSES | ICC_TAB_CLASSES`(main.cpp:79-82)——程序不用工具栏/标签/列表控件，弹出菜单是 User32 的 TrackPopupMenu。删此调用后即可一并移除上面的 comctl32 依赖。 [src/main.cpp]

`delete:` `BtVolumeControl::Rebind()` 与 `BtVolumeControl::ListAllRenderDevices()` 两个死方法(仅调试用，grep 零调用)。 [src/audio.h, src/audio.cpp] (~52 行)

`delete:` `EnableNonClientDpiScaling` 的 GetProcAddress 探测块(window.cpp:757-760)——与 main.cpp 的 `SetProcessDpiAwarenessContext(PER_MONITOR_AWARE_V2)` 重复：PMv2 已自动开启非客户区 DPI 缩放，该旧式逐窗口调用已失效且多余。 [src/window.cpp]

`delete:` `BtAudioConnection::GetState()` + `state_` 成员 + 未使用的 `kAPC_Connecting`/`kAPC_Connected` 常量——`state_` 只写不读(仅 `kAPC_Disconnected`/`kAPC_Opened` 被赋值)，`GetState()` 零调用。 [src/bt_audio.h, src/bt_audio.cpp]

`delete:` `res/app.rc` + `res/resource.h`——CMake 从不编译 .rc(windres 沙箱不可用)，图标/位图均运行时加载，此二文件死存。 [res/]

`delete:` `clr::Danger()` 颜色别名——与 `clr::Error()` 完全重复且零调用(window.cpp 只用 Error)。 [src/window.cpp]

`yagni:` `OnLog()` 对日志串嗅探 "失败" 来翻转 `connecting_`(window.cpp:915-921)——与显式 `WM_USER+201` 超时回调功能重复，靠字符串匹配脆弱。可作安全网保留，但建议并入连接回调。 [src/window.cpp]

`shrink:` `SimplifyDeviceName()` 后缀表 + `OnLog`/`OnConnect` 多处大小写归一小循环可抽一个 `ToLowerInPlace()` 复用，但属核心功能，收益小，仅提示。 [src/window.cpp]

---

`net: -~120 行, -7 个链接依赖, -2 个资源文件, -1 个死结构体。`
`keep:` DWM 毛玻璃 + GDI+ 单窗口自绘、手写 WinRT 虚表、WASAPI 音量绑定、单实例/托盘——均为功能必需或沙箱约束所迫，不在本次裁剪范围。

> 下一步(待你确认)：逐项 `delete:` 落地，重跑 `cmake --build` 验证链接仍干净。审计本身不改任何文件。
