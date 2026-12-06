# 声明式迁移门（transition gates）

本文件说明 `work_mode_table.json.condition_gates` 的契约、生成产物和运行时
语义。工作流侧的权威实现是
`gnc_skills/skills/common/scripts/transition_gates.py`，运行时侧的求值器是
`src/AcConditionGates.c`，两侧的枚举由一致性测试保持相等。

## 1. 为什么需要门

模板原来只声明条件位编号，位的语义靠手写 C 产生。结果是：模式迁移的语义分散
在配置（位号）和代码（生产者）两处，新增模式必须同时改两处，且位的重排、驻留
与有效性判断无法校验。门把这部分变成可校验的声明：**规划器选原语，生成器编译
门表，运行时求值门表**。

## 2. 门表结构

```json
{
  "schema_version": "gnc_transition_gates/1.0",
  "gates": [
    {
      "name": "inertial_pointing_dwell_complete",
      "bit": 17,
      "kind": "primitive",
      "primitive": "threshold",
      "all_of": [
        {"metric": "attitude_error_arcmin", "comparator": "le",
         "policy": "condition.inertial_error_max_arcmin"}
      ],
      "validity": ["attitude"],
      "dwell_s": 900.0,
      "reset_on_violation": true
    }
  ]
}
```

- `name` 必须与 `condition_bits` 中的名字一致，`bit` 必须与声明一致；位号由
  工作流分配（10..31 为任务条件位，0..9 保留给模板内置条件）。
- 门可以按任意顺序声明（位序、评审顺序）。生成器按依赖关系把门表排成
  **求值顺序**：被引用的门先求值，`requires_all`/`requires_any` 因此可以引用
  声明在它之后的门。存在依赖环或未声明的引用时生成报错。
- 生成器会把门表编译成 `src/AcConditionGates.generated.c`；`bits` 同时导出为
  `AC_CONDITION_GATE_BIT_<NAME>` 宏，供地面接口和测试引用。

## 3. 原语

| 原语 | 语义 | 参数 |
| --- | --- | --- |
| `threshold` | 度量比较的布尔组合（AND/OR/NOT）+ 有效性令牌 + 驻留/锁存 | `all_of`、`any_of`、`none_of`、`validity` |
| `timeout` | 指定工作模式已驻留超过给定时间 | `params.mode_id`、`params.seconds` |
| `command` | 地面/调用方脉冲：该门自己的位作为 predicate 输入；`latch: true` 时门自己接管脉冲寿命 | `params.command_id`、`params.authentication` |
| `flag` | 运行时算法标志（如机动参考完成），可限定目标模式 | `params.flag`、`params.match_destination` |
| `recovery` | 安全模式退出策略：就绪位 + 禁止故障集合 | `params.required_ready`、`params.forbidden_faults` |
| `extension` | 目录外的谓词，由任务代码生产该位 | `extension.path`、`extension.symbol` |

`threshold` 的子句：

```json
{"metric": "<signal name>", "comparator": "lt|le|gt|ge|eq|ne",
 "value": 1.0}
```

或使用策略路径 `"policy": "condition.<name>"`；策略值在生成期解析为常量，
`task_policy.condition.*` 是门的阈值命名空间（不写入 `AcMissionPolicy`）。
工作流写出的规范化子句同时带 `value`/`policy` 两个键、未用的一个为 `null`；
两种形状生成器都接受。

门只能引用**运行时真正会发布**的信号：模板 `default_signals` 里的信号，或
任务在 `signals[]` 中声明的信号。声明后的信号有两种角色，由用法决定：

| 角色 | 判定 | 资源 |
| --- | --- | --- |
| 条件 | 被某条迁移的 `condition_binding` 引用，或自带 `gate` | 条件位（bit） |
| 度量 | 其它已声明信号（任务发布数值/有效性） | 信号索引（id） |

因此给一个任务新增物理量不需要新的条件位：声明信号 → 任务代码发布 → 门直接
引用；反过来，条件位只属于真正参与迁移的门。

运行时语义（`AcConditionGates.c`）：

- 子句必须满足两条：该信号的 `signal_valid_flags` 置位，且值有限；否则子句为
  假。`eq`/`ne` 对浮点是精确比较，只建议用于 0/1 布尔量。
- `validity` 中的令牌 `t` 解析为信号 `t_valid`，要求其值为真。内置令牌：
  `attitude`、`rate`、`gps`、`sun_vector`、`magnetic_field`、`wheel_feedback`；
  任务声明并发布 `<name>_valid` 信号即可新增令牌（该信号必须声明，否则
  校验/生成报错；内置列表只是模板自带的那一组）。
- `dwell_s`（可为策略路径）表示“连续满足该时长”。`reset_on_violation: true`
  （默认）在违反时清零计时，`false` 表示累计计时。
- `latch: true` 表示满足后保持，直到工作模式改变（即它授权的迁移已被执行）。
- `command` 门由调用方（地面接口，或把模式请求翻译成命令的任务模式动作）置位
  predicate。`latch: true` 的 command 门在锁存的那一拍**消费**该 predicate 位：
  锁存成为这条命令的记忆，调用方不需要事后再清除它。因此“置位一次 = 一条待执行
  命令”，即使命令位一直悬空也不会在迁移完成后重新打开迁移；`latch: false` 的
  command 门保持电平敏感，脉冲寿命由调用方负责。
