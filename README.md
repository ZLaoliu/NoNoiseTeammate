# 不吵队友 (NoNoiseTeammate)

轻量级 Windows 蓝牙音频接收与转发工具：将手机音乐 / 语音 / 视频声音通过蓝牙 A2DP Sink 稳定传输到电脑播放，并**独立调节手机音频音量与静音**，完全不影响电脑系统主音量及其他应用（游戏 / 语音开黑）声音。

## 核心特性

- **单文件便携 · 极低资源占用**：C++17 + Win32 / GDI+ / WinRT / WASAPI 原生编写，无第三方运行时依赖，单文件约 **402 KB**，运行时内存约 **8 MB**（最小化至托盘后自动释放离屏缓冲并压缩工作集）。
- **WASAPI 直采转发引擎（绕过系统原生桥接失效问题）**：
  - 通过 Windows `AudioPlaybackConnection` 激活手机 A2DP Sink 音频链路；
  - 由本程序直接打开手机 `A2DP SNK` 采集端点并经环形缓冲、硬件自适应重采样（`AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM`）与 MMCSS `Pro Audio` 高优先级线程转发至电脑播放设备；
  - 自动临时静音可能重音的系统 `svchost` 桥接会话，退出时自动恢复。
- **独立音量与静音控制**：通过 `ISimpleAudioVolume` 作用于本程序独立音频会话，拖动滑块、滚轮调节（±5%）或一键静音均**只改变手机声音大小**，绝不动电脑系统音量；同时内置实时电平指示条。
- **输出设备热切换**：支持「跟随系统默认输出」或手动指定任意活动播放设备，连接状态下可随时热切换输出端并记忆偏好。
- **现代化无边框高 DPI 界面**：支持 Per-Monitor V2 DPI 自适应、DWM 圆角阴影、单实例唤醒、关闭最小化到系统托盘及右键快捷控制。

## 系统要求

- Windows 10 (版本 2004 / Build 19041 及以上) 或 Windows 11 (x64)
- 电脑配备蓝牙适配器，且已与手机完成蓝牙配对

## 使用方法

1. 在 Windows「蓝牙和其他设备」中将手机与电脑完成蓝牙配对。
2. 运行 `不吵队友.exe`（或构建产物 `NoNoiseTeammate.exe`）。
3. 在顶部选择配对好的手机，在中间选择电脑播放设备（默认跟随系统默认输出）。
4. 点击 **启动接收手机音频** 建立 A2DP 连接。
5. 连接成功后，手机端播放的音频即会通过电脑播放，可使用滑块或鼠标滚轮单独调节手机音量。

## 从源码构建

### 环境依赖

- CMake >= 3.20
- Ninja（或 MinGW Make / Visual Studio MSVC）
- MinGW-w64 GCC（支持 C++17）或 MSVC 2022

### 构建命令（MinGW-w64 + Ninja）

```powershell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
```

构建完成后，独立可执行文件位于：

- `build/dist/NoNoiseTeammate.exe`

## 架构概览

| 模块 | 说明 |
| --- | --- |
| `src/main.cpp` | 程序入口、Per-Monitor V2 DPI 初始化、单实例互斥与唤醒 |
| `src/bt_audio.h` / `.cpp` | `SetupAPI` / `BluetoothAPIs` 设备枚举 + 手写 WinRT ABI 虚表驱动 `AudioPlaybackConnection` |
| `src/audio.h` / `.cpp` | MMDevices 注册表探测 A2DP SNK 端点 + WASAPI Capture/Render 环形缓冲直采转发与 `ISimpleAudioVolume` 独立音量控制 |
| `src/window.h` / `.cpp` | GDI+ 缓存双缓冲自绘界面、系统托盘、注册表记忆偏好、输出设备切换菜单 |
| `res/` | 应用图标与 Win32 资源脚本 |

## License

[MIT License](LICENSE)
