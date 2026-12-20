# 雀理破局（Mahjong Tactics）平板与手机多端适配设计文档

本文档记录雀理破局（mahjong-tactics）从 Windows 桌面端向多桌面、平板（Windows 触屏平板、iPad、Android 平板）与手机（iOS、Android、移动端 Web PWA）演进的多端适配技术方案。第一至八节保留了改造起步阶段的架构审计、布局规范与演进路线设计，当前最新落地进展与待验收边界以第九节为准。所有布局规范、跨平台抽象与验证标准均严格遵守项目根目录下 AGENTS.md 定义的编译期单向依赖、零日本麻将术语、全矢量绘制与无障碍可读性约束。

## 一、适配目标与设备分级矩阵

### 1.1 目标设备分级与视口断点

多端适配以逻辑像素宽度、方向以及输入方式为判定依据，不再依赖“操作系统等于桌面端”的隐式假设。UI 布局层统一划分为以下四档视口断点：

| 断点枚举 | 判定条件（逻辑像素） | 典型代表设备 | 牌桌与主界面的核心形态 |
| --- | --- | --- | --- |
| CompactPortrait | 宽 < 600 | 手机竖屏（360x780 至 430x932）、折叠屏外屏 | 单列流式卡片；牌桌手牌 7+7 双排；复盘抽屉改为底部弹窗（Bottom Sheet） |
| CompactLandscape | 高 < 500 且 宽 >= 600 | 手机横屏（844x390、915x412）、矮窗口 | 手牌维持 13+1 单排；压缩对手牌河；复盘从右侧覆盖并可一键收起 |
| MediumTablet | 宽 600 至 1023 且 高 >= 500 | iPad 竖屏（768x1024、820x1180）、Android 平板竖屏、桌面半屏分屏 | 大厅与题库保持 2 列或 3 列网格；牌桌单排 13+1 手牌，复盘采用 46% 高度底部抽屉 |
| ExpandedDesktop | 宽 >= 1024 且 高 >= 500 | Windows 触屏平板横屏、iPad 横屏（1194x834）、桌面端（1280x800、1560x960） | 沿用现有桌面横屏分栏体验；若检测到触控输入则放大热区并默认开启防误触 |

对于 Windows 平板与高分屏移动设备，断点基于去除安全区后的逻辑像素，不受用户字号偏好影响。字体继续乘以系统 DPI 与 `AppConfig::ui_scale`，触控热区按设备 DPI 换算到客户端像素。

### 1.2 输入模式与触控规范

平台层需向 UI 层暴露当前主导输入方式 PointerMode（Mouse 与 Touch），支持二合一设备在接驳键鼠与纯触屏之间动态切换：

1. 最小触控热区：PointerMode::Touch 下，所有可交互胶囊、设置齿轮、返回按钮、候选表格行与牌池选中热区不得小于 44x44 逻辑像素（若视觉图标为 28x28，其 InvisibleButton 碰撞框须外扩并保持居中）。
2. 默认防误触出牌：触摸首次默认开启确认（单击手牌先抬起预览，二次点击打出）；鼠标维持原默认。`confirm_before_discard` 保留为鼠标偏好，`confirm_before_touch_discard` 单独保存触屏偏好，设备切换不覆盖配置。
3. 消除鼠标专属路径：严禁依赖鼠标悬停（IsItemHovered）或鼠标右键（ImGuiMouseButton_Right）作为唯一信息入口或操作入口，所有悬停提示与右键功能均须提供点击锁定、模式切换按钮或长按替代路径。
4. 全键盘快捷键可视化降级：无物理键盘设备上，src/ui/main.cpp 中处理的 1~3、Space、Enter、H、S、A、Escape 等操作必须全部对应到界面内可见且易于单手拇指触达的按钮。

## 二、改造前代码适配度审计

### 2.1 已具备的跨端基础

当前代码库在架构层面已经为多端扩展预留了良好条件：

1. 严格的编译期单向依赖与平台隔离：AGENTS.md 与 CMakeLists.txt 强制将纯 C++20 麻将引擎（mt_core）、仓储与间隔复习（mt_sync）、知识库与算牌教练（mt_coach）及应用状态协调器（mt_app）同 UI 与操作系统隔离。全仓库仅 src/ui/main.cpp、src/ui/file_dialog.cpp 与 src/coach/ai_coach.cpp 三个文件包含 Windows 原生 API 调用，其余视图文件均为纯 Dear ImGui + mt_app 实现。
2. 全矢量绘制体系：src/ui/tile_renderer.cpp 实时矢量绘制全部万筒条麻将牌与标记角标，src/ui/theme.cpp 提供 DrawList 几何图标（draw_icon_gear、draw_icon_back 等）及 7 套语义色彩主题（含「墨蓝夜航」「幕紫烟霞」等浮岛主题），在任意屏幕密度下均可无损缩放且不依赖位图切图。
3. 部分场景已验证窄屏零溢出：src/ui/memory_dojo_view.cpp 已内建 compact 断点逻辑，当宽度不足时自动隐藏左侧牌组导航栏并切换顶部下拉选择器（##dojo_deck_picker）；src/ui/puzzle_bank_view.cpp 已实现 compact_stack = (content_w < 540.0f)、流式折行筛选胶囊与基于 min_card_w 的动态列数网格。tests/test_beginner_course_view.cpp 已将 440x640 @ 1.45x 缩放下 ScrollMax.x == 0.0f 纳入自动化校验。
4. 现有配置项可直接复用：AppConfig 已包含 confirm_before_discard、ui_scale（0.85 至 1.50）及相对可执行目录的便携存储路径设计，与 docs/ONLINE_DESIGN.md 一样均可零核心重写接入移动端。

