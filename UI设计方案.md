# 不吵队友 · 界面设计方案（UI Redesign v3 · Apple 毛玻璃）

> 由 UI 设计师基于“Apple 风格、高斯模糊玻璃质感、全高清素材”原则重做。已落地到 `src/window.h`、`src/window.cpp`、`src/main.cpp`、`CMakeLists.txt` 与 `res/assets/`。

## 1. 设计目标

- **Apple 风格毛玻璃**：整窗启用 DWM 真实高斯模糊，背景、卡片、按钮均使用半透明玻璃层叠加，呈现 macOS/Apple 控制中心式的 vibrancy 质感。
- **全部图案/图标高清化**：背景使用 AI 生成的 1024×944 网格渐变；设备、音量、扫描、下拉箭头均使用 AI 生成的 256×256 高清 PNG 图标。
- **更干净**：继续移除窗口内所有冗余元素（无内嵌标题、无说明文字、无图标名），只保留「设备」「音量」两个外侧标签和两张玻璃卡片。
- **全圆角**：卡片 18px、主按钮 16px、设备图标芯片 12px、滑轨胶囊形、滑块头圆形。
- **大字加粗**：统一 `Microsoft YaHei UI` 加粗，设备名 22px、按钮 20px、百分比 18px，小窗口清晰。
- **高清 DPI**：保留 Per-Monitor V2 + `Scale()` 缩放，所有尺寸按显示器 DPI 自动放大。

## 2. 设计令牌（Design Tokens）

| 角色 | 色值/不透明度 | 用途 |
|---|---|---|
| 背景图 | AI 生成深紫靛蓝网格渐变，绘制时 70% 不透明 | 叠加在 DWM 高斯模糊之上 |
| 玻璃卡片填充 | 白色 `alpha=35/255` (~14%) | 设备卡 / 音量卡 |
| 玻璃卡片悬停 | 白色 `alpha=55/255` (~22%) | 卡片悬停 |
| 玻璃描边 | 白色 `alpha=70/255` (~27%) | 普通状态 |
| 玻璃描边悬停 | 白色 `alpha=110/255` (~43%) | 悬停状态 |
| 玻璃投影 | 黑色 `alpha=35/255` (~14%)，偏移 2px | 卡片/按钮下方 |
| 主色 | `#7C6EFF` | 滑块已填充、百分比、开始按钮 |
| 危险色 | `#FF453A` | 已连接态「停止监听」按钮 |
| 成功/连接中/错误 | `#34C759` / `#FF9500` / `#FF453A` | 状态文字 |
| 主文字 | 纯白 `#FFFFFF` | 设备名、按钮文字、百分比 |
| 次要文字 | 白色 `alpha=180/255` (~71%) | 外侧标签 |

- **字体**：`Microsoft YaHei UI`，全部加粗。
  - 标签：14px
  - 设备名：22px
  - 按钮：20px
  - 状态：15px
  - 百分比：18px
- **圆角**：卡片 18px，按钮 16px，设备图标芯片 12px，滑轨半径=高度/2，滑块头圆形。
- **间距**：M=20，卡片高 70/78，主按钮高 48，状态高 18。

## 3. 布局（干净纵向堆叠）

```
┌──────────────────────────────┐  ← DWM 高斯模糊 + 深紫网格渐变背景
│ 设备                          │  ← 标签外置（次要白）
│ ┌──────────────────────────┐ │
│ │ [📱]  IQOO 3         ⌄   │ │  ← 玻璃卡片：设备图标芯片 + 名称 + 下拉箭头
│ └──────────────────────────┘ │
│ 音量                          │
│ ┌──────────────────────────┐ │
│ │ [🔊]  ━━━━━━━●━━━━  100% │ │  ← 玻璃卡片：喇叭图标 + 胶囊滑轨 + 圆形滑块 + 百分比
│ └──────────────────────────┘ │
│ ┌──────────────────────────┐ │
│ │        开始监听          │ │  ← 主按钮玻璃卡片（连接中/停止态自适应）
│ └──────────────────────────┘ │
│       正在扫描设备…           │  ← 状态（按类型着色）
└──────────────────────────────┘
```

- 头部标题、图标、分隔线、底部说明、扫描按钮已全部移除。
- 「重新扫描」入口保留在设备下拉菜单底部。
- 所有控件均在父窗口一层绘制，避免子窗口圆角裁剪带来的直角边角问题。

## 4. 交互说明

