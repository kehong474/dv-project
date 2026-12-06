# v2_mini 文件阅读层级

本文件定义 Agent 在 `v2_mini` 中读取文件的优先级。目标是先建立任务、运行时和
Corelib 边界，再按需查看接口，不把派生文件或历史溯源当成当前设计入口。

## 1. Agent 必须读的入口文件

按以下顺序读取：

| 顺序 | 文件 | 目的 |
| --- | --- | --- |
| 1 | `README.md` | 模板范围、三模式、构建和运行入口 |
| 2 | `docs/AGENT_USAGE.md` | Agent 的标准工作流、评价指标和调参边界 |
| 3 | `docs/CONFIG_CONTRACT.md` | 三张配置表的字段语义和实际消费位置 |
| 4 | `docs/CORELIB_ADAPTATION.md` | Corelib canonical API 边界和 Agent 扩展点 |
| 5 | `docs/BUILD_PIPELINE.md` | 生成器、物化器、手写代码和构建顺序 |
| 6 | `config/work_mode_table.json` | 模式、迁移、条件和任务阈值 |
| 7 | `config/algorithm_call_table.json` | 定姿、制导、控制和运行时算法闭包 |
| 8 | `config/algorithm_parameters.json` | 模式参数实例 |
| 9 | `src/AcFswManager.c` | 运行时阶段顺序和错误处理 |

读完入口文件后，Agent 应能回答：任务是否落在三模式范围内、配置改哪里、Corelib
提供什么、哪些任务逻辑必须自己实现。

## 2. 按需读取的接口文件

只有在修改对应阶段或算法绑定时才读取：

| 类别 | 文件 |
| --- | --- |
| 运行时数据契约 | `include/AcFswTypes.h`、`include/gnc/fsw/gnc_fsw_types.h` |
| 阶段接口 | `include/AcFswStages.h`、`include/AcFswManager.h` |
| 模式与任务策略 | `include/AcModeTables.h`、`include/AcTaskPolicy.h` |
| 制导和卸载接口 | `include/AcGuidanceRuntime.h`、`include/AcMomentumUnloadManager.h` |
| Corelib canonical 头文件 | `TaskAlgorithms/include/gnc/**/*.h` |
| Agent 扩展点 | `src/AcMissionMode.c`、`AcWorkMode.c`、`AcGuidance.c`、`AcControlMode.c`、`AcControlLawManager.c`、`AcActuatorAllocate.c` 中的 `*TaskExtension` |

`TaskAlgorithms/include/gnc/**/*.h` 虽然是派生副本，但其中的 canonical 头文件
可以作为只读接口参考；不能手工修改。

### Corelib 算法说明的读取规则

Corelib 没有单独逐算法的 Markdown 说明文档。算法的权威接口说明在各算法头文件
中。建议只针对当前任务涉及的算法按以下顺序读取：

| 顺序 | 文件 | 何时读取 |
| --- | --- | --- |
| 1 | `GNC_Corelib/README.md` | 首次接入 Corelib 时 |
| 2 | `GNC_Corelib/contracts/public_api_contract.md` | 首次接入或确认单位、坐标、状态约定时 |
| 3 | `GNC_Corelib/docs/algorithm-mapping.md` | 查找算法 ID、入口符号、源码和测试位置时 |
| 4 | `GNC_Corelib/include/gnc/**/<algorithm>.h` | 使用或适配具体算法时必须读取 |
| 5 | `GNC_Corelib/tests/**/<test>.c` | 需要确认边界条件、失败语义和状态提交规则时 |
| 6 | `GNC_Corelib/src/**/<algorithm>.c` | 需要理解公式、分支、阈值或状态更新顺序时 |

以下文件主要供工具、生成器或发布校验使用，不是任务开发入口：

- `GNC_Corelib/algorithm_catalog.json`
- `GNC_Corelib/RELEASE.json`
- `GNC_Corelib/SOURCE_MANIFEST.json`
- `TaskAlgorithms/CORELIB_DERIVATION.json`
- `TaskAlgorithms/TASK_ALGORITHM_BUILD.json`

## 3. 只供工具和溯源使用的派生产物

以下内容可以读取用于校验和定位问题，但不是 Agent 的修改入口：

| 路径 | 性质 |
| --- | --- |
| `TaskAlgorithms/src/**` | 从 Corelib 物化的算法源码 |
| `TaskAlgorithms/algorithm_catalog.json` | Corelib canonical catalog 副本 |
| `TaskAlgorithms/contracts/**` | Corelib 上游契约和 provenance |
| `TaskAlgorithms/CORELIB_DERIVATION.json` | 源文件、catalog 和 release 哈希 |
| `TaskAlgorithms/TASK_ALGORITHM_BUILD.json` | 算法构建清单 |
| `config/task_algorithm_selection.generated.json` | 生成器选择结果 |
| `include/*.generated.h`、`src/*.generated.c` | 模式表生成结果 |
| `build/**` | 42 构建产物、运行输入输出和日志 |
| `RELEASE.json` | 模板发布元数据 |

修改配置或 Corelib 后，应重新运行生成器、物化器和构建，而不是编辑这些文件。

## 4. 历史信息处理

入口文件和接口文件不保留历史版本说明或迁移叙述。`TaskAlgorithms/` 只保存
canonical 头文件、源码、构建清单和机器可读的
`CORELIB_DERIVATION.json` 哈希记录；哈希用于校验，不作为接口设计依据。

## 5. 修改边界

- 任务条件和模式语义：先读三张配置表，再改对应 C 阶段或 `*TaskExtension`。
- Corelib 算法：只使用 canonical 头文件和 `TaskAlgorithms/include` 中的接口。
- 任务独有算法：放在 `*TaskExtension` 或独立 task 模块，不修改
  `TaskAlgorithms/`。
- 构建和运行：使用 `tools/` 中的脚本；不要手工修改 `build/**` 或生成文件。
