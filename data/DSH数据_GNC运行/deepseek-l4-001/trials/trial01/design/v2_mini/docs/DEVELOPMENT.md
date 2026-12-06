# v2_mini 二次开发指南

`v2_mini` 的目标是让 Agent 用最少的状态理解一条完整 ADCS 调用链。运行链路由
本模板自身的 `AcFswManager.c` 和手写阶段定义，活动工作模式只有三个。

## 文件职责

| 路径 | 用途 |
| --- | --- |
| `config/work_mode_table.json` | 三个模式、迁移、条件和任务阈值 |
| `config/algorithm_call_table.json` | 活动定姿、制导和控制计划，以及通用运行时的兼容闭包 |
| `config/algorithm_parameters.json` | 三个模式使用的参数实例 |
| `src/AcFswManager.c` | 固定阶段调度 |
| `src/AcMissionMode.c` | 角速度、太阳指向、故障和恢复条件 |
| `src/AcWorkMode.c` | 模式迁移和进入动作 |
| `src/AcDeterminationPolicy.c` | 定姿策略选择 |
| `src/AcGuidance.c` | 对日向量框架参考生成 |
| `src/AcControlMode.c` | 控制计划选择和保护 |
| `src/AcControlCalc.c` | 磁阻尼、磁安全、轮控 PD 和卸载协调入口 |
| `src/AcActuatorAllocate.c` | 磁力矩器和轮分配 |
| `src/AcTelemetryPublish.c` | 模式状态和传感器测量快照 |
| `src/42fsw.c` | 42 平台桥接和 CSV 输出 |

字段级含义和实际消费位置见 [配置字段契约](CONFIG_CONTRACT.md)。尤其注意：
`algorithm_call_table.json` 中 determination/guidance 的 `inputs` 和 `outputs`
目前只是说明字段，不参与生成或运行；`algorithm_ids` 主要控制算法闭包和绑定
表，不会自动创建运行时分派。

`*.generated.*` 和 `TaskAlgorithms/` 是派生文件。修改三张表后重新运行生成器
和物化器，不要直接编辑生成结果。

## Corelib 边界

`v2_mini` 的算法来源是同级目录 `../GNC_Corelib`。Corelib 只提供 37 个具有
typed API 的叶子算法，不提供 `AdcsManager`、
`PoseModeManager` 或 42 适配层。因此本模板自己保留：

- 模式编排、调度、任务条件、遥测和 42 桥接；
- `gnc/fsw/gnc_fsw_types.h` 这一层本地 FSW 数据契约；
- 对 Corelib typed API 的输入输出转换。

Corelib 对每个算法只暴露一个 canonical 无后缀 API。生成器直接把
`init_symbol`、`step_symbol`、源文件和哈希写入
`config/task_algorithm_selection.generated.json`。模板不包含变体选择、
兼容分支或备用实现；未选历史实现不属于 Corelib。

## 活动模式

```text
1 Magnetic detumble
  -> 2 Sun pointing
  -> 3 Safe magnetic
```

模式 1 使用 `AC_Mag_SpeedDamp`。模式 2 使用 `VectorFrameGuidance`、
`AC_Wheel_PD` 和 `ReactionWheelAllocator`。模式 3 使用 `AC_Mag_Safe`。

模式 1 到模式 2 需要太阳指向条件连续满足 2 s。模式 1 和模式 2 在硬件故障时
进入模式 3；模式 2 在姿态超时后进入模式 3；模式 3 在恢复条件连续满足 2 s 后
回到模式 1。

## 生成和检查

```sh
python3 tools/generate_mode_tables.py --check \
  --work-mode-table config/work_mode_table.json \
  --algorithm-call-table config/algorithm_call_table.json \
  --algorithm-parameters config/algorithm_parameters.json \
  --corelib-root ../GNC_Corelib \
  --out-root .

python3 tools/materialize_corelib.py --check \
  --corelib-root ../GNC_Corelib \
  --selection config/task_algorithm_selection.generated.json \
  --output TaskAlgorithms
```

## 传感器有效性

没有实际传感器输出时，42 桥接可以保留真值数值作为回退，但对应有效位必须为
无效。`FswSensorTelemetry.csv` 的 `MeasurementValidMask` 是判断测量是否可用于
算法和性能评价的唯一入口。真值参考位于 `AcTruth*.csv`，不得作为星上输入。

## 修改原则

- 三个模式以外的新任务模式应在当前任务模板中扩展，并同步补充调度、条件、
  参数和测试。
- 参数优先通过 `algorithm_parameters.json` 调整。
- 模式切换和条件优先通过 `work_mode_table.json` 调整。
- Corelib canonical API 或版本变化时，先检查生成的选择清单和 `TaskAlgorithms/`
  哈希，再运行完整构建。
- 修改调度、状态或执行器语义时，增加边界测试和一次 42 冒烟。
