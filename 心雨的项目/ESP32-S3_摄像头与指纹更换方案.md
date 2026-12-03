# ESP32-S3 摄像头、指纹与双屏改造方案

核对日期：2026-11-26。当前源码：`C:\Users\m1332\Desktop\xinyu\Lock\Source_code\ESP32-S3`。

本文件保留最初的硬件设计依据。2026-11-26 已建立独立 `firmware-usb-camera` 工程，继续使用原 FPM383C，完成 UVC/MJPEG 预览代码、主机测试及构建；尚未实物验收。当前实现、接线和烧录步骤见 [摄像头版说明](firmware-usb-camera/README-摄像头版.md)，验证结果见 [续作记录](firmware-usb-camera/验证结果-20261126.md)。下文“当前代码”及“待实施”描述对应最初桌面固件基线，请以摄像头版说明为最新状态。

## 当前代码实际占用

| 模块 | 当前 GPIO / 外设 |
|---|---|
| 原 ST7789 菜单屏 | SCK12、MOSI11、CS13、DC9、RST10、BL14；当前分辨率240×240 |
| RC522 | SCK12、MOSI11、MISO18、CS21、RST17；与屏共享SPI2 |
| 指纹 | UART1；主控TX15→模块RX，主控RX16←模块TX；57600；GPIO5触摸定义但未使用 |
| FM225人脸模块 | UART0；主控TX2→模块RX，主控RX1←模块TX；115200 |
| SYN6288语音 | UART2；TX6、RX42 |
| PCF8574键盘 | SDA8、SCL41 |
| 舵机 | GPIO7 |
| 蜂鸣器 | GPIO40 |
| 震动 | GPIO39 |
| 可选门磁 | GPIO4；当前关闭 |
| 当前日志/原生USB | GPIO19 D−、GPIO20 D+；当前控制台USB Serial/JTAG |

N16R8模块的GPIO35/36/37按板内存储保留；GPIO0/3/45/46为启动相关脚，本方案不分配。GPIO48可能连接板载RGB灯，本方案也避开。

当前sdkconfig明确关闭PSRAM：`CONFIG_SPIRAM`和`CONFIG_ESP32S3_SPIRAM_SUPPORT`均未启用。摄像头改造必须先按实际N16R8模块启用、验证PSRAM，并确认启动日志识别的容量。

## 选定的USB摄像头方案

拆除旧FM225，停用其UART0驱动。原GPIO1/2改给预览屏，原生USB改为Host连接摄像头。串口指纹继续使用UART1。

| 新器件端子/功能 | 规划接法 |
|---|---|
| USB摄像头D− | 原生USB的GPIO19，通过正确USB接口/线缆连接 |
| USB摄像头D+ | 原生USB的GPIO20，通过正确USB接口/线缆连接 |
| USB摄像头VBUS | 符合摄像头电流需求的稳压5V，需确认开发板Host供电路径 |
| 摄像头GND | 公共GND |
| 新屏SCL/SCK | GPIO12，与原屏/RC522共用 |
| 新屏SDA/MOSI | GPIO11，与原屏/RC522共用 |
| 新屏CS | GPIO1，原FM225占用，必须先移除旧驱动 |
| 新屏DC | GPIO2，原FM225占用，必须先移除旧驱动 |
| 新屏RES/RST | GPIO38 |
| 新屏BL/BLK控制 | GPIO47；只作为背光控制，实际背光供电依屏幕板规格 |
| 新屏VCC | 根据实物模块规格；不能由ST7789名称推断一定支持5V |
| 新屏GND | 公共GND |
| 新指纹模块RX | GPIO15 |
| 新指纹模块TX | GPIO16 |
| 指纹VCC/触摸电源 | 以最终型号手册为准；本文备选微雪F型为3.3V |
| 指纹GND | 公共GND |
| 调试控制台 | UART0 TX43/RX44；使用板载串口桥前必须确认其连线，否则使用独立USB转3.3V TTL串口 |

静态工具检查本方案26个GPIO分配，没有重复/禁用脚错误；GPIO43/44的串口提示对应本方案刻意预留的调试接口。这不能验证扩展板供电能力或USB接口实物布线。

## USB接入必须满足的条件

1. 摄像头选择明确支持UVC、USB Full-Speed模式和低分辨率MJPEG的型号，优先卖家已有ESP32-S3实测案例的同型号。只标“电脑免驱、1080P、USB2.0”不够。
2. 两个Type-C口不代表两个USB Host。连接USB转串口芯片的口不能直接带摄像头；必须确认原生USB口连接GPIO19/20。
3. 摄像头需要5V VBUS。很多开发板USB口按受电设备设计，并不能自动向摄像头输出5V；先核对电路，不能盲目并接电脑和外部5V。
4. 原生USB Host和当前USB Serial/JTAG共用内部PHY。摄像头工作时，日志改用UART0 TX43/RX44；不能继续指望现有COM26原生USB监视方式同时工作。
5. 第二屏应有独立CS，三设备共SPI2必须统一管理总线和互斥，不能重复初始化总线。先以320×240摄像头图像和低帧率预览为目标，实际刷新率待测。

## 固件分阶段实施

1. 启用并验证PSRAM；菜单、键盘、联网保持可用。
2. 按新指纹协议单独完成通信、录入、匹配、指定ID删除，再接回管理员菜单及App命令。不能只换型号字符串。
3. 移除FM225的UART0初始化，切换控制台；单独验证USB摄像头枚举及MJPEG取帧。
4. 新增第二ST7789驱动及独立显示缓冲，验证240×320屏幕实际分辨率、旋转与偏移，再接JPEG解码显示。
5. 在预览稳定基础上接入本机人脸检测、特征提取、录入/匹配/删除和授权ID判断。普通USB摄像头本身不输出已授权人脸结果。
6. 联合测试Wi-Fi/远程开锁、双屏、RFID、指纹、人脸和舵机，记录真实成功率与响应时间。当前不承诺尚未测得的数据。

如果主要目标是尽快实现本机刷脸，另一条路线是有完整UART录入、识别、删除协议的AI人脸模组，尽量选配套预览屏的成套产品；这与通用UVC摄像头路线不同，需要重新核对型号及视频输出，不能默认UART能实时输出画面到ST7789。

## 指纹采购备选

微雪UART Fingerprint Sensor (F)有公开针序及资料：UART为3.3V TTL，VIN和VT均为3.3V，默认波特率115200；与当前代码57600不同，协议还需核对适配。买对应成套线材，端子依手册，不依颜色。

## 购买前需要补齐

- USB摄像头商品链接、准确型号、MJPEG/Full-Speed及分辨率说明。
- 新屏背面和全部排针丝印，确认CS、供电与240×320规格。
- ESP32开发板准确型号或两个USB口及桥接芯片清晰照片/原理图，用于确认原生USB口和5V供电路径。
- 新指纹模块准确型号及协议手册。

## 官方依据

- ESP32-S3 USB引脚和共用PHY：https://docs.espressif.com/projects/esp-idf/en/latest/esp32s3/api-reference/peripherals/usb_device.html
- 维护中的UVC驱动：https://components.espressif.com/components/espressif/usb_host_uvc
- 官方摄像头LCD预览示例（需移植到本板和SPI屏）：https://github.com/espressif/esp-iot-solution/tree/master/examples/usb/host/usb_camera_lcd_display
- 微雪F型指纹：https://docs.waveshare.com/UART_Fingerprint_Sensor_F
