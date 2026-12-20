# 雀理破局（Mahjong Tactics）架构与扩展设计文档

## 一、分层与单向依赖边界

项目通过 CMake 静态库在编译期强制隔离模块依赖，杜绝循环引用，并将操作系统相关代码限制在极薄的宿主与系统桥接层中：

```text
mahjong_tactics (src/ui: 跨平台 Dear ImGui 视图层 + 可插拔平台后端)
        │
        ▼
     mt_app (src/app: AppConfig + AppController + Updater)
    ╱   │   ╲
   ▼    ▼    ▼
mt_coach mt_sync  (分别负责三层知识库/双轨点评、SRS牌组/题库仓储/同步契约)
    ╲   │   ╱
     ▼  ▼  ▼
     mt_core (src/core: 零UI、零网络、零OS依赖的纯 C++20 麻将领域核心)
```

### 1.1 跨平台架构边界

- 平台无关核心层：`mt_core`、`mt_sync`、`mt_coach`（知识库、牌例验算、新手讲义解析、离线教练、Prompt 构造与 AI 教练状态机）、`mt_app`（配置、控制器、语义版本解析、GitHub Release 元数据解析与 `userdata/` 更新前备份）以及全部共用 Dear ImGui 视图与工具文件（`app_frame.hpp`、`layout_context.hpp`、`touch_scroll.cpp`、`lobby_view.cpp`、`puzzle_bank_view.cpp`、`table_*.cpp`、`coach_drawer.cpp`、`memory_dojo_view.cpp`、`beginner_course_*.cpp`、`settings_*.cpp`、`tools_views.cpp`、`tile_renderer.cpp`、`theme*.cpp`）。
- 平台薄桥接层（仅以下 6 类文件接触 OS / 图形 / 网络原生 API）：
  1. `src/ui/main.cpp`：Windows 窗口创建与 `imgui_impl_win32` + `imgui_impl_dx11` 后端；
  2. `src/ui/main_linux.cpp`：Linux（Ubuntu/Debian GNOME）`imgui_impl_sdl2` + `imgui_impl_opengl3` 窗口与 HiDPI 后端；
  3. `src/ui/ios/main_ios.mm`：iOS（iPhone / iPad）UIKit + `imgui_impl_metal` 宿主、安全区、软键盘联动与后台持久化；
  4. `src/ui/file_dialog.cpp`：原生目录选择弹窗与系统外链打开封装（Windows `IFileOpenDialog` / `ShellExecuteW`、macOS `osascript`、Linux `zenity`、iOS `UIApplication`）；
  5. `src/coach/ai_http_win32.cpp`、`src/coach/ai_http_apple.mm`、`src/coach/ai_http_stub.cpp`：按平台隔离的流式 HTTP SSE 客户端传输层（Windows 使用 WinHTTP，Apple 使用 Foundation `NSURLSession`，其余平台回退桩）；
  6. `src/app/updater_platform_common.cpp`、`src/app/updater_win32.cpp`、`src/app/updater_posix.cpp`：GitHub Releases 更新下载、SHA-256 校验与脱离覆盖重启（Windows 使用 WinHTTP + CNG `bcrypt` + PowerShell；Linux 使用 `curl` + `sha256sum` + `tar` + POSIX `/bin/sh`），更新流程仅白名单覆盖程序与内置 `data/`，严格保留 `userdata/` 全部配置、私有手札、题库与进度。

## 二、规则热切换扩展指南（`IRuleset`）

`src/core/ruleset.hpp` 定义了统一策略接口 `IRuleset` 与全局 `RulesetRegistry`：

- 当前默认注册两套可实时切换的规则：
  - `SichuanRuleset`（`id = "sichuan"`）：108 张万/筒/条、定缺强约束、换三张评估（`evaluate_swap_three`）、碰杠抉择评估（`evaluate_meld_decision`）、独立川麻番型与期望打点模块（`sichuan_scoring`）、手切/摸切牌河节拍分析、残局查大叫/退税/海底最后 4 张权重、龙七对（4 张同牌算 2 对），内置 8 项专项。
  - `GeneralRuleset`（`id = "general"`）：108 张三门全用无定缺，支持标准平胡、标准七对（4 张不作 2 对）、对对胡、清一色与通用防守/碰杠抉择，内置 5 项通用专项。
- `IRuleset` 提供 `short_name()`、`supported_drills()` 与规则专属评估默认实现，并通过 `RulesetRegistry::catalog()` 向大厅左上角麻种切换浮层暴露已就绪规则与预留槽位（国标、广东麻将），遵循开闭原则（OCP）。

### 2.1 新增新麻种的三步接入流程

1. 新建 `src/core/<variant>_ruleset.{hpp,cpp}` 继承 `IRuleset`，配置 `TileSpace`（如开启 `allow_honors = true`）、`requires_void_suit()`、`allow_four_as_two_pairs()` 并实现 `analyze_discards()`；
2. 在 `data/builtin_kb/<ruleset_id>/` 下新增该规则专属的进阶 Markdown 文档（通用 `common/` 自动复用，互不串味）；
3. 在启动时调用 `RulesetRegistry::instance().register_ruleset(...)`，游戏设置与大厅规则切换浮层即自动出现并支持切换。

## 三、三层区分式知识库与便携路径策略

