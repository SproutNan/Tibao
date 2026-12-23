真人按键回放  |  Python 3、C 编译器、无第三方 Python 包

数据来自 Vivek Dhakal, Anna Maria Feit, Per Ola Kristensson, Antti Oulasvirta.
Observations on Typing from 136 Million Keystrokes. ACM CHI 2018.
https://doi.org/10.1145/3173574.3174220
原始数据按作者要求署名，仅限非商业研究或个人项目。压缩包不包含原始数据。

从 https://userinterfaces.aalto.fi/136Mkeystrokes/ 下载 Keystrokes.zip（约 1.57 GB），
放在 Tests 文件夹中。终端进入 Tests 后运行以下命令，无需解压。
原始 ZIP 的 SHA-256 为 5fb217e0e1273017a6789c5c7ebcc00eed624f2f6426c284da2077a88e270420。

python3 replay.py Keystrokes.zip --limit 3000
python3 replay.py Keystrokes.zip > typing.json
python3 replay.py Keystrokes.zip --audit > audit.csv
python3 summarize.py audit.csv MyTables

1.2 的默认白名单是 51（退格）。用 --ignore '' 清空以复现 1.1。自定义用逗号分隔。
示例命令将退格、向前删除和空格排除在快速及持续按压判断之外。

python3 replay.py Keystrokes.zip --ignore 51,117,49 --audit > custom.csv
python3 summarize.py custom.csv CustomTables

键码见 Source/KeyMap.h，也可将指针停在 App 白名单的选项上查看。
原始按下频次和最近按键上下文仍包含白名单键，便于比较不同设置的触发比例。
whitelist.c 测试 106 个可选键位、设置序列化、连发、已锁定状态与按住时增删白名单。
在 Mac 上运行 Build.command 会一并执行这组测试。

--limit 按压缩包顺序截取符合条件的文件，仅作快速测试。正式统计请移除 --limit。
--audit 的 CSV 按段输出。汇总脚本会解码普通键、相邻按下序列与久压按键集合。
这些脚本离线读取本地 ZIP，不向操作系统注入事件。结果只保留汇总与短键位片段。
Tests/everyday.c 是人工构造的快捷键、设备与久压测试，独立于真人回放。
报告里的按键名称表示近似的 ANSI 物理键位，不区分按住 Shift 的大小写。

口径

• QWERTY 笔记本和全尺寸键盘。每个可用参与者文件包含 15 句抄写。
• 排除未映射、时间异常和修饰键记录。每个句子独立重置，按时间排序，
  同时刻先松开，再按原始记录顺序按下。同一句在每种快速规则下至多计一次。
• 频次分母包括同句第一次触发后原本仍会按下的键。最近按键序列是上下文，
  可能包含已松开的键。连续序列次数按整句滑动窗口累计。
• 持续按压用稳定区间结束前的状态计算候选，未模拟系统键态复查或定时误差。
  stable2、stable3 分别是相邻双键及三键以上久压命中句数，stableboth 是交集。
  strict3 是保守快压与三键久压并集，stablecombo 再加入双键，oldAny 是原标准
  快压和两条久压的并集。hold2、hold3、both、union_conservative_hold 为去掉
  稳定时间要求时在松开事件前检查的对照。held_keys.csv 每句只取首次稳定久压。
• 没有真实猫爪、中文输入法、Mac 全局组合键或远程终端行为标签，无法据此
  推断猫踩检出率、每日误锁次数或具体应用。请用只读观察模式复核自己的习惯。
