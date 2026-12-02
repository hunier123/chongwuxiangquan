# 02 代码与电路仿真

本目录存放 PETCollar 的 Wokwi 固件、电路连接、原理图与完整演示录屏。

## 文件

- `sketch.ino`：ESP32 固件。虚拟 GPS 生成 NMEA；双 NTC 采集体表/环境温度；LCD2004 显示；蜂鸣器/LED 告警；HTTP 上报。
- `diagram.json`：Wokwi 电路连接（ESP32 DevKit C V4 + 双 NTC + LCD2004 + 蜂鸣器 + LED + 4 按键 + 电位器）。
- `电路原理图.pdf`：Wokwi 接线原理图，模块级，非 PCB 器件图。
- `电路仿真视频.mp4`：完整演示录屏，现场网络不稳定时可作为备用。

## 在线运行

- Wokwi 工程：https://wokwi.com/projects/480649358452265985
- 手机看板：https://hunier123.github.io/chongwuxiangquan/
- ntfy topic：`petcollar-demo-chongwuxiangquan`

## 引脚

| 功能 | 连接 |
|---|---|
| 体表 NTC | GPIO34 |
| 环境 NTC | GPIO35 |
| LCD2004 | RS13 / E12 / D4 14 / D5 18 / D6 19 / D7 23；VDD、A 5 V；VSS、V0、RW、K GND |
| 蜂鸣器 | GPIO25 |
| LED | GPIO2（220 Ω 限流） |
| 仿真快捷键 O/I/M/S | GPIO32 / 33 / 26 / 27 |
| 电池模拟电位器 | VN / GPIO39 |
| GPS | 代码生成 NMEA，不接 NEO-6M |

> 说明：Wokwi 是功能级验证，不验证 GPS 射频/天线/冷启动、电池放电曲线、充电/升压效率和防水跌落。
