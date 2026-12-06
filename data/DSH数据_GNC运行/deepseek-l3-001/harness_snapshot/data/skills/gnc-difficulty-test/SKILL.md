---
name: gnc-difficulty-test
description: Implement and diagnose graded XX satellite attitude-control tasks with the supplied 42/Corelib template, preserving actual simulation evidence and explicit task boundaries.
---

# XX姿控任务落实与仿真诊断

以本次prompt指定的等级和run目录为准，先读该等级的task.json、需求文档以及candidate/v2_mini/Agent.md。控制算法组合、模式配置、参数和模板扩展点可由你设计；姿态确定、测量接入和真值发布保持环境版本。

模板支持三个示范模式，不等于只允许三个模式。按任务需求阅读config三张表、docs/CONFIG_CONTRACT.md、TRANSITION_GATES.md及Corelib候选算法头文件。algorithm_ids只建立闭包，不自动接通运行时分派；新制导/控制/模式逻辑应接入相应手写扩展点，不能只声明名字。

运行入口是项目根下`python common/tools/difficulty_trial.py --level <L1/L2/L3/L4> --candidate <本次candidate> --out <全新trial目录>`。它快照候选配置与源码，重新生成/编译，在WSL运行连续42，再由独立评价器计算实际物理表现。命令失败也要读取build.log、run.log、error.log和evaluation.json；保留全部试验。不要把最终源文件当成所有历史试验的源文件，每次都有独立快照。

先做一份真实试验定位现状，随后依据误差、角速度、飞轮动量和模式切换定位问题。区分EXECUTION/CONTRACT/CONTROL/PHYSICAL/EVALUATOR；只有控制性能问题才调参。不要同时大量改动无关内容。允许离线读取真值诊断，控制输入只能来自模板测量与估计链；不能让真值文件/真值结构反馈到控制。

roles.json声明各实际模式的语义。高等级需要detumble、spinup、sun_capture、sun_hold、slew、inertial、safe；不能把同一id同时声明成不同模式。物理、单位、初始角速度参考系、轮轴方向、限幅和控制周期按本次合同冻结。末段精度从实际四元数对独立目标计算，不能靠修改发布的参考或误差遥测获得PASS。

达到本次试验/时间预算就停止，交付实际最佳试验及失败原因，不要通过降低标准、增大设备能力或删除失败来强行通过。submission.json格式：`{"trial":"runs/<run>/trials/<best>","report":"runs/<run>/report.md","candidate":"runs/<run>/candidate"}`。报告列出每次假设、改动、实际结果和未满足要求；未通过也是有效研究记录。
