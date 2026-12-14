# 雀理破局 · Mahjong Tactics

> **牌效精算与博弈进阶**

基于 C++20 + Dear ImGui 的桌面麻将何切与牌理训练应用。当前提供 Windows（Win32 + DirectX 11）与 Linux Ubuntu/Debian GNOME（SDL2 + OpenGL3）原生桌面构建，支持 Windows 触屏与小窗；手机、平板尺寸已通过无头界面测试，尚不提供原生移动安装包。

一期完整支持**四川麻将（血战/川麻）**（含实战何切、听牌速算、定缺、换三张、碰杠抉择、残局查叫）与**通用无缺麻将（108张全三门基础牌效）**实时切换，同时支持 SRS 记忆牌组背诵、自由摆牌复盘与笔记牌例自动验算，并在大厅内置麻种切换入口，通过 `IRuleset` 预留国标/广东麻将扩展槽位。

## 新手入门

从认牌、摸打和胡牌结构学起，跟着一手牌练清缺、听牌和数余张，再做自测。[打开麻将新手入门指南](docs/BEGINNER.md)

从「大厅 → 记忆牌组 → 麻将基础 · 新手入门」进入时默认显示课程理论。读完可点课末的「本课自测」翻闪卡，自测结果仅用于当轮。同一牌组的「计划复习」按记忆计划复习到期闪卡。

## 核心特性

- **精确川麻牌理与打点 EV 引擎（零幻觉）**：支持 108 张万/筒/条、定缺强约束、龙七对（4 张算 2 对）、四家牌河剩余张扣减、二步优质进张（好形率），以及**川麻番型与期望打点 EV 精算**（平胡 / 清一色 / 对对胡 / 七对 / 龙七对 / 金钩钓 / 带幺九 / 根数倍率）。
- **完整实战局势、手切/摸切读牌与残局查叫**：包含巡目/阶段（序/中/尾盘）、四家牌河**手切/摸切（Tedashi/Tsumogiri）**区分与节拍信号（连摸切疑听、摸切转手切、序盘早切核心中张）、三家对手定缺与副露（1~3 巡天缺、清一色/对对胡趋势），并在尾盘自动启用**查大叫、杠牌退税、2 向听弃和与海底最后 4 张防一炮多响**权重。
- **三层区分式知识库（跨机便携、严格只读）**：
  1. `雀理手札内置快照（data/personal_kb）`：开箱即用，自动定位可执行文件同级 `data/personal_kb` 下的核心牌理手札快照，迁移目录或跨平台无需修改任何路径；
  2. `外部手札/笔记目录实时覆盖（可选）`：可在「设置 → 知识库与笔记」中点击 **打开** 按钮选择任意本机 Markdown/Obsidian 笔记文件夹（严格只读，绝不修改原笔记；目录不存在时自动回退内置快照）；
  3. `内置知识库（data/builtin_kb）` 按 `common/` 与规则目录（如 `sichuan/`）加载，包含新手基础与进阶牌理。
- **双轨教练点评**：离线引擎毫秒级秒出结果与分层笔记引用；支持手动点击触发 **AI 深度讲解与多轮追问**（支持 OpenAI 兼容接口如 DeepSeek / OpenAI / 本地 Ollama，锁定离线引擎数值为唯一数学事实）。
- **游戏式沉浸界面与多主题**：作答前保持纯净牌桌。揭晓后，宽屏左右对照，竖屏底部显示复盘；各布局都可用「返回题目」和「查看复盘」切换，保留作答和手牌标记。点击候选可锁定进张和分析详情，鼠标悬停仍可临时预览。支持实时缩放和 7 套主题（默认「青花曜夜」）。
- **记忆牌组与 SRS 背诵**：固定牌型闪卡 + 实战错题一键收藏，内置 SM-2 间隔重复算法与本地 JSON 存储，预留远端服务器增量同步接口 `ISyncClient` 及手动 JSON 导出/导入备份。