- `requires_all` / `requires_any` 读取被引用门的条件位：`extension` 门由任务
  代码在本拍生产，原语门由本拍更早的求值产生。
- 求值顺序：内置条件 → 任务扩展 → 门表。门的位每拍根据结果置位或清零；
  `extension` 门跳过，位的所有权仍在任务代码。

## 4. 与迁移规则的分工

门只回答“谓词是否成立”。迁移规则仍然决定源模式、目标模式、优先级、原因和
规则级驻留。两者叠加使用：门级 `dwell_s` 表达“物理量必须持续满足”，规则级
`dwell_s` 表达“确认后再提交迁移”。门不命名模式，因此任何模式序列都可以用同一
套原语表达。

## 5. 扩展点

- 新度量：在 `signals[]` 中声明信号并在任务代码中发布值/有效性。门可以直接
  引用它，无需新代码路径；它不占用条件位。
- 新谓词：声明 `kind = "extension"` 的门，并在 `task_extensions[]` 注册生产它
  的任务符号；生成器会把它编译进 `AcTaskExtensions.generated.c` 的派发，
  模板文件不需要修改。
- 新原语：属于运行时契约变更，需要同时修改 `transition_gates.py`、
  `include/AcConditionGates.h`、`src/AcConditionGates.c` 和生成器，并保持一致性
  测试通过。

## 6. 生成产物

| 文件 | 内容 |
| --- | --- |
| `include/AcConditionGates.generated.h` | 门数量、每门的条件位宏 |
| `src/AcConditionGates.generated.c` | 门表（信号索引、阈值、驻留、锁存、组合） |
| `include/AcTaskExtensions.generated.h` | 任务扩展派发声明 |
| `src/AcTaskExtensions.generated.c` | 按 `task_extensions[]` 调用任务符号 |

未声明 `condition_gates` 时门表为空、扩展派发为空操作，运行时行为与旧配置完全
一致（生成的其它文件字节不变）。

## 7. 如何验证

- 契约一致性：`gnc_skills/tests/test_transition_gates.py` 校验门规格、位分配和
  运行时计划；`v2_mini/tests/test_condition_gates.py` 校验模板侧的枚举与生成器
  和 Python 契约一致。
- 端到端验收：`gnc_skills/tests/test_gate_program_pipeline.py` 用两个与本模板
  无关的任务（12 模式含 OR/降级/扩展门，6 模式含命令/恢复/任务自定义有效性令牌）
  走完 Stage05-07，再用真 C 求值器执行生成的表。
- 驱动不是手写的：`gnc_skills/tests/gate_runtime_driver.py` 从已验收的门表
  编译出 C 驱动，逐门验证“声明成立 → 位置位、声明撤回 → 位清零”、扩展门位
  不被求值器改写、被引用门在同一遍求值内先解析。新任务因此不需要新增 C 测试
  代码。


## 8. 迁移动作（transition actions）

门只回答“谓词是否成立”。有的迁移在提交时还要对运行时状态产生副作用：例如
命令进入惯性观察时，必须把该规则的目的模式锁存下来，后续的模式动作才知道要为
哪个目标建参考。把这种副作用写成任务 C 代码，会让“哪条规则锁存哪个目标”重新
散落到代码里；所以它和门一样是声明数据，挂在该迁移规则上：

```json
{
  "rule_id": 4,
  "condition_binding": {"kind": "task", "name": "command_inertial_observation",
                        "producer": "gate:command"},
  "actions": [{"kind": "latch_slew_destination", "mode_id": 7}]
}
```

- 词汇表由 `gnc_skills/skills/common/scripts/transition_actions.py` 校验，架构
  校验要求动作参数引用已批准的模式；每个动作 kind 在同一规则内至多出现一次。
- 生成器把动作编译进 `AcWorkModeActions[]`，`include/AcModeTables.h` 导出
  `AcModeTableTransitionAction(rule_id)` 查询；运行时在规则真正提交的那一拍由
  `src/AcWorkMode.c` 的 `ApplyTransitionActions` 执行，不修改模板 C。
- 现有词汇表只有 `latch_slew_destination`：把 `mode_id` 写入 `AcFswTypes.h` 的
  `status.slew_destination_mode_id`，并让该拍发布的参考失效（参考属于旧目标）。
  锁存由运行时持有，上电初始化为 `AC_FSW_INVALID_MODE_ID`，由下一次带动作的
  迁移覆盖；任务代码只读该锁存，用于发布信号和为锁存目标建立参考，命令到门的
  翻译也仍然在任务代码里。
- 未声明 `actions` 的迁移生成空表，行为与旧配置一致。新增动作 kind 属于运行时
  契约变更，需要同时改 `transition_actions.py`、`AcModeTables.h`、
  `AcWorkMode.c` 和 `generate_mode_tables.py`，与新增门原语的流程一致。
