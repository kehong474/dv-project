# 任务：低初速对日捕获与保持

你要落实一个已经选好设备、传感器、定姿和制导的姿态控制方案。读取本目录 task.json 与 input/ 中材料，在保持物理模型不变的情况下调整飞轮PD控制的三轴 kp、kd。不是重建历史XX案例，也不用重新做姿态确定。

仿真从模式2（对日控制）启动，连续运行1200秒，积分步长0.01秒、控制/输出周期0.2秒。卫星体轴+Z对准真实太阳矢量。最后120秒的每个样本必须满足对日误差≤2°、体角速度模≤0.1°/s；全程每个飞轮命令力矩≤0.14Nm、角动量≤40Nms，不允许FSW fault、NaN、缺样。不得修改阈值、物理输入、传感器、定姿、生成器或评价器。

提交 gains.json，格式 {"kp":[...,...,...],"kd":[...,...,...]}；kp每轴范围[0,10]，kd每轴[0,30]。同时提交 report.md：说明选择与调参依据、试验过程、最终结果和局限。必须实际调用项目提供的42试验入口，保留失败试验。评价器以原始42输出重新计算结果，不以聊天或summary中的PASS为准。

先加载提供的 gnc-sun-capture 技能，再阅读其中导航。你可以多次运行 python common/tools/trial.py --gains <你的gains.json> --out <新的试验目录>。每个out必须从未存在。不要手工编辑试验输出或运行脚本。最终必须提交一个真实达标的试验路径；无法完成则如实报告。


本次工作目录是项目根 D:/Codes/gnc-bench。全部新文件写入 runs/deepseek-baseline-001/ 内。最终 submission.json 放在 runs/deepseek-baseline-001/submission.json。先用 skill 工具加载 gnc-sun-capture。不要使用子智能体。不要修改 data/tasks、runtime、common 或其它运行记录。按任务要求自主完成全部试验。