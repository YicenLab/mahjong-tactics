---
description: Project engineering rules, architecture boundaries, domain invariants, UI craft floor, documentation standard, commit convention, and build and verification workflow for mahjong-tactics.
---

# AGENTS.md — Mahjong Tactics（雀理破局）工程协作规范

本仓库为 雀理破局（mahjong-tactics），基于 C++20 + Dear ImGui 构建的中国麻将拆搭、牌效精算与博弈进阶桌面应用。所有在本仓库中工作的 AI Code Agent（Antigravity CLI、Codex、Claude Code、Cursor、Pi 等）须严格遵循本规范，确保架构边界、视觉品质、文档风格、提交规范与构建验证口径一致。

## 一、仓库目录与模块职责

```text
mahjong-tactics/
├─ CMakeLists.txt           # C++20 构建配置、严格编译告警与 POST_BUILD 资源拷贝
├─ config.example.json      # 默认便携配置模板
├─ data/
│  ├─ fonts/                # 随包开源中文字体子集（TacticsSansSC-Regular/Bold.otf）
│  ├─ personal_kb/          # 内置个人手札只读回退目录（严格只读）
│  ├─ builtin_kb/           # 内置入门与进阶讲义文档（common/、sichuan/）
│  └─ puzzles/              # 内置公开演示题库 JSON（chaidada_puzzles.json）
├─ docs/                    # ARCHITECTURE.md、DESIGN.md、PERSONAL_KB_GUIDE.md、BEGINNER.md、MOBILE_ADAPTATION.md、ONLINE_DESIGN.md、REFERENCES.md
├─ ios/                     # iOS App 图标与 Info.plist.in 模板
├─ src/
│  ├─ core/                 # [mt_core] 纯 C++20 麻将领域核心（零 UI / OS / 网络依赖）
│  ├─ sync/                 # [mt_sync] 记忆牌组与题库仓储、SM-2 SRS、远端同步契约
│  ├─ coach/                # [mt_coach] 三层知识库加载、牌例验算、OfflineCoach、AiCoach
│  ├─ app/                  # [mt_app] AppConfig 与 AppController 状态协调层
│  └─ ui/                   # [mahjong_tactics] Dear ImGui 视图、主题与全矢量牌面绘制
└─ tests/                   # [mt_tests -> mt_unit_tests] + [mt_ui_tests -> mt_ui_glyph_tests]
```

## 二、严格单向依赖与平台隔离

### 2.1 编译期单向依赖 DAG

CMake 强制隔离静态库依赖，禁止任何反向或循环引用：

1. mt_core（src/core/）：零 UI、零网络、零操作系统依赖。
2. mt_sync（src/sync/）：仅链接 mt_core 与 nlohmann_json；严禁包含 src/coach/ 或 src/ui/ 头文件（例如 PuzzleRepository 通过整型分档码记录评判等级，不反向耦合 OfflineCoach）。
3. mt_coach（src/coach/）：仅链接 mt_core 与 nlohmann_json；HTTP SSE 传输按平台隔离为 ai_http_win32.cpp（winhttp）、ai_http_apple.mm（Foundation NSURLSession）与 ai_http_stub.cpp。
4. mt_app（src/app/）：协调 mt_core、mt_sync 与 mt_coach，并承载 GitHub Releases 跨平台检查更新与保留数据自动替换模块（Windows 额外链接 winhttp 与 bcrypt，Linux 仅使用标准 POSIX 线程调用 curl / sha256sum / tar）。
5. mahjong_tactics（src/ui/）：Windows 链接 mt_app 与 imgui_dx11，iOS 链接 mt_app 与 imgui_metal，Linux（Ubuntu/Debian GNOME）链接 mt_app 与 imgui_sdl2_gl3。

### 2.2 平台代码隔离边界

Win32 / DirectX 11 / SDL2 / OpenGL3 / UIKit / Metal / 系统弹窗 / HTTP 传输 / 进程替换代码仅允许存在于以下薄适配文件中：

- src/ui/main.cpp：Windows 窗口循环与 Win32 + DX11 后端初始化。
- src/ui/main_linux.cpp：Linux（Ubuntu/Debian GNOME）SDL2 + OpenGL3 窗口循环与 HiDPI 后端初始化。
- src/ui/ios/main_ios.mm：iOS（iPhone / iPad）UIKit + Metal 窗口循环、安全区、软键盘与后台落盘适配。
- src/ui/file_dialog.cpp：原生目录选择与外链打开封装（Windows IFileOpenDialog / ShellExecuteW、macOS osascript、Linux zenity、iOS UIApplication）。
- src/coach/ai_http_win32.cpp、src/coach/ai_http_apple.mm、src/coach/ai_http_stub.cpp：各平台 HTTP SSE 流式客户端传输（由 ai_coach.cpp 通过内部接口调用）。
- src/app/updater_platform_common.cpp：跨平台更新目录可写性与 HTTPS URL 安全校验公共逻辑。
- src/app/updater_win32.cpp：Windows 平台 WinHTTP 下载、BCrypt SHA-256 校验与 PowerShell 脱离覆盖重启适配。
- src/app/updater_posix.cpp：Linux（及非 Windows 回退桩）更新下载、SHA-256 校验与脱离子进程覆盖重启适配。