### 2.2 平台与系统层缺口

除布局外，真正在 Android / iOS / Web 端运行仍存在以下系统级阻塞项：

1. 构建链与图形后端单一：CMakeLists.txt 当前仅声明 WIN32 可执行目标并链接 imgui_dx11（imgui_impl_win32.cpp 与 imgui_impl_dx11.cpp，依赖 d3d11、dxgi、d3dcompiler、dwmapi），缺少 Android（NDK + OpenGL ES 3 或 Vulkan）、iOS（Metal + UIKit）及 Web（Emscripten + WebGL2）构建目标。
2. 中文字体加载依赖桌面路径：src/ui/theme.cpp 中的 load_chinese_fonts 仅探测 Windows（msyh.ttc / Deng.ttf / simhei.ttf）、macOS（PingFang.ttc 等）与 Linux 系统字体目录；若在 Android、iOS 或浏览器沙盒中未命中路径，会回退到仅含 ASCII 的 AddFontDefault() 导致中文全数缺失。
3. AI 教练 HTTP SSE 传输限 Windows：src/coach/ai_coach.cpp 仅在 _WIN32 分支实现 WinHTTP 流式请求，非 Windows 平台尚未接入 libcurl、系统原生网络会话或浏览器 Fetch 流。
4. 原生目录弹窗与外链打开限桌面：src/ui/file_dialog.cpp 在 Windows 依赖 COM IFileOpenDialog 与 ShellExecuteW，非 Windows 分支仅提供 macOS osascript 与 Linux zenity 命令行回退，移动端沙盒无法运行外部进程。
5. 移动端生命周期与系统安全区缺失：尚未接入刘海屏/灵动岛/底部手势条安全区边距（SafeInsets）、输入框聚焦时的软键盘避让与 IME 组合文字事件、App 切后台（Pause/Background）时自动落盘 SRS 与题库进度，以及移动端事件驱动唤醒节电机制。

### 2.3 界面布局与交互层逐视图缺口

对全部 6 个 AppScene 视图及全局弹窗逐一审计后，具体适配缺口如下表所示：

| 模块与文件 | 现网实现限制 | 平板与手机端的具体表现问题 | 改造优先级 |
| --- | --- | --- | --- |
| 牌桌主视图（`src/ui/table_view.cpp`） | 复盘抽屉固定按 `total.x * 0.40f` 夹持在 `420.0f * s` 至 `580.0f * s` 与牌桌左右并排；手牌单张最小宽 40px 且 14 张单行排列（约需 620px）；对家与左右侧三家牌河硬编码坐标与宽度（`side_w >= 190`、`compass_w >= 224`）；牌河摸切信息依赖 `hov` Tooltip | 手机竖屏揭晓后 `table_w` 被压缩到负值或极窄，无法渲染牌桌；14 张单排手牌在 390px 竖屏向右严重裁切；三家牌河与罗盘在窄宽下重叠；触屏无法悬停查看牌河第几巡手切/摸切 | P0（阻塞级） |
| 复盘抽屉（`src/ui/coach_drawer.cpp`） | `##cand_tbl` 固定 5 列（前三列与第五列定宽合计 `272.0f * sc_ui` 另加拉伸列）；进张条预览与打点/防守详注依赖 `ImGui::IsItemHovered()` 更新 `app.hovered_candidate_tile` 与 Tooltip | 竖屏抽屉内部卡片与 5 列表格过挤；触屏端无法稳定触发 hover，导致用户看不到候选切牌的对应进张条和 EV 明细 Tooltip | P0（阻塞级） |
| 自由摆牌与校验工具（src/ui/tools_views.cpp） | 3x9 选牌板单牌固定宽 40px（9 张单行超 400px），且减牌依赖 ImGuiMouseButton_Right；笔记牌例校验 ##audit_tbl 6 列定宽合计超 1000px | 手机竖屏 3x9 选牌板右侧溢出且无右键可减牌；笔记牌例校验宽表在窄屏产生严重横向裁切，单指阅读困难 | P0（触控功能缺失） |
| 首页大厅（src/ui/lobby_view.cpp） | 外层画布无纵向滚动容器；2x2 副卡片双列强约束（card_w 最低 140px）；##drill_picker 内 3~4 列卡片与顶部阶段筛选同行挤占；底栏状态文字与右下角按钮绝对定位 | 手机竖屏或横屏低高度下（高 < 500）底部内容直接裁出屏幕无法滚动；双列副卡片副标题被 PushClipRect 截断；底栏文字与「笔记牌例校验」按钮互相遮挡 | P1（布局严重拥挤） |
| 设置与规则弹窗（src/ui/settings_overlay.cpp） | 左侧分组导航 rail_w >= 210px 占去半屏；主题色 2 列色卡受 form_w 挤压；「知识库与笔记」包含本机目录浏览入口；缩放快捷按钮与输入框未按窄屏折行 | 手机竖屏右侧表单区仅剩 100 余像素，主题文案与输入框被截断；移动沙盒环境暴露无效的本机目录选择按钮 | P1（交互受限） |
| 道场/讲义/题库（memory_dojo_view.cpp、beginner_course_view.cpp、puzzle_bank_view.cpp） | 已有 compact 与 compact_stack 响应式规则，440x640 @ 1.45x 测试通过；但顶栏齿轮热区仅 36x32px，且未预留系统安全区（SafeInsets） | Windows 与移动设备小窗已可用，但手机全面屏顶部状态栏与底部手势条区域容易遮挡返回胶囊或最后一行按钮；小图标误触率偏高 | P2（体验微调） |
| 全局主循环（src/ui/main.cpp） | handle_global_shortcuts 处理 1~3、Space、Enter、H、S、A、Escape 等键位；部分场景仅在提示里标注快捷键 | 手机/纯触屏平板下若按钮未在窄屏折行或隐藏提示，括号内快捷键提示显得冗余且无触控替代 | P2（触控一致性） |

