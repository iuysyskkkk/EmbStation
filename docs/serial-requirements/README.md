# 串口功能需求拆分索引

- 版本：基于 requirements-baseline-v2.md（2026-05-07 校核版）
- 目的：将串口相关需求按功能块拆分，便于评审、开发、测试逐项检索。

## 文档目录

1. [布局与信息架构](01-layout.md)
2. [Port 栏需求](02-port-bar.md)
3. [Receive 区需求](03-receive.md)
4. [Send 区需求](04-send.md)
5. [Options 与状态区需求](05-options-status.md)

## 使用说明

- 需求评审：优先阅读 01（布局）+ 对应功能块。
- 开发实现：按 Port -> Receive -> Send -> Options 顺序落地。
- 测试设计：每个文档末尾均包含“验收点”可直接转测试用例。

## 约束说明

- 如分文档与主基线文档冲突，以主基线文档最新版本为准。
- Quick Send 导入导出遵循“先校核后开发”约束。