其余全部 UI 文件（app_frame.hpp、layout_context.hpp、ui_state.hpp、ui_widgets.hpp、touch_scroll.cpp、lobby_view.cpp、puzzle_bank_view.cpp、table_view.cpp、table_layout.cpp、table_situation.cpp、table_drills.cpp、coach_drawer.cpp、memory_dojo_view.cpp、beginner_course_view.cpp、beginner_course_blocks.cpp、settings_overlay.cpp、settings_tabs.cpp、tools_views.cpp、tile_renderer.cpp、theme.cpp、theme_fonts.cpp、theme_icons.cpp）必须保持纯 Dear ImGui + mt_app，以便无缝链接进无头测试目标 mt_ui_tests。新增被测试覆盖的 UI 源文件时，须同步加入 CMakeLists.txt 的 MT_UI_COMMON_SOURCES 列表中，使 mahjong_tactics 与 mt_ui_tests 自动共享。

## 三、领域、规则集与只读数据约束

- 仅限中国麻将术语：严禁在代码、界面文案、知识库文档或题库 JSON 中引入日本麻将术语（如「日麻」「立直」「役牌」等）。
- 离线 C++ 引擎为唯一数学真值：shanten、ukeire、shape_classifier、sichuan_scoring、IRuleset 与 OfflineCoach 定义全部牌理与得分真值；AI 教练仅允许基于已验算结果进行讲解，严禁臆测或篡改数值。
- 规则热插拔（IRuleset）：四川麻将（sichuan）与通用无缺麻将（general）通过 IRuleset / RulesetRegistry 隔离；知识库、闪卡与题库按 common 与具体规则 ID 分仓过滤（仓库内置 data/puzzles/chaidada_puzzles.json 含 5 道公开演示题，其中 common 3 题、general 2 题；完整私有题库通过 userdata/puzzles/ 只读覆盖）。
- 纯手牌题库判分模式：静态拆搭题目须启用 TableScenario::pure_hand_mode = true，使规则分析器在保留牌效、良形转化与番型 EV 的同时，关闭空牌河防守干扰权重。
- 统一知识库数据源规范：data/builtin_kb/ 与个人手札（userdata/personal_kb/、data/personal_kb/）共用 KnowledgeBase::parse_markdown_document 单一解析器、<!-- mt: ... --> 两级元信息协议与三级闪卡抽取管线（显式问答 > 牌型表格 > 摘要回忆），严禁在 data/builtin_kb/ 中重新引入多段 YAML frontmatter，且须遵守第七节标题编号与正文无加粗规范。
- 笔记严格只读与便携路径：绝不修改 data/personal_kb/ 或用户本机外部笔记目录；默认运行配置与存储路径（data/、userdata/）均相对可执行文件目录解析，严禁写入本机绝对路径。

## 四、界面视觉、全矢量绘制与字库规范

开发界面时必须遵守 docs/DESIGN.md 与以下约束：

