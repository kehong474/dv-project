# v2_mini 与 GNC_Corelib 适配说明

`v2_mini` 的算法依赖是同级目录 `../GNC_Corelib`。当前验证版本为
`gnc-corelib-v7.0.2`（catalog_sha256
`9a8c5701278b26aee08b434446ef08985223cd2a62893228bcfd1b2e4cd7b13d`），catalog
schema 为 `gnc_corelib_catalog/1.0`。

组件版本只能由根 `AIGNC_RELEASE.json` 组合选择，不能单独替换本模板或
Corelib 后继续沿用既有 qualification 身份。

## 本版适配要点

- `AC_Wheel_PD` 的 `kp_nm` / `kd_nms` 由标量改为逐轴 `vector3`（单位
  `N m per body axis` / `N m s per body axis`）。manifest 字段类型、mode 2
  参数实例以及 `src/AcControlCalc.c` 的轴向阻尼计算已随该版本改为逐轴。
- `AD_STRGyroMEKF` 更新了四元数修正与创新构造；物化目录
  `TaskAlgorithms/src/sensing_and_estimation/ad_strgyromekf.c` 已同步。
- Corelib 重新发布时即使 `release_id` 不变，也要刷新
  `TEMPLATE_MANIFEST.json` 的 `catalog_sha256` 并重新物化，见
  `docs/BUILD_PIPELINE.md` 第 0 节。

## 依赖边界

Corelib 只提供叶子算法，不提供 ADCS 管理器、FSW 总线类型、遥测编码器或 42
适配层。`v2_mini` 因此保留以下模板自有内容：

| 路径 | 责任 |
| --- | --- |
| `include/gnc/fsw/gnc_fsw_types.h` | 模板内部 FSW 数据契约 |
| `include/AcFswTypes.h` | 调度上下文、模式定义和遥测结构 |
| `src/AcFswManager.c` | 固定阶段调度 |
| `src/AcControlLawManager.c` | Corelib 控制算法 typed I/O 适配 |
| `src/AcDeterminationPolicy.c` | Corelib 定姿算法 typed I/O 适配 |
| `src/AcMomentumUnloadManager.c` | Corelib 磁卸载算法适配 |
| `src/AcActuatorAllocate.c` | Corelib 轮/推力器分配器适配 |
| `src/42fsw.c` | 42 平台桥接 |

## Canonical API

Corelib 对每个算法只暴露一个 canonical 无后缀实现。生成器验证 catalog 中只有
一个实现，并把 `init_symbol`、`step_symbol`、源文件和哈希记录到
`config/task_algorithm_selection.generated.json`。当前运行时绑定为：

| 算法 ID | 符号 |
| --- | --- |
| `AC_Mag_SpeedDamp` | `gnc_ac_mag_speeddamp_step` |
| `AC_Mag_Unload` | `gnc_ac_mag_unload_step` |
| `AC_Wheel_PD` | `gnc_ac_wheel_pd_init/step` |
| `AC_Wheel_Speed` | `gnc_ac_wheel_speed_init/step` |
| `AD_DoubleVectorDetermine` | `gnc_ad_doublevectordetermine_init/step` |
| `AD_DualStarTrackerDetermine` | `gnc_ad_dualstartrackerdetermine_init/step` |
| `AD_Gyro_Jifen_QbiNew` | `gnc_ad_gyro_jifen_qbinew_init/step` |
| `AD_OnlyBySTR` | `gnc_ad_onlybystr_init/step` |
| `ThrusterRateDamping` | `gnc_thruster_rate_damping_init/step` |

模板不包含变体选择、兼容符号或备用实现。未选历史实现不属于 Corelib。

## Agent 扩展点

以下函数是默认空实现的接口框架，用于放置 Corelib 未覆盖的任务逻辑。每个函数
都位于对应 `.c` 文件的 `BEGIN AIGNC CORELIB TASK EXTENSION` 标记内：

| 文件 | 扩展函数 | 建议放置的任务逻辑 |
| --- | --- | --- |
| `src/AcMissionMode.c` | `AcMissionModeTaskExtension` | 任务条件、约束、故障策略和额外信号 |
| `src/AcWorkMode.c` | `AcWorkModeTaskExtension` | 任务时序、模式迁移守卫和模式动作 |
| `src/AcGuidance.c` | `AcGuidanceTaskExtension` | 目标调度、成像姿态和多阶段制导组合 |
| `src/AcControlMode.c` | `AcControlModeTaskExtension` | 控制通道仲裁、降级策略和任务回退 |
| `src/AcControlLawManager.c` | `AcControlLawTaskExtension` | Corelib 之外的定制控制律和增益调度 |
| `src/AcActuatorAllocate.c` | `AcActuatorAllocateTaskExtension` | 定制执行机构几何、约束和硬件协调 |

扩展函数默认不修改任何状态；返回非零或对应错误码时，所在阶段会按现有错误策略
终止。

## 重新生成

```sh
python3 tools/generate_mode_tables.py \
  --work-mode-table config/work_mode_table.json \
  --algorithm-call-table config/algorithm_call_table.json \
  --algorithm-parameters config/algorithm_parameters.json \
  --corelib-root ../GNC_Corelib \
  --out-root .

python3 tools/materialize_corelib.py \
  --corelib-root ../GNC_Corelib \
  --selection config/task_algorithm_selection.generated.json \
  --output TaskAlgorithms \
  --prune
```

`TaskAlgorithms/` 是派生目录。`CORELIB_DERIVATION.json` 记录上游来源、
release 哈希、catalog 哈希和物化文件哈希。不要手工修改该目录。

## 修改规则

- 只改 `algorithm_ids` 不会自动创建运行时分派；必须同时检查对应 `src/` 适配。
- 改 Corelib 版本或 canonical API 时，先更新 selection，再修改 typed API
  调用点。
- Corelib 输入输出字段使用显式 frame/unit 后缀，例如 `_b_t`、
  `_b_a_m2`、`_b_nms`；不要在适配层丢失这些语义。
- 42 桥接仍以 `MeasurementValidMask` 为有效性入口，真值只写入
  `AcTruth*.csv`，不能回灌为有效传感器。
