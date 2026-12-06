# DSH 轨迹可视化数据说明

本目录为 ARTS1422 Project 3 整理，面向轨迹分析的子集。

## 五个运行

- `deepseek-baseline-001/`：baseline 运行。
- `deepseek-l1-001/` 至 `deepseek-l4-001/`：GNC L1–L4 四个不同任务变体的运行；不是四颗不同卫星。
- 每个目录保留一份 native session；一次 session 内可能有多个 trial，trial 不应计作独立 Agent 轨迹。

## 主要文件

- `native/.../session.v4.jsonl`：脱敏后的 session 事件记录，含消息、工具调用和结果等，是分析 Agent 执行过程的主要输入。
- `events.jsonl`：该运行的事件流；与 native session 的字段和内容关系需在处理前核查，勿默认两者可直接相加。
- `prompt.md`：给 Agent 的任务提示，可用来对照原始目标。
- `task.json`、`requirements.md`、`任务方案_文档正文提取.txt`：部分运行包含的任务参数与需求背景。
- `run.json`：运行元信息、状态、相关路径、trial 和产物等记录。
- `evaluation.json`：评测输出，包括检查项与指标；不能单独视为工程验收。
- `report.md`、`submission.json`：运行形成的报告与提交产物索引。
- `dsh.patch.yml`：本次运行使用的 DSH 配置补丁。
- `candidate/`：部分运行保存的候选代码、配置和其他相关文件。
- `harness_snapshot/`：部分运行保留的运行、评测相关脚本和配置快照，不一定包含完整环境。
- `trials/`：各次 trial 的记录；保留 `manifest.json`、`evaluation.json`、日志及 `design/` 或 `v2_mini/` 中的文本文件，便于检查尝试结果和候选版本。编译二进制已移除。
- `archival_recovery.json`：部分运行的归档恢复记录；具体适用范围以文件内容为准。
- `diagnostics/`、`dev/`、`physics_facts.json` 及 baseline 的若干脚本和检查 JSON：只在部分运行中出现，保存该运行的诊断、开发或检查材料。
- `stderr.log`：运行时标准错误输出；空文件并不证明整个任务无错误。

