# 雀理破局 · Mahjong Tactics

> 牌效精算与博弈进阶

基于 C++20 + Dear ImGui 的跨平台麻将何切与牌理训练应用。桌面端提供 Windows（Win32 + DirectX 11，支持触屏与小窗）与 Linux Ubuntu/Debian GNOME（SDL2 + OpenGL3）原生构建；移动端提供基于 UIKit + Metal 的 iPhone / iPad 未签名 IPA 构建（可通过个人 Apple ID 侧载安装，Android 与 Web 打包尚在规划中）。

一期完整支持四川麻将（血战/川麻，含实战何切、听牌速算、定缺、换三张、碰杠抉择、残局查叫）与通用无缺麻将（108 张全三门基础牌效）实时切换，同时支持精选拆搭题库、SRS 记忆牌组背诵、自由摆牌复盘与笔记牌例自动验算，并在大厅内置麻种切换入口，通过 `IRuleset` 预留国标与广东麻将扩展槽位。

## 一、新手入门

从认牌、摸打和胡牌结构学起，跟着一手牌练清缺、听牌和数余张，再做自测：[打开麻将新手入门指南](docs/BEGINNER.md)。

从「大厅 → 记忆牌组 → 麻将基础 · 新手入门」进入时默认显示课程理论。读完可点课末的「本课自测」翻闪卡，自测结果仅用于当轮；同一牌组的「计划复习」按 SM-2 记忆计划复习到期闪卡。

## 二、核心特性

- 精确川麻牌理与打点 EV 引擎（零幻觉）：支持 108 张万/筒/条、定缺强约束、龙七对（4 张算 2 对）、四家牌河剩余张扣减、二步优质进张（好形率），以及川麻番型与期望打点 EV 精算（平胡 / 清一色 / 对对胡 / 七对 / 龙七对 / 金钩钓 / 带幺九 / 根数倍率）。
- 完整实战局势、手切/摸切读牌与残局查叫：包含巡目/阶段（序/中/尾盘）、四家牌河手切/摸切区分与节拍信号（连摸切疑听、摸切转手切、序盘早切核心中张）、三家对手定缺与副露（1~3 巡天缺、清一色/对对胡趋势），并在尾盘自动启用查大叫、杠牌退税、2 向听弃和与海底最后 4 张防一炮多响权重。
- 三层区分式知识库与私有题库（跨机便携、严格只读）：
  1. 个人实时手札（默认 `userdata/personal_kb`，可选外部目录）：将个人 Markdown 笔记放入 `userdata/personal_kb/`，或在「设置 → 知识库与笔记」中点击「打开」选择任意本机 Markdown / Obsidian 笔记文件夹（严格只读，绝不修改原笔记），即可自动生成讲义、SRS 闪卡、教练优先引用与牌例验算；
  2. 内置手札回退目录（`data/personal_kb`）：当实时目录未启用、为空或跨机后不存在时自动回退读取（仓库默认仅含占位文件）；
  3. 内置知识库（`data/builtin_kb`）：按 `common/` 与规则目录（如 `sichuan/`）加载，包含新手基础与进阶牌理；
  4. 私有拆搭题库覆盖（默认 `userdata/puzzles`）：放入 `chaidada_puzzles.json` 或指向本地文件夹即可只读覆盖内置 5 道公开演示题，详细编写与格式规范见 [个人手札与闪卡编写指南](docs/PERSONAL_KB_GUIDE.md)。