## 三、跨端技术路线对比与推荐策略

在不破坏 AGENTS.md 规定的 mt_core / mt_sync / mt_coach / mt_app 分层架构前提下，有两种清晰的工程落地路线。

### 3.1 路线 A：C++20 + Dear ImGui 响应式升级与 SDL3 跨平台打包

在保留全部既有 Dear ImGui C++ 视图代码的基础上，先补全 UI 层响应式布局与触控交互，再通过 SDL3（或 GLFW）+ OpenGL ES 3 / Metal 替换 Win32 + DirectX 11 渲染壳，直接打包为 Windows、Android APK 与 iOS IPA。

```text
+-------------------------------------------------------------------+
|               单一 UI 代码库 (src/ui/*.cpp + LayoutContext)        |
+---------------------------------+---------------------------------+
|   桌面平台壳 (Win32 + DX11)      |   跨端平台壳 (SDL3 + GLES3/Metal) |
|   Windows 10/11 (含触屏平板)     |   Android NDK / iOS UIKit / macOS |
+---------------------------------+---------------------------------+
|         共享 C++20 引擎层 (mt_app -> mt_coach / mt_sync -> mt_core) |
+-------------------------------------------------------------------+
```

路线 A 的权衡如下：

- 核心优势：全矢量麻将牌面、7 套主题视觉与所有 UI 视图代码复用率接近 100%，Windows 触屏平板只需阶段一即可直接受益，开发周期最短，团队只需维护 C++ 单一技术栈。
- 主要局限：Android 与 iOS 原生中文输入法（IME）候选框弹出、惯性阻尼滚动（Kinetic Scroll）以及应用商店分发审核需自行打磨 SDL 桥接细节；另外包体需随附精选 CJK 字体子集以摆脱系统字体路径差异。

### 3.2 路线 B：C++ 核心编译 WebAssembly / FFI + 现代移动端前端

保持 mt_core、mt_sync 与 mt_coach 离线核心为唯一算法真值，将其编译为 WebAssembly 模块（Emscripten）供离线 Web PWA 使用，或经由轻量 C ABI / FFI 桥接至 Flutter 原生壳；手机与平板界面采用 Web（HTML/CSS/SVG + Responsive Grid）或 Flutter 重构原生手势与 IME。

```text
+----------------------------------+----------------------------------+
|   桌面端 (维持现网)               |   移动端 (Web PWA 或 Flutter)     |
|   Dear ImGui + Win32 + DX11      |   响应式布局 / 惯性滚动 / 系统 IME |
+----------------------------------+-----------------+----------------+
                                                     | JSON / C ABI / WASM
+----------------------------------------------------v----------------+
|         同一套确定性 C++20 引擎 (mt_core + mt_sync + mt_coach)       |
|         (Emscripten WASM / Android .so / iOS .xcframework)          |
+---------------------------------------------------------------------+
```

路线 B 的权衡如下：

- 核心优势：手机端交互、软键盘、横竖屏旋转、Safari/Chrome“添加到主屏幕”免安装离线分发体验达到原生级，并天然适配 docs/ONLINE_DESIGN.md 规划的二期 WebSocket 联机对战模式。
- 主要局限：需要重写与维护第二套移动前端 UI（大厅、牌桌、复盘抽屉、矢量牌面 SVG/Canvas 组件），初期前端研发投入明显高于路线 A。

### 3.3 推荐分阶段演进策略

综合投入产出比与现有代码资产，推荐采用“阶段一全量收益、阶段二按载体分叉”的演进方式：

