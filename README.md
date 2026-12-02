# PETCollar 智能宠物项圈

PETCollar 是面向城市养宠家庭的智能硬件作品，把 **GPS/电子围栏、双路测温、一键 SOS、手机看板** 集成到一枚约 32 g 的项圈中。课程阶段以 ESP32 + Wokwi 完成功能验证，当前为功能原型，不是量产产品。

## 目录

| 目录 | 内容 |
|---|---|
| [01_建模与外观](./01_建模与外观) | Rhino 3D 源文件、结构图、爆炸图、概念图、展板 |
| [02_代码与电路仿真](./02_代码与电路仿真) | Wokwi 固件 `sketch.ino`、`diagram.json`、电路原理图、仿真视频 |
| [03_作品简介与汇报](./03_作品简介与汇报) | 作品简介 Word/PDF、课程答辩 PPT、商业计划书 |
| `index.html` | 手机看板静态页（GitHub Pages） |

## 在线入口

- 手机看板：https://hunier123.github.io/chongwuxiangquan/
- Wokwi 仿真：https://wokwi.com/projects/480649358452265985
- GitHub 仓库：https://github.com/hunier123/chongwuxiangquan

## 关键参数

- 主机尺寸 54 × 20 × 34 mm，整机约 32 g，适用颈围 24–36 cm
- 电子围栏默认 100 m；越界 > R+10 m 报警，回到 < R−10 m 解除
- 状态刷新约 8 s；体表 NTC 39.5 ℃ 预警 / 39.0 ℃ 解除；环境 NTC 32 ℃ 提示
- 供电 1200 mAh；Wokwi 用 10 kΩ 电位器模拟电池，用代码生成 NMEA 模拟 GPS

## 说明

- Wokwi 是功能级验证，不验证 GPS 射频/天线/冷启动、电池放电曲线、充电/升压效率、防水与跌落。
- 作品简介/PPT 中的 39.5 ℃、32 ℃ 是演示阈值，不是医学诊断，不能替代兽医。
- 外观为无实体按键的单屏前盖；Wokwi 的 O/I/M/S 是仿真快捷键，不是外壳按钮。
