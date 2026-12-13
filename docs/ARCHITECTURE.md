# 雀理破局（Mahjong Tactics）架构与扩展设计文档

## 1. 分层与单向依赖边界

项目通过 CMake 静态库在编译期强制隔离模块依赖，杜绝循环引用，并将操作系统相关代码限制在极薄的宿主/系统桥接层中：

```text
mahjong_tactics (src/ui: 跨平台 Dear ImGui 视图层 + 可插拔平台后端)
        │
        ▼
     mt_app (src/app: AppConfig + AppController)
    ╱   │   ╲
   ▼    ▼    ▼
mt_coach mt_sync  (分别负责三层知识库/双轨点评、SRS牌组/远端同步契约)
    ╲   │   ╱
     ▼  ▼  ▼
     mt_core (src/core: 零UI、零网络、零OS依赖的纯 C++20 麻将领域核心)
```

### 跨平台架构边界

- **100% 平台无关层**：`mt_core`、`mt_sync`、`mt_coach`（知识库、验算器、离线教练、Prompt 构造）、`mt_app`（配置、控制器、语义版本解析、GitHub Release 元数据解析与 `userdata/` 更新前备份）以及全部 Dear ImGui 业务视图（`app_frame.hpp`、`lobby_view`、`table_view`、`coach_drawer`、`memory_dojo_view`、`settings_overlay`、`tools_views`、`tile_renderer`、`theme`）。
- **可替换平台桥接点（仅 5 处极薄适配）**：
  1. `src/ui/main.cpp`：Windows 窗口创建与 `imgui_impl_win32` + `imgui_impl_dx11` 后端；
  2. `src/ui/main_linux.cpp`：Linux（Ubuntu/Debian GNOME）`imgui_impl_sdl2` + `imgui_impl_opengl3` 窗口与 HiDPI 后端；
  3. `src/ui/file_dialog.cpp`：原生文件夹选择弹窗封装（内置 Windows `IFileOpenDialog`、macOS `osascript`、Linux `zenity` 实现）；
  4. `src/coach/ai_coach.cpp`：流式 HTTP SSE 客户端传输层（Windows 使用系统原生 WinHTTP）；
  5. `src/app/updater_platform.cpp`：GitHub Releases 更新下载、SHA-256 校验与脱离重启替换（Windows 使用 WinHTTP + CNG `bcrypt` + PowerShell；Linux 使用 `curl` + `sha256sum` + `tar` + POSIX `/bin/sh`），更新流程仅白名单覆盖程序与内置 `data/`，严格保留 `userdata/` 全部配置与进度。

## 2. 规则热切换扩展指南（`IRuleset`）

`src/core/ruleset.hpp` 定义了统一策略接口 `IRuleset` 与全局 `RulesetRegistry`：
- 当前默认注册两套可实时切换的规则：
  - `SichuanRuleset`（`id = "sichuan"`）：108 张万/筒/条、定缺强约束、换三张评估（`evaluate_swap_three`）、碰杠抉择评估（`evaluate_meld_decision`）、独立川麻番型与期望打点模块（`sichuan_scoring`）、手切/摸切牌河节拍分析、残局查大叫/退税/海底最后 4 张权重、龙七对（4 张同牌算 2 对），内置 8 项专项。
  - `GeneralRuleset`（`id = "general"`）：108 张三门全用无定缺，支持标准平胡、标准七对（4 张不作 2 对）、对对胡、清一色与通用防守/碰杠抉择，内置 5 项通用专项。
- `IRuleset` 提供 `short_name()`、`supported_drills()` 与规则专属评估默认实现，并通过 `RulesetRegistry::catalog()` 向大厅左上角麻种切换浮层暴露已就绪规则与预留槽位（国标、广东麻将），遵循开闭原则（OCP）。
- **新增国标 / 广东等新麻种只需 3 步**：
  1. 新建 `src/core/<variant>_ruleset.{hpp,cpp}` 继承 `IRuleset`，配置 `TileSpace`（如开启 `allow_honors = true`）、`requires_void_suit()`、`allow_four_as_two_pairs()` 并实现 `analyze_discards()`；
  2. 在 `data/builtin_kb/<ruleset_id>/` 下新增该规则专属的进阶 Markdown 文档（通用 `common/` 自动复用，互不串味）；
  3. 在启动时调用 `RulesetRegistry::instance().register_ruleset(...)`，游戏设置中的规则下拉框自动出现并支持切换。

## 3. 三层区分式知识库与便携路径策略

所有默认目录均相对于当前可执行文件所在目录解析（不写入任何本机绝对路径），保证整包拷贝到其他机器或系统后零配置运行：

- 默认雀理手札目录：`data/personal_kb`
- 默认通用进阶目录：`data/builtin_kb`
- 默认本地用户数据目录：`userdata`

加载优先级（严格只读，绝不修改用户原笔记）：
1. **Tier 1 · `PersonalLive`**：用户在「设置 → 知识库与笔记」中通过 **打开** 按钮选择外部笔记文件夹并启用覆盖时，实时只读加载该目录；
2. **Tier 2 · `PersonalBuiltin`**：当手札目录保持默认 `data/personal_kb` 或外部目录在换机后不存在时，自动使用随程序分发的内置「雀理手札」快照；
3. **Tier 3 · `GeneralBuiltin`**：加载 `data/builtin_kb/common/` 与 `data/builtin_kb/<ruleset_id>/`。

查询仲裁（`KnowledgeBase::query_by_tags`）：
- 「雀理手札」采用无侵入的 `PersonalKbTagMapper` 映射到规范 `RuleTag`；通用进阶知识库采用 Frontmatter `tags` 精确索引。
- 同一 `RuleTag` 同时命中雀理手札与通用进阶时：**雀理手札置顶进入 `primary` 主展示**，通用进阶降级进入 `supplementary` 折叠区（`展开进阶原理补充`）；雀理手札未覆盖的标签由通用进阶直接主展示补位。

## 4. 远端记忆牌组与背诵进度同步契约（`mt_sync`）

所有 `StudyDeck`、`MemoryCard` 与 `ReviewProgress` 均带有全局 `uuid`、`revision`、`updated_at`（Unix 秒）与 `dirty` 标志。

### REST v1 预留端点契约
- `POST /api/v1/sync/delta`
  - 请求体：`SyncDelta` JSON（包含客户端收集的 `dirty` 牌组、卡片与 SM-2 进度列表及 `from_revision`）
  - 响应体：服务端合并后的新 `revision` 及其他设备产生的增量 `SyncDelta`
- `GET /api/v1/personal-kb?since_revision=<rev>`
  - 响应体：`PersonalKbDelta`（允许未来将个人笔记同步到多台桌面端，覆盖内置快照）

### 冲突合并策略（`LocalJsonDeckRepository::apply_remote_delta`）
- 牌组与卡片元信息：采用 LWW（优先取更高 `updated_at` / `revision`）；
- 背诵进度（`ReviewProgress`）：调度参数取最新一次复习记录，累计 `correct_count` 与 `wrong_count` 取 `max` 防止多端离线练习丢统计。
- 一期通过 `HttpSyncClientStub` 保持纯本地安全离线模式（同时提供本地 JSON 导出/导入备份），并以 `InMemoryMockSyncClient` 在单元测试中验证完整推拉链路。
