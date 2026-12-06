# v2_mini Agent 使用说明

本文说明 Agent 如何使用三个模式的 ADCS 最小模板理解和验证一个卫星姿态控制
问题。模板根目录为 `v2_mini`，42 根目录默认为 `../42`，算法库默认为同级的
`../GNC_Corelib`。

## 1. 先理解任务

首先把任务转成四个问题：

1. 卫星是否处于高角速度状态，需要磁控消旋？
2. 是否需要在满足角速度和太阳误差条件后转入对日定向？
3. 是否出现硬件故障或姿态超时，需要进入磁安全模式？
4. 恢复条件满足后是否允许回到磁控消旋？

如果任务还需要机动、目标跟踪、轨控、推力器或复杂卸载策略，本最小模板只提供
基础结构，不应直接把任务结论建立在未实现模式上。

## 2. 标准执行流程

```text
读取任务
 -> 检查三模式能力
 -> 对照 Corelib 算法目录和 canonical API
 -> 修改参数或模式表
 -> 生成表和算法闭包
 -> 构建 42
 -> 准备 InOut
 -> 运行参考场景
 -> 读取测量和真值文件
 -> 计算评价指标
 -> 有界调参或返回结构修复
```

## 3. 三模式映射

| 模式 | 作用 | 关键算法 |
| --- | --- | --- |
| 1 Magnetic detumble | 磁控消旋 | `AC_Mag_SpeedDamp` |
| 2 Sun pointing | 对日定向和轮控姿稳 | `VectorFrameGuidance`、`AC_Wheel_PD`、`ReactionWheelAllocator` |
| 3 Safe magnetic | 故障或姿态超时后的磁安全保持 | `AC_Mag_Safe` |

模式 1 到模式 2 的判据由 `work_mode_table.json` 的 `sun_acquired` 条件位和
`task_policy` 阈值决定。模式 3 的进入和恢复由故障位、姿态超时位和恢复位决定。

配置字段的准确语义，以及 `inputs`、`outputs`、`algorithm_ids` 是否真的参与
运行，见 [配置字段契约](CONFIG_CONTRACT.md)。

Agent 修改算法时还要区分两层：`config/*.json` 只决定模式、参数和算法闭包；
`src/AcControlLawManager.c`、`src/AcDeterminationPolicy.c` 等文件负责把模板
内部数据转换成 Corelib typed API。仅仅换掉 `algorithm_ids` 不会自动建立新的
运行时数据通路。

## 4. 构建和运行

在 `v2_mini` 目录执行：

```sh
python3 tools/build_42_template.py --42-root ../42 --headless \
  --jobs 4 --force-rebuild
python3 -m unittest discover -s tests -v
python3 tools/run_reference_case.py --duration 120
```

运行脚本会创建一个独立的 `InOut`，复制参考输入并生成：

```text
FswModeWords.csv
FswSensorTelemetry.csv
AcTruth*.csv
summary.json
```

## 5. 输出解释

| 文件 | 用途 |
| --- | --- |
| `FswModeWords.csv` | 模式、迁移、故障、磁控周期和卸载状态 |
| `FswSensorTelemetry.csv` | 传感器测量值和有效掩码 |
| `AcTruth*.csv` | 42 真值参考 |
| `Sc*.csv` | 航天器真值状态 |

只有 `FswSensorTelemetry.csv` 中 `MeasurementValidMask` 声明的通道可以用于算法
输入和性能评价。真值文件用于比较、回放和误差评价，不能当作传感器输出。

## 6. 评价指标

最少评价以下指标：

- 模式 1 的最大三轴角速率及连续满足时间。
- 模式 1 到模式 2 的迁移时间。
- 模式 2 的太阳方向误差。
- 模式 2 的姿态角速度和稳定时间。
- 模式 3 的进入原因、持续时间及恢复时间。
- 飞轮转速、力矩和磁矩是否饱和。
- 传感器失效时是否保持无效标志，是否触发预期安全路径。

性能结论必须使用有效测量和真值对照。缺少有效传感器时，应报告“回退数值存在
但不可用于性能评价”，不能把真值回退当成传感器性能。

## 7. 调参边界

优先调整 `algorithm_parameters.json` 中的：

- 磁阻尼磁矩上限 `p0_a_m2`。
- 对日轮控增益 `kp_nm`、`kd_nms`。
- 向量框架投影进入/退出阈值。
- 安全磁控增益和磁矩限制。

模式阈值在 `work_mode_table.json` 的 `task_policy` 中。修改判据属于任务语义
修改，不应通过调增益掩盖模式错误、坐标错误或传感器有效性问题。

## 8. 常见错误

| 错误 | 后果 |
| --- | --- |
| 修改 `*.generated.*` | 下一次生成被覆盖 |
| 修改 `TaskAlgorithms/` 唯一副本 | 物化和来源校验失效 |
| 把真值文件当传感器 | 得到过于乐观的闭环结果 |
| 只看模式 ID | 无法判断对日精度和稳定性 |
| 用参数调优修复错误状态转移 | 问题被隐藏，鲁棒性下降 |
