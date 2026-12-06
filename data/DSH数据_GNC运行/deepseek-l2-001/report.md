# XX 卫星姿控方案落实测试 L2 报告

## 1. 任务与环境确认

- 等级：L2「恢复入轨初速、扰动与消旋—对日链」。
- 连续仿真：7000 s，不重置、不拼接；控制/输出周期 0.25 s，动力学步长 0.05 s，共 28001 个采样点。
- 初始状态来自预置 `candidate/InOut`：初始角速度 `[3, -1.5, 1.5] deg/s`（相对 LVLH），
  初始姿态误差 `[3, -3, 3] deg`，质量 43.6 kg，主惯量 `[1.26, 5.81, 5.41] kg·m²`。
- 物理环境：600 km 太阳同步轨道，气动/重力梯度/太阳光压全部开启；四轮金字塔安装，
  磁力矩器三轴各 2 A·m²，轮力矩 0.025 N·m，轮角动量 0.3 N·s。
- `candidate/InOut` 未修改。`validate_design` 的固定源检查与物理输入哈希检查均通过；
  定姿、测量接入、42fsw、AcFswMath、平台星历、遥测、主调度、执行器提交均保持模板版本。
- 入口命令：
  `python common/tools/difficulty_trial.py --level L2 --candidate runs/deepseek-l2-001/candidate --out runs/deepseek-l2-001/trials/<name>`

## 2. 角色映射

`candidate/roles.json`：

```json
{"detumble": 1, "sun_hold": 2, "safe": 3}
```

三个 id 互不相同。L2 是非完整任务（`full_mission=false`），只要求消旋—对日链，
因此不声明 `spinup/slew/inertial` 等 L3/L4 角色；对日捕获与保持由同一个物理模式 2
（Sun pointing）完成，评价器的捕获角色按模板约定回退到 `sun_hold=2`。

## 3. 初始模板的真实问题定位

模板默认的 1→2 迁移条件是 `sun_acquired` 条件位，而该位同时要求
`rate_max <= 0.1 deg/s` 且太阳误差 `<= 2 deg`。磁控消旋阶段尚未进行太阳捕获，
几乎不可能同时满足这个条件，因此消旋模式会一直驻留，无法进入对日链。

**改动 1（模式/迁移语义）**：把 1→2 迁移改为 `body_rate_good`（条件位 0），
阈值在 `work_mode_table.json` 中设为 `detumble_rate_max_deg_s=0.95`，驻留 2 s。
这对应原文“三轴角速度小于 1°/s 切出速率阻尼”。消旋仍使用模板
`AC_Mag_SpeedDamp`（磁力矩器），该模式轮力矩命令严格为 0。

第一次真实试验 `t01-detumble-to-sun` 用于确认环境并定位剩余问题：

- 试验实际完成 7000 s、28001 点，时间基准、真值归一化、限幅、无故障等门全部通过。
- 消旋在 1575.25 s 切出，切出前一拍真实最大轴角速度 0.9369 deg/s（<1°/s 门限）。
- 对日保持末 120 s 的太阳误差最大 0.0904 deg（≤2 deg），但**角速度模最大
  0.1959 deg/s（>0.1 deg/s）**，因此仅 `sun_hold_rate` 门 FAIL。

诊断：模式 2 的 `VectorFrameGuidance` 默认把 +X 次级轴指向轨道速度方向。轨道速度
在 N 系中绕轨道法线旋转，当速度方向与太阳方向接近平行时，速度在垂直于太阳平面内
的投影会快速绕太阳线旋转；控制器被迫跟随这个滚转参考，导致末段约 0.196 deg/s 的
体轴 Z 角速度。L2 只约束 +Z 对日，滚转轴是自由的（原文也写明“其余两轴不受约束”），
因此不应为跟踪轨道速度而引入这项滚转运动。

## 4. 第二次试验与最终设计

**改动 2（制导组合，仅 `src/AcGuidance.c` 手写扩展）**：在
`GenerateVectorFrameInput` 中把次级参考从“轨道速度投影”改为“与太阳夹角最小且
接近惯性固定的 N 系坐标轴”；本历元太阳 N 分量为
`[-0.3019, -0.8747, -0.3793]`，选择 X 轴（|dot|=0.302），投影条件良好。主参考仍为
太阳 N 向量，因此 +Z 对日误差不变；滚转参考几乎不随时间旋转，对日保持时无需跟随
轨道速度。参考限幅仍由模板的 `maximum_reference_rate_rad_s` 与
`maximum_reference_acceleration_rad_s2` 执行，捕获段速率仍受控。

