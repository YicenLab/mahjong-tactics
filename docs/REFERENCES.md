# 参考资料与开源致谢

本文档汇总雀理破局（Mahjong Tactics）在川麻牌理知识库构建、EV 期望模型设计、规则边界校验及跨平台工程实现过程中参考的公开资料与开源项目。

## 一、牌理与四川麻将（血战/川麻）策略参考

| 资料 | 链接 | 参考要点 |
| --- | --- | --- |
| PP's Blog《四川麻将学习笔记》系列 | https://pangruitao.com/post/4382 | 系列总目录：基础看叫与三阶坎牌借牌、搭子进张效率、五搭原理、一上听量化与组件预算、六级缺门格局与牌墙数学基准、粗算停顿与断张减成牌 EV 精算、EV 思维与技巧冲突 |
| sceneun1ty/mahjong-ai | https://github.com/sceneun1ty/mahjong-ai | `references/mahjong_theory.md` 中的血战换三张、定缺评估、向听/进张计算与安全评分分级 |
| ineanplay/mahjong-guide | https://github.com/ineanplay/mahjong-guide | 通用麻将四步判胡核查、换桌桌规核查清单与川麻血战规则概览 |

> PP's Blog《四川麻将学习笔记》分节目录（`pangruitao.com`）：
> - `2.1 基础手牌看叫`：https://pangruitao.com/post/4355
> - `2.2 搭子与单牌`：https://pangruitao.com/post/4390
> - `2.3 五搭牌原理`：https://pangruitao.com/post/4422
> - `2.4 几种重要的一上听牌型`：https://pangruitao.com/post/4626
> - `3.1 局势把握`：https://pangruitao.com/post/4459
> - `4.1 算牌-粗算`：https://pangruitao.com/post/4494
> - `4.2 算牌-精算`：https://pangruitao.com/post/4687
>
> 延伸纸质参考书：《成都麻将一本通》（周明 著）、《麻将“机会数”理论与实战》（朱扬 著）。

## 二、开源麻将规则状态机与胡牌算法参考

| 仓库 | 链接 | 参考要点 |
| --- | --- | --- |
| huacnlee/mahjong | https://github.com/huacnlee/mahjong | 四川麻将血战到底完整状态机、刮风下雨即时结算、查大叫退税与花猪结算参考（亦作二期联机复盘对照） |
| lmxdawn/mahjong-hupai | https://github.com/lmxdawn/mahjong-hupai | 四川麻将胡牌、听牌与番型判定算法参考 |
| lauyikfung/SichuaMahjongAI | https://github.com/lauyikfung/SichuaMahjongAI | 川麻碰、杠与出牌攻守博弈权衡思路参考 |
| yuanfengyun/q_algorithm | https://github.com/yuanfengyun/q_algorithm | 多语言通用麻将胡牌与听牌底层查表/递归算法参考 |

> 注：早期曾比对过的 `kltm/sichuan-style-mahjong-rules` 尚属未完成英文笔记且存在规则表述瑕疵，当前版本未采信其细则。

## 三、项目技术栈与第三方开源依赖

| 项目 | 链接 | 用途与许可说明 |
| --- | --- | --- |
| Dear ImGui | https://github.com/ocornut/imgui | 跨平台即时模式界面与纯矢量牌面渲染（MIT 许可） |
| nlohmann/json | https://github.com/nlohmann/json | 配置、题库与 SRS 记忆牌组持久化及 OpenAI 兼容 SSE JSON 解析（MIT 许可） |
| Noto Sans CJK SC（Tactics Sans SC 子集） | https://github.com/notofonts/noto-cjk | 随包中文字体子集来源，遵循 SIL Open Font License 1.1（裁剪清单与校验和见 [data/fonts/README.md](../data/fonts/README.md)） |
| SDL2 | https://github.com/libsdl-org/SDL | Linux（Ubuntu/Debian GNOME）桌面端窗口、输入事件与 OpenGL3 上下文宿主（zlib 许可） |