所有默认目录均相对于当前可执行文件所在目录解析（不写入任何本机绝对路径），保证整包拷贝到其他机器或系统后零配置运行：

- 默认实时手札目录：`userdata/personal_kb`
- 默认内置手札回退目录：`data/personal_kb`
- 默认私有题库覆盖目录：`userdata/puzzles`（回退内置演示题库 `data/puzzles/chaidada_puzzles.json`）
- 默认通用进阶目录：`data/builtin_kb`
- 默认本地用户数据目录：`userdata`（iOS 端由宿主重定向至沙盒 `Documents/userdata`）

### 3.1 加载优先级与查询仲裁

加载优先级（严格只读，绝不修改用户原笔记）：

1. Tier 1 · `PersonalLive`：当启用实时覆盖且 `personal_live_dir`（默认 `userdata/personal_kb`，亦可在「设置 → 知识库与笔记」中选择外部笔记文件夹）存在顶层 `.md` 文件、且与 `personal_builtin_dir` 非同一目录时，实时只读加载该目录；
2. Tier 2 · `PersonalBuiltin`：当实时覆盖关闭、实时目录为空或跨机后不存在时，自动回退加载 `data/personal_kb`；
3. Tier 3 · `GeneralBuiltin`：加载 `data/builtin_kb/common/` 与 `data/builtin_kb/<ruleset_id>/`。

查询仲裁（`KnowledgeBase::query_by_tags`）：

- 个人手札与内置知识库统一走同一套 `parse_markdown_document` 解析引擎与 `<!-- mt: ... -->` 两级元信息协议（文件级继承 + 节级覆盖）。「雀理手札」显式声明标签时直接绑定，未声明时由 `infer_personal_tags` 按标题与正文关键词自动映射；内置知识库通过节级 `<!-- mt: id=...; 标签=... -->` 精确绑定。
- 同一 `RuleTag` 同时命中雀理手札与通用进阶时，雀理手札置顶进入 `primary` 主展示，通用进阶降级进入 `supplementary` 折叠区（`展开进阶原理补充`）；雀理手札未覆盖的标签由通用进阶直接主展示补位。

### 3.2 统一文档切分、闪卡抽取与增量同步

由 `KnowledgeBase`、`beginner_course` 与 `AppController::seed_flashcards_if_missing` 协作完成：

- 统一单文档层级（`#` / `## 一、` / `### 1.1` / `#### 1.1.1`）：内置知识库默认按 `##` 切分条目（`切分=h2`），个人手札默认按 `###` 切分叶子条目（`切分=h3`），双方均可由文件级 `<!-- mt: 课程=...; 排序=...; 切分=h2|h3 -->` 覆盖，彻底取消 C++ 中的内置课程文件名与排序硬编码。
- 统一三级闪卡抽取管线（内置与个人手札共用）：优先抽取 `- Q:` / `- A:` 显式问答卡（`seed_b_<id>_<local_idx>` / `seed_pq_<hash>`），其次抽取至少 4 列的牌型表格卡（`seed_p_<hash>_<hand_code>` / `seed_bt_<id>_<hand_code>`），无表格时回退为单张摘要口诀卡（`seed_pt_<hash>` / `seed_bs_<id>`）；文档首个 `##` 之前的导言段不生成闪卡。
- 讲义与摘要解耦硬编码标题：经 `strip_heading_numbering` 去编号后识别「核心结论」与「记忆闪卡」，同时支持 `速记：` 行前缀与 `<!-- mt: 闪卡区 -->` 标记注释。
- 重载知识库时按确定性局部 UUID 增量刷新卡片内容并保留已有 SM-2 复习进度（同时自动无损迁移早期全局序号 `seed_b_<id>_<old_seq>` 进度）；已移除的旧种子卡仅在 `repetitions == 0` 时自动清理，已复习卡片严格保留。
- 面向用户的完整编写规范、元信息语法、表头约定、私有题库格式与 `.md` 模板见 [个人手札与闪卡编写指南](PERSONAL_KB_GUIDE.md)。

## 四、远端记忆牌组与背诵进度同步契约（`mt_sync`）

所有 `StudyDeck`、`MemoryCard` 与 `ReviewProgress` 均带有全局 `uuid`、`revision`、`updated_at`（Unix 秒）与 `dirty` 标志。

### 4.1 REST v1 预留端点契约

- `POST /api/v1/sync/delta`
  - 请求体：`SyncDelta` JSON（包含客户端收集的 `dirty` 牌组、卡片与 SM-2 进度列表及 `from_revision`）
  - 响应体：服务端合并后的新 `revision` 及其他设备产生的增量 `SyncDelta`
- `GET /api/v1/personal-kb?since_revision=<rev>`
  - 响应体：`PersonalKbDelta`（允许未来将个人笔记同步到多台设备，覆盖内置快照）

### 4.2 冲突合并策略（`LocalJsonDeckRepository::apply_remote_delta`）

- 牌组与卡片元信息：采用 LWW（优先取更高 `updated_at` / `revision`）；
- 背诵进度（`ReviewProgress`）：调度参数取最新一次复习记录，累计 `correct_count` 与 `wrong_count` 取 `max` 防止多端离线练习丢统计。
- 一期通过 `HttpSyncClientStub` 保持纯本地安全离线模式（同时提供本地 JSON 导出/导入备份），并以 `InMemoryMockSyncClient` 在单元测试中验证完整推拉链路。