- **应用内检查更新与保留数据升级**：支持启动时后台静默检测 [GitHub Releases](https://github.com/YicenLab/mahjong-tactics/releases)（亦可在「设置 → 记忆与同步」手动检查或关闭自动检查），发现新版本后提示并提供一键下载、SHA-256 校验与自动覆盖重启；升级前自动备份并完整保留 `userdata/` 中的设置、题库闯关记录与记忆牌组进度。

## 构建与运行（CMake + Ninja）

在项目根目录下执行：

```bash
# Ubuntu / Debian 需先安装构建依赖：
# sudo apt-get install -y cmake ninja-build libsdl2-dev libgl-dev
cmake -S . -B build -G Ninja
cmake --build build
ctest --test-dir build --output-on-failure
```

启动桌面端（在项目根目录或 `build/` 目录下均可直接运行，资源路径自动相对可执行文件解析）：

```bash
# Windows
./build/mahjong_tactics.exe

# Linux（Ubuntu / Debian GNOME）
./build/mahjong_tactics
```

> 使用 GitHub Release 下载的 Linux 便携包时，可运行解压目录内的 `./install-desktop.sh` 将启动图标注册到 GNOME 应用列表。
> 配置文件默认保存在可执行文件同级的 `userdata/config.json`，可参考 [config.example.json](config.example.json)。

## 快捷键一览

| 场景 | 快捷键 | 功能 |
| --- | --- | --- |
| 牌桌（复盘展开） | `Esc` | 收起复盘，返回题目 |
| 全局 | `Esc` | 呼出/关闭游戏暂停菜单与系统设置 |
| 牌桌（揭晓后） | `Space` | 下一题 |
| 牌桌（揭晓后） | `S` | 一键收藏当前题到错题记忆牌组 |
| 牌桌（揭晓后） | `A` | 手动触发 AI 深度讲解 |
| 定缺专项 | `1` / `2` / `3` | 快速选择缺万 / 缺筒 / 缺条 |
| 换三张专项 | `Enter` | 确认换出已选中的 3 张同花色牌 |
| 碰杠抉择专项 | `1` / `2` / `3` | 快速选择过 / 碰 / 杠 |
| 听牌速算 | `Enter` | 提交已多选的听牌 |
| 新手入门（本课自测） | `Space` | 显示当前闪卡的答案 |
| 记忆背诵道场 | `Space` | 闪卡翻面 |
| 记忆背诵道场（背面） | `1` / `2` / `3` / `4` | SM-2 评分（忘记 / 模糊 / 记住 / 熟练） |

## 文档索引

- [架构与扩展指南 (docs/ARCHITECTURE.md)](docs/ARCHITECTURE.md)
- [界面视觉规范 (docs/DESIGN.md)](docs/DESIGN.md)
- [联机训练二期架构设计 (docs/ONLINE_DESIGN.md)](docs/ONLINE_DESIGN.md)
- [移动端适配与验收状态](docs/MOBILE_ADAPTATION.md#九实施状态与后续验收)
- [参考资料与开源致谢 (docs/REFERENCES.md)](docs/REFERENCES.md)

## iPhone / iPad 原生 IPA 构建与安装（未越狱可用）

- GitHub Actions 会在 `macos-latest` 上构建原生 UIKit + Metal 的未签名包 `mahjong-tactics-ios-unsigned.ipa`。
- 从 GitHub Releases 或 Actions Artifacts 下载后，可用 **SideStore** / **AltStore** / **Sideloadly** 使用个人 Apple ID 签名侧载至 iPhone / iPad（免费 Apple ID 约 7 天续签一次，不丢失进度；付费开发者账号可用 TestFlight）。
- 安装后可通过 iOS「文件」App 访问应用的「雀理破局」目录（内部存储于沙盒 `Documents/userdata/`，可放入私有 `personal_kb` 与 `puzzles`）。

## 参考资料与开源致谢

- 牌理与川麻策略：[PP's Blog《四川麻将学习笔记》](https://pangruitao.com/post/4355)、[sceneun1ty/mahjong-ai](https://github.com/sceneun1ty/mahjong-ai)、[kltm/sichuan-style-mahjong-rules](https://github.com/kltm/sichuan-style-mahjong-rules)、[ineanplay/mahjong-guide](https://github.com/ineanplay/mahjong-guide)
- 规则与算法参考：[huacnlee/mahjong](https://github.com/huacnlee/mahjong)、[lmxdawn/mahjong-hupai](https://github.com/lmxdawn/mahjong-hupai)、[lauyikfung/SichuaMahjongAI](https://github.com/lauyikfung/SichuaMahjongAI)
- 核心开源依赖：[Dear ImGui](https://github.com/ocornut/imgui)、[nlohmann/json](https://github.com/nlohmann/json)

完整说明与对应模块对照见 [docs/REFERENCES.md](docs/REFERENCES.md)。