- **设备卡**：点击弹出设备列表（已选项打勾，底部「重新扫描」）；悬停时玻璃填充、描边、箭头不透明度升高。
- **主按钮（玻璃质感、自适应）**：
  - 未连且已选设备 →「开始监听」（主色紫玻璃）
  - 连接中 →「连接中…」（主色紫，低饱和）
  - 已连接 →「停止监听」（危险红玻璃）
  - 按下时整体下沉 1px、填充变暗。
- **滑块**：拖动实时改变手机音量；轨道为白色低透明玻璃胶囊，左侧为主色填充，圆形白色滑块头带投影。
- **悬停反馈**：通过 `TrackMouseEvent` + `WM_MOUSELEAVE` 实现，仅状态变化时重绘。

## 5. 设备名简化

- 显示规则 `SimplifyDeviceName()`：删除括号及内容、去除尾部 `Bluetooth Audio` / `A2DP` / `SNK` / `LE` / `音频` 等后缀，合并空格。
- 示例：`IQOO 3 (Bluetooth Audio)` → **`IQOO 3`**。
- **不影响音量绑定**：绑定仍使用完整设备名，仅 UI 展示做简化。

## 6. 高清素材方案

| 文件 | 尺寸 | 来源 | 用途 |
|---|---|---|---|
| `res/assets/bg.png` | 1024×944 | AI 生成 + 裁切 | 窗口背景，叠加在 DWM 模糊上 |
| `res/assets/ic_device.png` | 256×256 | AI 生成 + 去水印/透明 | 设备卡手机蓝牙图标 |
| `res/assets/ic_volume.png` | 256×256 | AI 生成 + 去水印/透明 | 音量卡喇叭图标 |
| `res/assets/ic_scan.png` | 256×256 | AI 生成 + 去水印/透明 | 下拉菜单「重新扫描」图标（当前显示为系统菜单，素材备用） |
| `res/assets/ic_chevron.png` | 256×256 | AI 生成 + 去水印/透明 | 设备卡下拉箭头 |
| `res/app.ico` | 16/32/48/64/128/256 | 用户上传高清图标打包 | 标题栏、任务栏、托盘 |

- 图标去水印/透明化：`res/assets/process_assets.py` 用 Pillow 裁掉 AI 水印区并保留 alpha。
- 构建时 `CMakeLists.txt` 通过 `POST_BUILD` 把 `res/assets/` 整个复制到 `dist/assets/`。
- 运行时通过 `Gdiplus::Bitmap::FromFile` 从 exe 同级 `assets/` 目录加载。

## 7. 技术实现要点

### 7.1 GDI+ 与高清绘制

- `main.cpp` 初始化 `GdiplusStartup`，退出时 `GdiplusShutdown`。
- `window.cpp` 全部绘制使用 `Gdiplus::Graphics`，开启：
  - `SmoothingModeAntiAlias`
  - `InterpolationModeHighQualityBicubic`
  - `TextRenderingHintClearTypeGridFit`
  - `CompositingQualityHighQuality`
- 字体使用 `Gdiplus::Font(L"Microsoft YaHei UI", Scale(px), FontStyleBold, UnitPixel)`。
- 图片使用 `ImageAttributes` + `ColorMatrix` 控制整体不透明度。

### 7.2 DWM 真实高斯模糊

```cpp
MARGINS m = {-1, -1, -1, -1};
DwmExtendFrameIntoClientArea(hwnd_, &m);

DWM_BLURBEHIND bb = {};
bb.dwFlags = DWM_BB_ENABLE | DWM_BB_BLURREGION;
bb.fEnable = TRUE;
bb.hRgnBlur = nullptr; // 整个窗口区域模糊
DwmEnableBlurBehindWindow(hwnd_, &bb);
```

- 这是 Apple 毛玻璃质感的关键：桌面/窗口后的内容先被 DWM 高斯模糊，再叠上半透明背景图和玻璃卡片。

### 7.3 单窗口绘制

- 移除所有子窗口（设备卡、按钮、状态不再使用 `WC_BUTTON`/`WC_STATIC`）。
- 所有控件在同一层 `WM_PAINT` 中绘制，避免子窗口直角边角破坏圆角玻璃效果。
- 鼠标点击通过 `PtInRect` 判断区域并执行对应动作。

### 7.4 DPI 缩放

- `SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2)`。
- 创建时按 `GetDpiForSystem()` 缩放窗口、字体、间距、圆角。
- 监听 `WM_DPICHANGED` 自动重算并切换显示器时重绘。

## 8. 验证

- 已用 MinGW + Ninja 干净构建 `NoNoiseTeammate.exe`（约 345KB）+ `app.ico` + `assets/` 高清素材。
- 实际毛玻璃效果、图标清晰度、点击/滑动交互需在本机（有蓝牙硬件）双击 `dist/NoNoiseTeammate.exe` 验证。