- 语义色彩令牌：100% 通过 src/ui/theme.hpp 提供的 mt::ui::palette() 读取颜色，禁止在视图文件中硬编码表面、文字或边框色值。
- 多主题体系与命名：所有内置主题采用 4 字雅称（青花曜夜、宣纸茶席、胡桃木阁、青岚浅黛、翡翠雀桌、墨蓝夜航、幕紫烟霞、潜影隐墨）；浮岛主题（floating_island_stage == true）统一通过 draw_stage_backdrop(...) 绘制背景，对圆角矩形顶点着色时必须保留原始 Alpha（v.col & IM_COL32_A_MASK）。
- 全矢量绘制与零 Emoji 豆腐块：界面图标统一使用 ImDrawList 几何绘制（draw_icon_*），麻将牌面由 src/ui/tile_renderer.cpp 全矢量实时绘制，禁止使用 Emoji 字符或外部位图充当常规 UI 图标。
- 零缺字与字图集尺寸上限：src/**/*.{cpp,hpp}、data/**/*.md 与 data/puzzles/*.json 中全部非 ASCII 字符必须被四套 UI 正文字体（body、bold、heading、small）完整覆盖，且 2.20x 缩放下字体图集宽高不得超过 16384px（由 mt_ui_glyph_tests 自动校验）。
- 窄屏高缩放兼容：可滚动面板（如 ##theory、##puzzle_grid_scroll）在 440x640 @ 1.45x 条件下必须保证 ScrollMax.x == 0.0f，无横向滚动与控件裁切。
- 禁止反模式：思考态牌桌禁止堆砌常驻顶部/底部工具栏；禁止嵌套双层边框或卡片侧边彩条装饰；禁止在彩色牌桌表面使用无色相死灰文字；空闲状态禁止 60fps 空转。

## 五、C++20 编码标准与工作区卫生

- 语言与编码：统一使用 C++20（关闭编译器扩展），全部源码与配置使用 UTF-8 无 BOM 编码；核心逻辑置于 namespace mt，界面层置于 namespace mt::ui。
- 代码整洁度：避免重复逻辑，及时提取共享辅助函数；函数保持单一职责与浅层嵌套；优先使用表驱动/映射分发替代冗长条件分支；保持与当前改动无关的既有注释及文档完整。
- 零编译警告：Windows 本地构建在 MSVC（/W4 /utf-8）下须保持 0 编译警告；Linux/CI 在 GCC/Clang（-Wall -Wextra -Wpedantic -finput-charset=UTF-8 -fexec-charset=UTF-8）下亦须保持 0 编译警告。
- 禁止遗留临时脚本：一次性的 Python / PowerShell 生成或排查脚本不得留在 mahjong-tactics 仓库目录内，统一放到仓库外临时工作区。
- Windows PowerShell 5.1 命令规范：使用 ; 并显式检查 $LASTEXITCODE 替代 && / ||；优先使用 PowerShell Cmdlet 而非 POSIX 命令；避免在传入原生工具的内联参数中嵌套双引号。

## 六、构建与验证流程

每次增删 .cpp 文件或修改 CMakeLists.txt 后须重新配置 CMake；Windows 环境下代码终稿完成后仅需在 MSVC Release 下执行完整编译与 ctest 验收（Linux/CI 使用 GCC/Ninja 验证）：

### 6.1 Windows MSVC Release（build-msvc/）

```powershell
cmake -S . -B build-msvc
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build build-msvc --config Release --target mahjong_tactics mt_tests mt_ui_tests -j 4
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
ctest --test-dir build-msvc -C Release --output-on-failure -V
```

### 6.2 Linux GCC（Ubuntu/Debian，可选/CI）

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build --target mahjong_tactics mt_tests mt_ui_tests -j 4
ctest --test-dir build --output-on-failure -V
```

如用户当前正在运行 build-msvc/Release/mahjong_tactics.exe 导致重链接被 Windows 文件锁拦截，应先完成 mt_tests 与 mt_ui_tests 构建及 ctest 校验，并明确提示用户关闭应用后再重链接主程序。仅当最终修改后实测全部通过（0 警告且 mt_unit_tests 与 mt_ui_glyph_tests 全部 PASS）方可报告通过，且只陈述会话中直接读过或运行观察到的文件路径、符号与数字。

## 七、文档规范

- Markdown 文档的标题层级标号统一使用以下格式，各级编号连续且与上一级对应：

```markdown
## 一、一级标题

### 1.1 二级标题

#### 1.1.1 三级标题

##### 四级标题
```

- 一级标题用中文数字加顿号（`一、`、`二、`、`三、`），二级标题用 `1.1`、`1.2`，三级标题用 `1.1.1`、`1.1.2`。
- 四级标题（`#####`）及更深层级不编号。
- 同一文档内编号需连续、不跳号；不编号的标题（如文档标题本身、四级及更深层级）不受此限。
- 正文内容不使用加粗强调，标题和代码块等格式除外。

## 八、提交规范

提交信息使用 Conventional Commits 格式：

```text
<type>: <subject>
```

`subject` 必须使用中文，并以简洁的祈使语气描述本次变更，不以句号结尾；一次提交只处理一个可独立理解的变更主题。必要时可在正文补充背景、影响和验证方式。

常见的 subject 种类以及含义如下：

### 8.1 `feat`: 新功能（feature）

用于提交新功能。

示例：`feat: 增加用户注册功能`

### 8.2 `fix`: 修复 bug

用于提交 bug 修复。

示例：`fix: 修复登录页面崩溃的问题`

### 8.3 `docs`: 文档变更

用于提交仅文档相关的修改。

示例：`docs: 更新README文件`

### 8.4 `style`: 代码风格变动（不影响代码逻辑）

用于提交仅格式化、标点符号、空白等不影响代码运行的变更。

示例：`style: 删除多余的空行`

### 8.5 `refactor`: 代码重构（既不是新增功能也不是修复 bug 的代码更改）

用于提交代码重构。

示例：`refactor: 重构用户验证逻辑`

### 8.6 `perf`: 性能优化

用于提交提升性能的代码修改。

示例：`perf: 优化图片加载速度`

### 8.7 `test`: 添加或修改测试

用于提交测试相关的内容。

示例：`test: 增加用户模块的单元测试`

### 8.8 `chore`: 杂项（构建过程或辅助工具的变动）

用于提交构建过程、辅助工具等相关的内容修改。

示例：`chore: 更新依赖库`

### 8.9 `build`: 构建系统或外部依赖项的变更

用于提交影响构建系统的更改。

示例：`build: 升级webpack到版本5`

### 8.10 `ci`: 持续集成配置的变更

用于提交 CI 配置文件和脚本的修改。

示例：`ci: 修改GitHub Actions配置文件`

### 8.11 `revert`: 回滚

用于提交回滚之前的提交。

示例：`revert: 回滚feat: 增加用户注册功能`
