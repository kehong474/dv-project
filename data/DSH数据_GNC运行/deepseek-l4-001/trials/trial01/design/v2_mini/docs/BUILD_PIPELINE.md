# v2_mini 飞行软件构建流水线

本模板的构建由三类输入合成：

1. `config/*.json`：模式、算法调用关系、参数和任务策略；
2. `src/`、`include/`、`task/`：模板手写的调度、适配、扩展和任务模块；
3. `../GNC_Corelib`：只提供 canonical 叶子算法源码和头文件。

构建不是从一个大型 C 工程直接开始，而是先由生成器和物化器建立确定的算法
闭包，再交给 42 构建。

## 0. Corelib 发布固定

`TEMPLATE_MANIFEST.json` 的 `corelib.release_id` / `corelib.catalog_sha256` 固定了
本模板编译所依据的 Corelib 发布。GNC_Corelib 每次重新发布（即使 `release_id`
不变、只有目录内容和 catalog 哈希变化）都必须同步刷新这两个字段并重新物化
`TaskAlgorithms/`；否则任何工作区校验都会以
`runtime template catalog hash does not match Corelib release` 失败。

## 1. 生成器做什么

入口：

```sh
python3 tools/generate_mode_tables.py \
  --work-mode-table config/work_mode_table.json \
  --algorithm-call-table config/algorithm_call_table.json \
  --algorithm-parameters config/algorithm_parameters.json \
  --corelib-root ../GNC_Corelib \
  --out-root .
```

生成器读取：

- `work_mode_table.json`：工作模式、迁移、条件、动作、打包字和任务阈值；
- `algorithm_call_table.json`：定姿、制导、控制计划以及运行时算法 ID；
- `algorithm_parameters.json`：每个模式和 profile 的参数实例；
- `GNC_Corelib/algorithm_catalog.json`：算法 ID、canonical 源码、头文件和符号。

生成器执行：

1. 解析算法调用关系并建立依赖闭包；
2. 校验 Corelib 中每个算法只有一个 canonical 实现；
3. 将模式、profile、参数和算法绑定展开为 C 表；
4. 写入算法选择结果；
5. 校验 `condition_gates` 并把门表编译成 C（度量按名字绑定到信号索引，策略
   路径在生成期解析为常量）；
6. 生成模式和绑定代码，以及任务扩展派发。

生成器不复制算法源码，也不实现 Agent 的业务函数。它只生成声明、表、枚举和
绑定关系。输出包括：

- `config/task_algorithm_selection.generated.json`
- `include/AcModeTables.generated.h`
- `src/AcModeTables.generated.c`
- `include/AcModeBindings.generated.h`
- `src/AcModeBindings.generated.c`
- `include/AcConditionGates.generated.h`
- `src/AcConditionGates.generated.c`
- `include/AcTaskExtensions.generated.h`
- `src/AcTaskExtensions.generated.c`

后两组文件在未声明 `condition_gates` / `task_extensions` 时是空表与空操作，
因此三模式示例与既有任务的运行行为不变。

## 2. 物化器做什么

入口：

```sh
python3 tools/materialize_corelib.py \
  --corelib-root ../GNC_Corelib \
  --selection config/task_algorithm_selection.generated.json \
  --output TaskAlgorithms \
  --prune
```

物化器读取生成器产出的 selection，而不是重新解释任务模式。它执行：

1. 校验 selection 中记录的 Corelib 源码和头文件；
2. 校验源码哈希，防止上游文件被替换；
3. 解析头文件 include 闭包；
4. 将 canonical 算法源码、头文件和必要的内部依赖复制到 `TaskAlgorithms/`；
5. 生成构建清单、Makefile 片段和来源哈希。

物化器不生成控制逻辑，也不修改手写代码。它只把生成器选择的 Corelib 算法变成
模板可编译的本地派生副本。输出包括：

- `TaskAlgorithms/include/gnc/**/*.h`
- `TaskAlgorithms/src/**/*.c`
- `TaskAlgorithms/TASK_ALGORITHM_BUILD.json`
- `TaskAlgorithms/CORELIB_DERIVATION.json`
- `TaskAlgorithms/build/task_algorithms.mk`

## 3. 42 构建做什么

入口：

```sh
python3 tools/build_42_template.py --42-root ../42 --headless \
  --jobs 4 --force-rebuild
```

默认情况下，构建脚本先运行生成器，再运行物化器，然后调用 42 Makefile。编译器
最终链接以下来源：

- 42 仿真源码和 Kit；
- `src/` 中的模板手写阶段和适配器；
- `src/*.generated.c` 中的生成表；
- `TaskAlgorithms/src/**` 中物化的 Corelib canonical 算法。

运行时调用顺序是：

```text
42 -> AcFswManager
   -> 手写阶段与适配
   -> 生成模式表和算法绑定
   -> TaskAlgorithms canonical 算法
```

## 4. Agent 新增功能放在哪一步

| Agent 要做的修改 | 应该修改的位置 | 相对 generate 的顺序 |
| --- | --- | --- |
| 改模式、迁移、阈值、参数 | `config/work_mode_table.json`、`algorithm_parameters.json` | generate 之前 |
| 把现有 Corelib 算法加入运行闭包 | `config/algorithm_call_table.json` 或 `runtime_algorithm_ids` | generate 之前 |
| 新增 Corelib 算法的运行时调用 | `src/AcControlLawManager.c`、`AcDeterminationPolicy.c` 等适配文件 | materialize 之后 |
| 新增任务条件、模式动作或制导策略 | 对应 `*TaskExtension` 或手写阶段 | generate 之后 |
| 新增 Corelib 之外的算法 | `src/` 或 `task/` 中的手写模块 | 与 generate 无直接关系，build 之前 |
| 新增配置字段或新的自动生成语义 | 先改生成器，再改 JSON | 生成器改动必须在 generate 之前 |
| 新增任务源码模块 | `task/` 和 `build/task_sources.mk` | build 之前 |

推荐顺序：

1. 先判断需求是否能由现有模式、参数和 Corelib canonical API 表达；
2. 需要进入算法闭包的内容先改 JSON；
3. 运行生成器；
4. 运行物化器；
5. 在 `src/` 中实现运行时分派、typed I/O 适配或 `*TaskExtension`；
6. 构建、单元测试和 42 参考运行；
7. 根据性能结果只修改参数或手写控制逻辑，再重复构建。

核心原则：JSON 和 Corelib 选择属于 generate 之前；Agent 的新增实现、适配和
扩展属于 generate/materialize 之后。不要修改 `*.generated.*` 或
`TaskAlgorithms/`，下一次生成会覆盖它们。
