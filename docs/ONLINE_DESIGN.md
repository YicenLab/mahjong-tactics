# 雀理破局（Mahjong Tactics）二期联机训练架构与协议设计（纯设计文档）

> 本文档为二期联机训练功能的架构蓝图。**一期代码不包含任何联机 Stub 或占位界面**，但一期 `mt_core` 的 `TileId`、`Hand`、`TableScenario` 与 `IRuleset` 均保持纯净、确定性与可序列化，确保二期接入零重构。

## 1. 目标联机形态

联机模块（未来独立 CMake Target `mt_online`，位于 `src/online/`）同时支持两种互补玩法：
1. **模式 A · 同题刷题房 / 竞速（QuizRoom）**：房主或服务端下发同一副 `TableScenario`（含相同牌河、巡目与对手缺门），房内玩家在倒计时内各自提交何切/听牌/定缺选择，全员提交或超时后揭晓，对比每位玩家的选择、进张差距与得分榜。
2. **模式 B · 4 人联机牌桌对练 + 复盘（MatchTable）**：真人玩家（不足 4 人由服务端川麻 AI 补位）进行完整血战/川麻对局，客户端同步录制每一步 `TableScenario` 快照为本地牌谱；每局结束后（或开启实时教练房时）直接复用本地 `mt_core + mt_coach` 逐手复盘并可一键收藏恶手进 SRS 错题本。

## 2. 模块抽象与复用边界

```text
                +-------------------------------------+
                |  UI 层 (table_view / coach_drawer)  |
                +------------------+------------------+
                                   | 统一绑定会话视图
                +------------------v------------------+
                |        ITrainingSession             |
                +----+-------------+-------------+----+
                     |             |             |
           +---------v---+   +-----v------+   +--v--------------+
           | LocalSession|   | QuizRoom   |   | MatchTable      |
           | (一期已有)   |   | Session    |   | Session         |
           +-------------+   +-----+------+   +--+--------------+
                                   |             |
                                   +------+------+
                                          |
                              +-----------v-----------+
                              |   IOnlineTransport    |
                              | (WebSocket + 心跳重连) |
                              +-----------------------+
```

- **`IOnlineTransport`**：抽象 WebSocket 长连接、心跳保活（15s Ping/Pong）、指数退避断线重连以及基于 `seq` 序号的断线补帧与幂等提交。
- **完全复用的现有组件**：
  - `mt_core`（规则、向听、进张、局势盯防）：服务端与客户端共享同一套确定性算法；
  - `mt_coach`（三层知识库、离线秒出点评、AI 流式教练）：联机揭晓或赛后复盘直接调用；
  - `src/ui/table_view` & `tile_renderer`：直接消费标准 `TableScenario` 渲染，仅需在牌桌边缘增加房内玩家头像/准备状态/倒计时条。

## 3. 核心通信协议（JSON over WebSocket）

所有消息统一封装为信封格式：
```json
{
  "type": "quiz.submit",
  "room_id": "rm_8391",
  "seq": 42,
  "timestamp": 1796612400,
  "payload": {}
}
```

### 3.1 模式 A：同题刷题房协议
- **建房/入房**：`room.create` / `room.join` → 服务端返回 `room.state`（成员列表、规则 ID、专项/随机设定、题目轮数）。
- **下发题目 (`scenario.broadcast`)**：服务端广播完整 `TableScenario` JSON（手牌、定缺、巡目、三家牌河与副露、答题倒计时秒数）。
- **提交作答 (`quiz.submit`)**：客户端提交 `discard_tile`（或 `wait_tiles` / `void_suit`）及用时毫秒数；服务端校验幂等并推送 `quiz.progress`（显示谁已提交，不提前泄露答案）。
- **统一揭晓 (`quiz.reveal`)**：倒计时结束或全员提交后，服务端广播全员选择与排名得分；客户端同时用本地 `OfflineCoach` 渲染完整双维度对照与雀理手札依据。

### 3.2 模式 B：4 人联机牌桌对练协议
- **权威事件流 (`game.event`)**：服务端维护牌山真值，仅向各座位下发合法可见信息（防透视）：
  - `deal`（发 13 张暗手牌）、`dingque_done`（四家公开定缺）、`draw`（仅对当前摸牌玩家发具体 `TileId`，他家收暗摸事件）、`discard`（公开打牌并推进牌河）、`meld`（碰/杠公开副露）、`hu`（胡牌与番型结算）。
- **本地牌谱与复盘对接**：客户端每次收到自己回合的 `draw` 事件时，即刻将当前 `TableScenario` 与自己随后发出的 `discard` 压入 `std::vector<RecordedDecision>`；本局结束后，一键切入复盘视图，逐手调用 `OfflineCoach::review_discard()` 标出“恶手/瑕疵手”并支持一键加入 `deck_user_mistakes`。

## 4. 二期落地对一期代码的最小改动清单

1. 在 `src/core/situation.{hpp,cpp}` 上补充 `TableScenario` 的 `to_json / from_json` 序列化函数（无结构变更）；
2. 新增 `src/online/` 静态库并链接到 `mt_app`；
3. 在 `lobby_view` 新增“联机训练”入口卡片，在 `settings_overlay` 新增联机服务器地址配置项；
4. 其余算牌、知识库、SRS 与牌桌渲染代码**零重写**。