1. 先执行界面响应式与去悬停化改造（即路线 A 与桌面端小窗共用的响应式布局改造）：改动完全集中在 src/ui/*.cpp 与 tests/，不引入新依赖，完成后即可立即解锁 Windows 触屏平板与桌面任意宽度分屏体验，并为所有端沉淀完整的断点与触控测试矩阵。
2. 再依据实际主力移动载体决定打包路线：若主要服务 iPad、Android 平板及希望快速发布原生安装包，走路线 A 接入 SDL3 平台壳与包内字体；若主要面向微信/手机浏览器免安装使用与未来联机裂变，走路线 B 将 mt_core + mt_coach 编译为 WebAssembly + 离线 PWA。

## 四、响应式布局与触控交互设计规范

### 4.1 统一布局上下文（LayoutContext）

建议在 src/ui/ 新增纯头文件 layout_context.hpp，每帧开头由视口尺寸（Viewport::WorkSize / DisplaySize）、安全区（SafeInsets）与输入设备状态计算出只读布局上下文供全部视图消费，避免各视图重复手写魔法数断点：

```cpp
namespace mt::ui {

enum class ViewportClass : uint8_t {
    CompactPortrait = 0,  // width < 600
    CompactLandscape = 1, // height < 500 && width >= 600
    MediumTablet = 2,     // width in [600, 1023] && height >= 500
    ExpandedDesktop = 3   // width >= 1024 && height >= 500
};

enum class PointerMode : uint8_t {
    Mouse = 0,
    Touch = 1
};

struct SafeInsets {
    float top = 0.0f;
    float bottom = 0.0f;
    float left = 0.0f;
    float right = 0.0f;
};

struct LayoutContext {
    ImVec2 viewport_size{};
    SafeInsets safe{};
    float scale = 1.0f;
    ViewportClass vp_class = ViewportClass::ExpandedDesktop;
    PointerMode pointer = PointerMode::Mouse;

    bool is_compact() const {
        return vp_class == ViewportClass::CompactPortrait ||
               vp_class == ViewportClass::CompactLandscape;
    }
    bool use_bottom_sheet() const {
        return vp_class == ViewportClass::CompactPortrait ||
               vp_class == ViewportClass::MediumTablet;
    }
    bool hand_two_row_mode() const {
        return vp_class == ViewportClass::CompactPortrait;
    }
    float min_tap_target() const {
        return pointer == PointerMode::Touch ? 44.0f : 32.0f;
    }
    ImVec2 safe_origin() const { return ImVec2(safe.left, safe.top); }
    ImVec2 safe_size() const {
        return ImVec2(std::max(1.0f, viewport_size.x - safe.left - safe.right),
                      std::max(1.0f, viewport_size.y - safe.top - safe.bottom));
    }
};

} // namespace mt::ui
```

### 4.2 牌桌主界面（TableView）多形态布局

#### 4.2.1 手机竖屏（CompactPortrait）

手机竖屏下需同时保证 14 张可出牌手牌足够大（防误触）与复盘数据完整可读：

1. 7+7 双排手牌布局：放弃单行硬排，将 13 张暗手牌拆为两行居中显示（第一排前 7 张，第二排余下 6 张右接摸入牌 drawn_slot）。在 390px 宽视口下，单排 7 张配合 4px 间距可使单张牌宽保持在 46 至 50 逻辑像素（高度约 65 至 70 逻辑像素），轻松跨过 44px 单指触控门槛，且牌面字体清晰可辨。
2. 紧凑三家牌河栏与弹窗详览：隐藏桌面端并排的中部大号对家/上家/下家三框，在顶部仅以 3 个横向紧凑状态胶囊（显示各家名字、定缺门与高危告警角标如「清一色」「天缺」）及缩略 1 行牌河呈现；点击任意一家胶囊，在牌桌中央弹出半透明浮层展示完整牌河与逐张巡目（手切/摸切）。
3. 中央巡目罗盘精简条：改为横向 1 行状态带（巡目 + 牌山余张 + 我方定缺进度 + 查叫/海底预警角标），高度压缩至 48 至 56px，把纵向空间让渡给手牌与底部复盘。
4. 复盘底部抽屉（Bottom Sheet）：`has_revealed()` 为真时不再扣减 `table_w`，改为从屏幕底部滑起 Bottom Sheet（`##coach_drawer`），高度预设三档可通过顶部拖拽条（Handle Bar）或“展开/半屏/查看牌面”按钮切换：半屏态（`safe_size.y * 0.58`）允许上下两半屏分别看手牌最优标识与复盘定论；全屏态（`safe_size.y * 0.88`）用于细读多段知识库条文或与 AI 教练连续对话；收起态（仅留裁决标题栏 + 下一关/下一题按钮）用于完整回看牌局局面。

#### 4.2.2 手机横屏（CompactLandscape）与平板形态（MediumTablet / ExpandedDesktop）

1. 手机横屏（CompactLandscape）：可用宽度 660 至 900px 足以容纳 13+1 单排手牌（单张牌宽动态压至 38 至 44px），顶部对家/左右家信息压缩为单行折叠条；复盘时 CoachDrawer 从右侧滑出并覆盖牌桌右侧 52% 宽度（最小 340px），左侧附加一层 44x44 浮标用于一键折叠抽屉或切换查看牌面，避免把剩余牌桌压成畸形窄条。
2. 平板竖屏（MediumTablet）：宽度 600 至 1023px 维持 13+1 单排手牌与较完整的三家牌河卡片（按列自适应缩小 river_cols），揭晓态使用 46% 高度 Bottom Sheet，确保上半部分牌桌（含四家牌河、手牌与进张条预览）与下半部分复盘数据互不挤压。
3. 平板横屏（ExpandedDesktop，>= 1024px）：保留现网左右分栏体验（table_w 与 drawer_w 协同），仅在 PointerMode::Touch 时切换触控热区、底部操作栏按钮自动折行（若 max_total < 按钮总宽）与开启点击锁定的候选进张预览。

#### 4.2.3 专项模式适配（定缺、换三张、听牌速算、碰杠抉择）

1. 定缺（DrillMode::Dingque）：CompactPortrait 下三花色分组允许按花色换行显示（每门单独成排并直接展示张数），底部 3 颗「缺万/缺筒/缺条」按钮采用等宽三列布局（列宽为 safe_size.x 均分减去边距）或按钮过宽时 2+1 换行，高度 >= 48px。
2. 换三张（DrillMode::SwapThree）：沿用同花色组换行规则；底部「已选 X / 3 张」状态文本与「确认换出这 3 张」按钮上下堆叠，确保 360px 宽无裁切。
3. 听牌速算（`DrillMode::TenpaiSpeed`）：3x9 选牌板单牌宽度公式改为 `std::clamp((avail_w - 48.0f) / 9.8f, 32.0f, 46.0f)`，在 390px 宽屏下 9 张单排约 34px 宽 + 3px 间距共 330px，且单牌热区高度 >= 46px 满足纵向触控需求；若极端窄屏（< 340px）则拆为每行 5+4 张呈现；确认按钮全宽吸底。
4. 碰杠抉择（`DrillMode::PengGangDecision`）：上方碰杠来牌提示卡（`pg_target_tile` 所在横幅）改为自动换行并自适应高度；下方合法动作按钮组（碰/直杠/暗杠/过）超出单行可用宽时自动排成 2 列网格。
5. 纯手牌题库卡（sc.pure_hand_mode）：顶部胶囊标签（curated_category、curated_topic_tag、定缺标记）改用与 puzzle_bank_view.cpp 一致的流式折行排版；「4选1聚焦提示」按钮去除仅桌面可见的冗余键盘暗示（Touch 模式下显示「4选1聚焦提示：关/开」），热区 >= 44px。

### 4.3 复盘抽屉（CoachDrawer）与去悬停化交互

为让触屏与桌面端获得完全等价的交互深度，对 src/ui/coach_drawer.cpp 与 AppController 做出以下调整：

1. 引入点击锁定候选牌状态：在 AppController 新增 TileId selected_candidate_tile = kInvalidTile（并在切换题目或重新答题时与 hovered_candidate_tile 一同归零）。table_view.cpp 中用于控制牌面高亮抬起及迷你进张预览条的 preview_tile 优先级定义为：is_valid_tile(hovered_candidate_tile) 优先（桌面悬停即时反馈），否则取 is_valid_tile(selected_candidate_tile)（触控点击锁定），再否则默认取分析最优牌 best_combined_tile。
2. 候选表格去悬停化与窄屏收敛：##cand_tbl 的每一行 Selectable 支持单击选中/取消选中 selected_candidate_tile；一旦某行处于选中态且当前为触控或窄屏模式，直接在表格正下方（或该行下方卡片内）内联渲染该手牌的「有效进张条 + 打点详情（value_detail）+ 防守安全依据（safety_note）」，彻底消除对 BeginTooltip 的唯一依赖。同时在 inner_w < 380px 时按比例收窄固定列宽，并把“打点(EV)”与“安全度”列合并为双行紧凑信息列，确保任意宽度下表格零横向滚动。
3. 底部抽屉专用头部操作区：当 CoachDrawer 运行在 Bottom Sheet 模式时，顶部渲染一条 36px 高拖拽提示条，左侧显示当前牌例结论摘要，右侧提供「下一关 / 下一题」「收藏」与「收起查看手牌」快捷按钮，无需先滑到底部再找操作区。

### 4.4 其他场景的窄屏与触控改造

1. 首页大厅（src/ui/lobby_view.cpp）：外层包裹纵向可滚动区域（仅在内容总高大于可用高度时显示滚动条），确保任意矮屏下内容不截断；当 avail.x < 600px 时，2x2 副卡片网格自动退化为 1 列纵向堆叠（或宽度充裕的高频紧凑 2 列，副标题自动折行而非硬裁剪），##drill_picker 内卡片由 3~4 列切换为 1~2 列并把顶部阶段筛选胶囊与「强制盯防」复选框改为两行流式折行；底栏统计与「笔记牌例校验」入口在窄屏上下排列，与顶部「切换规则」「设置」胶囊共同避开 SafeInsets。
2. 设置弹窗（`src/ui/settings_overlay.cpp`）：当视口宽 < 720px 时，设置弹窗切换为全屏贴边样式，左侧 rail 导航栏收敛为顶部可横向滚动的 4 枚分段标签页（Tabs），把全部宽度还给表单控件；主题选择网格（`##theme_pick_*`）与规则集卡片（`##rs_card_*`）在窄屏下自动转为单列（1 列），缩放快捷按钮（100% / 115% / 130%）按可用宽度自动换行；非桌面沙盒平台隐藏「打开本机笔记目录」按钮与绝对路径输入，改以“内置手札快照 / 远端同步只读包”提示说明。
3. 自由摆牌与笔记校验（`src/ui/tools_views.cpp`）：
   - 自由摆牌页：3x9 选牌板按可用宽度动态计算单牌尺寸（`std::clamp((cw - 40.0f) / 9.8f, 30.0f, 42.0f)`）且外层支持纵向滚动；增加「+ 添牌 / - 删牌」分段开关并允许直接点击上方预览条手牌删除对应 1 张牌，彻底替代对鼠标右键的依赖；底部巡目滑块与「模拟对手 2 巡天缺警戒」勾选框独立成行。
   - 笔记牌例校验页：当视图宽度 < 760px 时，将 6 列宽表（##audit_tbl）自动切换为单列可折叠卡片流，每张卡片紧凑展示「来源标签 · 状态徽章」「手牌与结构名称」「笔记原文 vs 引擎精确验算对比」，完全消除横向滚动条。
4. 记忆道场与题库（src/ui/memory_dojo_view.cpp、src/ui/beginner_course_view.cpp、src/ui/puzzle_bank_view.cpp）：维持既有 compact / compact_stack 响应规则，将顶栏设置与返回胶囊的点击区均扩展至 >= 44x44 逻辑像素，所有子窗口边距叠加 SafeInsets；讲义长文中嵌套的高密度多列表格若超出宽屏 420px 阈值，保留自动包裹宽与列宽比例缩放，保证 ScrollMax.x == 0.0f。

## 五、平台抽象、字库与存储改造方案

### 5.1 平台薄壳抽象接口

为保持 AGENTS.md 第 2.1 节的编译期单向依赖与 mt_ui_tests 无头测试能力，所有新增跨平台能力须收口到 src/platform/ 与既有平台边界文件中，不向视图层泄露 OS 头文件：

| 抽象模块 | 职责说明 | Windows 桌面实现 | Android / iOS / Web 路线 A 实现 |
| --- | --- | --- | --- |
| PlatformHost（替换直接写死的 WinMain） | 窗口与图形上下文创建、DPI 与 SafeInsets 查询、输入类型判断（Mouse/Touch）、系统软键盘拉起/收起、Idle 低功耗事件等待、切后台生命周期回调 | 现网 Win32 + DX11（支持 WM_POINTER 判断触控事件与系统键盘调用） | SDL3（SDL_Window + GLES3/Metal + SDL_GetWindowSafeArea + SDL_StartTextInput + SDL_WaitEventTimeout） |
| IHttpStreamClient（注入 ai_coach.cpp） | AI 深度教练与远端同步的 HTTPS POST/SSE 流式传输与取消令牌支持 | 保持现网 WinHTTP 实现 | libcurl / iOS NSURLSession / Android HttpURLConnection / Emscripten Fetch |
| PlatformBridge（升级 file_dialog.cpp） | 只读资源根目录定位、可写 userdata 根目录定位、系统外链跳转、外接文件夹选择（桌面端保留，移动端返回不可用能力标志） | 现网 exe_dir 解析、ShellExecuteW 与 COM IFileOpenDialog | Android AAssetManager + Context.getFilesDir；iOS NSBundle + Application Support；Web 只读打包数据 + IndexedDB |

针对功耗控制：桌面端已有 active_anim_frames 退避后调用 MsgWaitForMultipleObjects 休眠；移动端需严格保持同一策略，当无触摸滑动、无指数缓动动画（牌抬起、抽屉滑动）且无 AI SSE 流式输出时，主动停止 60fps 重绘并阻塞等待系统事件（SDL_WaitEventTimeout），避免手机发烫与掉电。

### 5.2 中文字库打包与移动端显存上限

建议按平台保留系统字库或启用随包移动预设。

1. 随包字体优先探测：在 data/fonts/ 预留轻量化开源无衬线简体中文字体（如思源黑体 / Noto Sans CJK 子集或高质量免费可商用简繁通用字体 Regular/Bold）。load_chinese_fonts 优先尝试加载相对可执行/资源目录的 data/fonts/ 字体，未找到时再回退到各操作系统系统字体目录，彻底消灭移动端的豆腐块风险。
2. 移动端 GPU 纹理边长约束（4096px 预算）：桌面 DX11 允许 16384px 字图集，但大量中低端手机 OpenGL ES 3 / WebGL 设备的 GL_MAX_TEXTURE_SIZE 为 4096px（老旧或低内存设备甚至只有 2048px/4096px 显存预算）。当前随包预设的字图集限制为 4096px，字图集字号倍率上限 1.45；桌面预设仍可到 2.20x。
   - 收紧运行时 font_scale 上限，按设备最大纹理尺寸动态控制 TexDesiredWidth 不超过 4096（高分屏采用较高视口逻辑缩放或分离图集而非无限放大字号像素）；
   - 将仅在长篇讲义出现的极低频生僻字或 6,763 全量二级汉字从 bold/heading/small 剔除（现网已将二级汉字仅保留在 body 中，可进一步把 AI 流式生僻字集与静态讲义扫码结果分离按需构建）；
   - 继续严格执行 src/ui/main.cpp 中的 upload_fonts_and_free_cpu_ram()，在纹理上传 GPU 后立刻释放原始 TTF/TTC 内存缓冲与 CPU 像素暂存（ClearInputData() 与 ClearTexData()），控制手机端常驻内存。

### 5.3 只读资源与可写存储隔离

AppController 与 AppConfig 已采用 app_root_ 解耦读写路径，在移动端需明确拆分“只读内置资源根目录（asset_root）”与“可写用户数据根目录（writable_userdata_root）”：

1. 内置只读资产（data/personal_kb/、data/builtin_kb/、data/puzzles/、data/fonts/、config.example.json）：在桌面端保留与可执行文件同级相对路径；在 Android 通过首次启动增量校验解包到内部私有只读缓存或直接通过只读文件抽象读取；在 iOS 位于 App Bundle Resource 目录；在 Web 端打入预加载虚拟文件系统或由 Service Worker 离线缓存。严格维持 AGENTS.md“绝不修改 data/personal_kb/”的只读底线。
2. 用户可写数据（config.json、SRS 闪卡进度、题库通关记录、userdata/crash.log）：统一写入系统授权的应用沙盒私有目录（Android filesDir / iOS Application Support / Web IndexedDB 持久化挂载）。
3. 切后台即时持久化：移动操作系统随时可能因内存紧张终止处于后台的进程，因此平台宿主在收到应用退入后台回调（SDL_EVENT_WILL_ENTER_BACKGROUND 或各端生命周期信号）时，必须同步触发 app.save_config() 及牌组/题库进度落盘，不再仅依赖退出主循环时的保存逻辑。

## 六、自动化测试与验收矩阵

### 6.1 无头视口回归矩阵（扩展 mt_ui_tests）

利用现网 mt_ui_tests 与 tests/test_beginner_course_view.cpp 已验证的无头 Dear ImGui 渲染框架，把单点 440x640 扩展为覆盖平板与手机全形态的多视口自动回归矩阵。每次发布前必须对全量 6 个场景（HomeLobby、MatchTable 全部模式含揭晓抽屉、MemoryDojo 讲义与闪卡、PuzzleBank、CustomBuilder、TableAudit）及 Settings/Ruleset 弹窗执行以下 4 项断言：

| 测试用例档位 | 视口（逻辑像素）与缩放 | 模拟输入模式 | 核心自动化断言 |
| --- | --- | --- | --- |
| PhonePortraitStd | 390x844 @ 1.0x | PointerMode::Touch | 手牌进入 7+7 双排且单牌 >= 44px；CoachDrawer 为 Bottom Sheet；全部可滚动区 ScrollMax.x == 0.0f |
| PhonePortraitHighZoom | 440x640 @ 1.45x | PointerMode::Touch | 兼容既有窄屏高缩放断言（`##theory` 与 `##puzzle_grid_scroll` 无横向溢出），且大厅、牌桌、摆牌无部件越界 |
| PhoneLandscape | 844x390 @ 1.0x | PointerMode::Touch | 手牌维持 13+1 单排不越界；Lobby 启用纵向滚动；CoachDrawer 覆盖宽度合法且存在收起按钮 |
| TabletPortrait | 768x1024 @ 1.25x | PointerMode::Touch | 牌桌三家牌河、罗盘与手牌无重叠；设置弹窗与题库（PuzzleBank）为 2 列及以内整洁排布 |
| TabletLandscape | 1194x834 @ 1.25x | PointerMode::Touch | 保持左右分栏但全部按钮热区 >= 44px；点击候选行正确同步 selected_candidate_tile 与预览进张条 |
| DesktopStdRegression | 1280x800 @ 1.0x | PointerMode::Mouse | 验证桌面默认视觉与交互零回归（悬停抬起、右侧滑出抽屉、默认不弹窗防误触） |

同时须在 tests/test_ui_glyphs.cpp 增加一档移动端纹理限制检测用例（验证随包字体加载及特定缩放组合下的字体图集尺寸 <= 4096x4096）。

### 6.2 真机与体验验收清单

除无头断言外，端到端发布前须在对应真机设备上完成人工实测：

1. Windows 触屏平板（阶段一立即可测）：单指点按手牌抬起、二次点击打出正常；无需鼠标即可在 CoachDrawer 中点击切换进张预览、展开全部候选、切换主题与提交 AI 追问。
2. 手机竖屏与横屏真机：系统状态栏/灵动岛与底部手势条不遮挡顶部返回按钮或底部「下一关」「提交听牌」主 CTA；横竖屏连续旋转 5 次无布局撕裂或断言异常。
3. 软键盘与 IME：在「AI 教练继续追问」与「自由摆牌手牌输入」激活系统键盘后，输入框不被软键盘遮盖，且拼音组词确认上屏正常触发发送或解析。
4. 后台切换与断网韧性：答题后直接上滑切出应用或杀进程，重启后通关记录、SRS 卡片间隔与主题选择完整保留；飞行模式下所有离线精算、题库、讲义、闪卡功能 100% 可用，仅 AI 深度讲解提示友好网络报错而不闪退。

## 七、分阶段实施路线与工作量拆解

为平滑落地并随时保持双工具链可编译状态，建议按四个里程碑推进：

| 里程碑 | 阶段目标 | 主要涉及目录或文件 | 核心交付物与门槛 |
| --- | --- | --- | --- |
| M1 | 响应式基础设施与无键鼠交互落地 | src/app/app_controller.{hpp,cpp}、src/ui/layout_context.hpp、src/ui/coach_drawer.cpp、src/ui/tools_views.cpp | 新增 LayoutContext 与 selected_candidate_tile；候选行支持点击预览与展开详情；摆牌支持无右键删牌；桌面端零退化 |
| M2 | 全场景竖屏/窄屏排版改造与自动化覆盖 | src/ui/table_view.cpp、src/ui/lobby_view.cpp、src/ui/settings_overlay.cpp、src/ui/puzzle_bank_view.cpp、src/ui/memory_dojo_view.cpp、tests/test_beginner_course_view.cpp | 实现 7+7 双排手牌、Bottom Sheet 复盘抽屉、大厅折叠、设置分页；mt_ui_tests 6 档视口全绿；Windows 触屏平板可用 |
| M3 | 平台薄壳解耦、字体随包与显存优化 | CMakeLists.txt、src/platform/、src/ui/main.cpp、src/ui/file_dialog.cpp、src/coach/ai_coach.cpp、src/ui/theme.cpp、data/fonts/、tests/test_ui_glyphs.cpp | 拆分 PlatformHost 与 IHttpStreamClient；补齐 data/fonts/ 回退与 4096px 移动端图集检查；保持 MSVC 与 MinGW 双工具链 0 警告 |
| M4 | 移动目标端集成打包与真机验证 | 路线 A（Android NDK / iOS Xcode 工程与 SDL3 后端）或路线 B（WASM 构建脚本与 PWA/Flutter 壳） | 完成真机旋转、安全区、软键盘 IME、后台存盘及离线可用性验收 |

## 八、风险清单与约束红线

1. 字体包体与显存膨胀风险：完整桌面 CJK 字体通常超过 15~20MB，多号字体同时加载容易突破移动端 4096px 图集限制。规避手段：使用按覆盖字符集精简后的开源无衬线简体中文字体子集，确保在覆盖 tests/test_ui_glyphs.cpp 全仓字符的同时压低包体与纹理尺寸。
2. Dear ImGui 移动端触控与系统手势冲突风险：单指拖动底部抽屉或列表滚动时若未区分按压阈值，容易误触发手牌出牌或关卡跳转。规避手段：触控默认启用 `confirm_before_touch_discard`，且所有关卡卡片和手牌严格响应“同一控件范围内完整按下并抬起且位移小于拖拽阈值”的点击事件。
3. 键盘快捷键文案污染移动界面的风险：目前多处按钮文本硬编码 “(Space)”、“(S)”、“(H)”、“(ESC)”。规避手段：在 Compact / Touch 上下文中通过轻量辅助函数裁去键盘热键后缀，保持界面克制干净。
4. 工程红线重申（严格遵守 AGENTS.md）：
   - 编译期依赖单向性不可打破，严禁让 mt_core 或 mt_sync 反向依赖 UI、平台壳或网络头文件；
   - 严禁修改 data/personal_kb/ 只读目录内容；
   - 全部新增文案、文档与测试样例严禁引入任何日本麻将术语；
   - 桌面端 1280x800 及以上标准分辨率下的既有视觉品质、主题质感与空闲休眠功耗特性不得回退；
   - 每次修改 C++ 源码或 CMakeLists.txt 后，均须通过 Windows MSVC Release（/W4 /utf-8）与 Linux/CI GCC/Clang（-Wall -Wextra -Wpedantic）0 警告编译与 ctest 全部用例验证。

## 九、实施状态与后续验收

### 9.1 已落地的跨端界面与平台能力

- 统一响应式界面层：全部共用 Dear ImGui 视图已接入 `LayoutContext` 逻辑断点与 `PointerMode` 输入判定。窄屏牌桌支持 7+7 双排行牌，竖屏平板与手机采用底部抽屉，横屏矮窗采用右侧覆盖或单页切换，桌面维持左右分栏；候选行支持点击锁定预览，牌河支持逐巡查阅。
- 复盘双态与触控防误触：所有复盘布局顶部固定「返回题目」，收起后右上角显示「查看复盘」并完整保留作答、标记、进张提示与阅读位置。触屏默认开启二次点按出牌（`confirm_before_touch_discard`），拖动不误触手牌或关卡卡片；两种 3x9 选牌板在窄屏自动折为 5+4 排布。
- 随包字库与无头回归矩阵：`data/fonts/` 已提供带 SIL OFL 1.1 许可的 Tactics Sans SC 常规与粗体子集。桌面默认优先系统字库，移动预设（`Mobile4096` / `MobileRetina`）优先随包字库并约束图集纹理预算。`mt_ui_tests` 已覆盖六档视口的渲染尺寸、滚动边界、触控点按/拖动与模拟安全区校验。
- Linux 与 iOS 原生宿主及打包：已交付 Linux Ubuntu/Debian GNOME 宿主（`src/ui/main_linux.cpp`，SDL2 + OpenGL3）及 iOS 原生宿主（`src/ui/ios/main_ios.mm`，UIKit + Metal）。iOS 端已接入 `safeAreaInsets` 安全区、`UIKeyInput` 软键盘联动、Apple `NSURLSession` AI 流式请求（`src/coach/ai_http_apple.mm`）、沙盒 `Documents/userdata/` 读写分离（同步开放 `personal_kb/` 与 `puzzles/` 供「文件」App 访问）、退入后台即时落盘与渲染暂停，并通过 `.github/workflows/ios-package.yml` 自动产出 arm64 未签名包 `mahjong-tactics-ios-unsigned.ipa`。

### 9.2 尚未交付的能力与实机验收项

- Android NDK 宿主打包与 WebAssembly / PWA 路线尚未实施；iOS 尚未接入应用商店正式签名与 TestFlight 分发（当前提供未签名 IPA 供个人 Apple ID 侧载）。
- 无头测试与离屏绘制不替代真机验收：仍需在 Windows 触屏平板实测触摸与动态 DPI 切换，并在 iPhone / iPad 真机端到端复核横竖屏旋转、安全区边距、中文拼音 IME 上屏、退后台持久化与离线飞行模式体验。