- 双轨教练点评：离线引擎毫秒级秒出结果与分层笔记引用；支持手动点击触发 AI 深度讲解与多轮追问（兼容 OpenAI 接口如 DeepSeek / OpenAI / 本地 Ollama，锁定离线引擎数值为唯一数学事实）。
- 游戏式沉浸界面与 8 套主题：作答前保持纯净牌桌。揭晓后，宽屏左右对照，竖屏底部抽屉复盘，矮窗支持单页切换；各布局均可用「返回题目」和「查看复盘」切换，保留作答与手牌标记。点击候选可锁定进张与分析详情，鼠标悬停仍可即时预览。支持实时缩放与 8 套内置主题（默认「青花曜夜」，含「墨蓝夜航」「幕紫烟霞」两套浮岛主题及「潜影隐墨」自适应半透明隐身主题）。
- 记忆牌组与 SRS 背诵：固定牌型闪卡 + 实战错题一键收藏，内置 SM-2 间隔重复算法与本地 JSON 存储，预留远端服务器增量同步接口 `ISyncClient` 及手动 JSON 导出/导入备份。
- 应用内检查更新与保留数据升级：支持启动时后台静默检测 [GitHub Releases](https://github.com/YicenLab/mahjong-tactics/releases)（亦可在「设置 → 记忆与同步」手动检查或关闭自动检查），发现新版本后提供一键下载、SHA-256 校验与自动覆盖重启；升级前自动备份并完整保留 `userdata/` 中的设置、私有手札、题库闯关记录与记忆牌组进度。

## 三、构建与运行

### 3.1 桌面端构建（Windows / Linux）

在项目根目录下执行：

```bash
# Ubuntu / Debian 需先安装构建依赖：
# sudo apt-get install -y cmake ninja-build libsdl2-dev libgl-dev
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build --output-on-failure
```

Windows 使用 MSVC 构建时：

```powershell
cmake -S . -B build-msvc
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
cmake --build build-msvc --config Release --target mahjong_tactics mt_tests mt_ui_tests -j 4
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }
ctest --test-dir build-msvc -C Release --output-on-failure
```

启动桌面端（资源路径自动相对可执行文件目录解析）：

```bash
# Windows（Ninja / MSVC）
./build/mahjong_tactics.exe
# 或 ./build-msvc/Release/mahjong_tactics.exe

# Linux（Ubuntu / Debian GNOME）
./build/mahjong_tactics
```

> 使用 GitHub Release 下载的 Linux 便携包时，可运行解压目录内的 `./install-desktop.sh` 将启动图标注册到 GNOME 应用列表。
> 配置文件默认保存在可执行文件同级的 `userdata/config.json`，可参考 [config.example.json](config.example.json)。

### 3.2 iPhone / iPad 原生 IPA 安装（未越狱可用）

- GitHub Actions 会在 `macos-latest` 上构建原生 UIKit + Metal 的未签名包 `mahjong-tactics-ios-unsigned.ipa`。
- 从 GitHub Releases 或 Actions Artifacts 下载后，可用 SideStore、AltStore 或 Sideloadly 使用个人 Apple ID 签名侧载至 iPhone / iPad（免费 Apple ID 约 7 天续签一次，不丢失进度；付费开发者账号可用 TestFlight）。
- 安装后可通过 iOS「文件」App 访问应用的「雀理破局」目录（对应沙盒 `Documents/userdata/`，可在其中的 `personal_kb/` 与 `puzzles/` 放入私有手札与题库）。

## 四、快捷键一览

| 场景 | 快捷键 | 功能 |
| --- | --- | --- |
| 牌桌（复盘展开） | `Esc` | 收起复盘，返回题目 |
| 全局 | `Esc` | 呼出/关闭游戏暂停菜单与系统设置 |
| 潜影隐墨主题 | `F9` | 快速隐藏窗口 |
| 题库闯关（作答前） | `H` | 开启/关闭 4 选 1 聚焦提示 |
| 牌桌（揭晓后） | `Space` | 下一题 |
| 牌桌（揭晓后） | `S` | 一键收藏当前题到错题记忆牌组 |
| 牌桌（揭晓后） | `A` | 手动触发 AI 深度讲解 |
| 定缺专项 | `1` / `2` / `3` | 快速选择缺万 / 缺筒 / 缺条 |
| 换三张专项 | `Enter` | 确认换出已选中的 3 张同花色牌 |
| 碰杠抉择专项 | `1` / `2` / `3` | 快速选择对应顺位的合法动作（过 / 碰 / 杠） |
| 听牌速算 | `Enter` | 提交已多选的听牌 |
| 新手入门（本课自测） | `Space` | 显示当前闪卡答案 |
| 记忆背诵道场 | `Space` | 闪卡翻面 |
| 记忆背诵道场（背面） | `1` / `2` / `3` / `4` | SM-2 评分（忘记 / 模糊 / 记住 / 熟练） |

## 五、文档索引

### 5.1 使用指南

- [麻将新手入门 (docs/BEGINNER.md)](docs/BEGINNER.md)
- [个人手札与闪卡编写指南 (docs/PERSONAL_KB_GUIDE.md)](docs/PERSONAL_KB_GUIDE.md)

### 5.2 架构与设计文档

- [架构与扩展指南 (docs/ARCHITECTURE.md)](docs/ARCHITECTURE.md)
- [界面视觉规范 (docs/DESIGN.md)](docs/DESIGN.md)
- [多端适配设计与实施状态 (docs/MOBILE_ADAPTATION.md#九实施状态与后续验收)](docs/MOBILE_ADAPTATION.md#九实施状态与后续验收)
- [联机训练二期架构设计 (docs/ONLINE_DESIGN.md)](docs/ONLINE_DESIGN.md)
- [参考资料与开源致谢 (docs/REFERENCES.md)](docs/REFERENCES.md)

## 六、参考资料与开源致谢

- 牌理与川麻策略：[PP's Blog《四川麻将学习笔记》](https://pangruitao.com/post/4382)、[sceneun1ty/mahjong-ai](https://github.com/sceneun1ty/mahjong-ai)、[ineanplay/mahjong-guide](https://github.com/ineanplay/mahjong-guide)
- 规则与算法参考：[huacnlee/mahjong](https://github.com/huacnlee/mahjong)、[lmxdawn/mahjong-hupai](https://github.com/lmxdawn/mahjong-hupai)、[lauyikfung/SichuaMahjongAI](https://github.com/lauyikfung/SichuaMahjongAI)、[yuanfengyun/q_algorithm](https://github.com/yuanfengyun/q_algorithm)
- 核心开源依赖与字体：[Dear ImGui](https://github.com/ocornut/imgui)、[nlohmann/json](https://github.com/nlohmann/json)、[Noto Sans CJK SC（Tactics Sans SC 子集，SIL OFL 1.1）](data/fonts/README.md)、[SDL2](https://github.com/libsdl-org/SDL)

完整说明与对应模块对照见 [docs/REFERENCES.md](docs/REFERENCES.md)。