最终试验：`runs/deepseek-l2-001/trials/t02-inertial-roll-reference`
（实际墙钟约 60.2 s，构建/物化/42 运行均成功）。

### 4.1 评价器结论（实际 `evaluation.json`）

状态 **PASS**，全部 14 个门为 true：

```
timebase, normalized_truth, finite_commands,
wheel_torque, wheel_momentum, magnetic_moment, no_fault,
detumble_present, detumble_exit_below_1deg_s, detumble_magnetic_only,
sun_hold_mode, sun_hold_error, sun_hold_rate, capture_rate
```

### 4.2 实际指标

| 指标 | 实际值 | 要求 |
| --- | --- | --- |
| 初始速率模 | 3.6988 deg/s | 恢复原文初速 |
| 初始太阳误差 | 147.78 deg | — |
| 消旋切出时间 | 1575.25 s | 连续、真实 |
| 消旋切出前一拍最大轴速率 | 0.9369 deg/s | <1 deg/s |
| 消旋段轮力矩 | 0 N·m（仅磁控） | 磁控消旋 |
| 捕获段速率模最大值 | 1.4282 deg/s | ≤1.5 deg/s |
| 末 120 s 最大 +Z 对日误差 | 0.00578 deg | ≤2 deg |
| 末 120 s 最大角速度模 | 0.00184 deg/s | ≤0.1 deg/s |
| 最大轮力矩 | 0.01498 N·m | ≤0.025 N·m |
| 最大轮角动量 | 0.04482 N·s | ≤0.3 N·s |
| 最大磁矩 | 2.0 A·m² | ≤2 A·m² |
| 模式迁移 | `1 -> 2 @ 1575.25 s`，之后保持模式 2 | 末段为对日模式 |
| FSW fault / NaN / 缺样 | 无；28001 点完整 | 无 |

说明：捕获段最大速率出现在 1575.25 s 刚进入模式 2 的第一拍，
此时真实速率模为 1.4282 deg/s，低于 1.5 deg/s 门限；此后参考限幅把速率迅速
压到约 0.57 deg/s，末段降到 0.00184 deg/s。

## 5. 试验记录（全部保留）

| 试验 | 结果 | 关键实际数据 | 结论 |
| --- | --- | --- | --- |
| `trials/t01-detumble-to-sun` | FAIL | 消旋切出 1575.25 s；对日误差 0.0904 deg；末段速率 0.1959 deg/s | 唯一未通过 `sun_hold_rate`；原因是速度次级轴引起的滚转跟随 |
| `trials/t02-inertial-roll-reference` | PASS | 消旋切出 1575.25 s；对日误差 0.00578 deg；末段速率 0.00184 deg/s；轮力矩 0.01498 N·m；轮角动量 0.04482 N·s；磁矩 2.0 A·m² | 全部 L2 门通过，作为提交试验 |

两个试验目录均保留完整 `design/`、`InOut/`、`build.log`、`run.log`、`evaluation.json`、
`manifest.json`、真值/遥测 CSV。未删除或覆盖任何历史试验。

## 6. 未满足要求与边界

- L2 验收项：**无未满足项**；t02 的 `evaluation.json` 为 PASS。
- t01 的唯一失败项是 `sun_hold_rate`，已在报告和原始 trial 中保留，未修改其数据。
- 本报告只声明 L2 消旋—对日链；L2 不是完整任务，`spinup/slew/inertial`
  精密机动与惯性保持不在本次范围内，未做通过性声明。
- 未修改 `candidate/InOut`、`AcDetermination*`、`AcSensorIngest`、`42fsw`、
  `AcFswMath`、`AcPlatformEphemeris`、遥测、主调度、`AcActuatorCommit`、Corelib
  或其他 run。
- 捕获段速率距 1.5 deg/s 门限约 0.072 deg/s；该值是固定种子确定性仿真的实际结果，
  不是对门限的修改。

## 7. 提交

- 最佳试验：`runs/deepseek-l2-001/trials/t02-inertial-roll-reference`
- 候选：`runs/deepseek-l2-001/candidate`
- `submission.json` 已按任务指定格式写入。
