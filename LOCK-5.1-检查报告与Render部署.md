# LOCK-5.1：检查报告与 Render 部署流程

检查日期：2026-11-19。用户已确认尚未在 Render 创建门锁服务。本次检查没有创建公网服务、没有上传仓库、没有连接真实门锁烧录，也没有执行真实开锁。

## 一、结论

目前已有一套可继续部署和联调的源码、固件、App、Windows 上位机及说明文件。所检查的主流程未发现确定会阻断开锁的代码缺陷，41 项已有回归检查通过；这不等于全部软件不存在任何问题，更不等于全部硬件已经验收成功。

当前通用固件的远程 HTTPS 地址与设备令牌为空。**必须先创建 Render 服务，再把真实地址与设备令牌写入固件配置、重新编译和烧录；仅部署服务器或仅在 App 填地址都不够。**

外置指纹、外置人脸模块的实物型号和兼容性仍待确认。手机指纹、手机摄像头也须在实际手机上完成从录入到舵机动作的验收。

## 二、本次检查结果

| 项目 | 本次结果 | 不能据此推导的结论 |
| --- | --- | --- |
| LOCK-5.1.zip | ZIP 内全部条目 CRC 通过；压缩包 SHA-256 与旁边校验文件一致；内部 6913 条 SHA-256 清单全部匹配 | 文件完整不等于接线和所有功能都正确 |
| 固件构建与镜像 | 使用已有 ESP-IDF 5.5.5 配置实际执行增量构建，退出码 0；版本 1.3.3；构建后四份镜像与 ZIP 交付镜像 SHA-256 全部一致 | 不等于当前手上板子已经烧录这一版 |
| 固件主机回归 | FM225 协议 8 项、门锁状态机 10 项、云事件通知 5 项通过 | 模拟模块不等于真实指纹/摄像头已兼容 |
| 服务器和远程上位机回归 | Python 18 项通过，覆盖在线成功、离线、错误令牌、PIN 拒绝、回执丢失不重复开锁、结果未知、Render 启动与健康检查等 | 本机 HTTP 联调不等于公网 Render TLS 与真实 ESP32 联调 |
| Windows 上位机 | 开发目录与交付目录的客户端、remote_client 语法通过；隐藏窗口构造通过，两个开锁标签页存在 | 没有实际电脑到门锁的物理开锁验证 |
| Android APK | 1.4.4、versionCode 144、cn.xinyu.lock；签名验证通过；要求 Android 12+；原生运行库及三个模型已包含 | 不能保证所有 Android 厂商手机的权限、指纹和相机行为相同 |
| 手机生物识别链路 | 源码具备板端 CHECK_PIN 后绑定/录入、手机认证成功后 UNLOCK_PIN、前后摄像头切换和权限处理 | 尚未完成真实手机录入、真人匹配、切换及驱动舵机的全链路验收 |
| 人脸离线参考图检查 | 现有参考图推理断言通过，模型与当前源码资产一致 | 不属于实际摄像头、真人录入和活体安全能力验收 |
| GPIO 与模块 | 当前总线分配可核对；USB19/20、内存35/36/37未被外设接线占用 | 核心板/扩展板的实际针序、供电能力和欠压故障仍需实测 |
| 物理设备 | 本次端口枚举未返回 COM 设备；未执行硬件控制 | 不能确认当前板子是否插好、烧录成功或能否稳定开锁 |

电脑上位机目前具备局域网 PIN 开锁、配网结果导入和房东远程开锁。完整的管理员凭据增删入口主要在 Android App；不能把 Windows 客户端描述成已经包含全部指纹、人脸、RFID 管理页面。

应用镜像为 1,372,464 字节，4MiB 应用分区剩余约 67%；bootloader 也通过大小检查。当前不能把故障归因为“16MB Flash 不够”。本次构建沿用已保存的通用配置，没有更改真实设备参数或烧录硬件。

Android 的手机指纹和手机摄像头入口主要依赖局域网连接；跨外网使用独立的“外网远程开锁”入口和门锁 PIN。手机系统指纹无法导出并复制到 FPM383C，手机人脸模板也不会自动写入 FM225。

## 三、尚未完成或有明确条件的项目

1. **Render 部署尚未创建。** 当前没有可供检查的真实服务 URL。
2. **门锁中继配置为空。** 实际源码和通用交付配置的 `CONFIG_LOCK_RELAY_URL`、`CONFIG_LOCK_RELAY_TOKEN` 为空。
3. **外置 FPM383C / FM225 未实物验收。** 两个 init 主要配置 UART，没有握手确认模块在线；未接模块也可能初始化成功，然后执行操作时超时。
4. **门磁默认关闭。** 要在 Smart Lock 中启用门磁后重新编译烧录。
5. **舵机无锁舌到位反馈。** 板端成功说明驱动命令执行完成，不等于锁舌实际到位。需要现场观察机械动作。
6. **普通图像摄像头链路尚未实现。** OV2640/OV5640 的预览、抓拍、录像不能直接套用 FM225 串口方案。
7. **当前 Render 默认方案不提供 OTA 发布。** 启动命令未配置 `--ota-dir`，没有部署升级镜像；远程开锁不受影响，但 OTA 需单独配置和验收。
8. **硬件稳定性待验收。** 历史欠压、全外设同时工作、舵机启动电流、断电恢复、掉线恢复都不能靠软件检查宣布解决。

## 四、在 GitHub 准备部署文件

使用同目录的 [Render-门锁远程服务.zip](Render-门锁远程服务.zip)。已经核对小包的 relay.py、render.yaml 与当前源码一致。

1. 解压这个小包。
2. 登录自己的 GitHub，创建一个仓库，例如 `xinyu-lock-relay`，可选择 Private。
3. 在仓库页面选择 Add file → Upload files。
4. 上传解压出来的 `relay.py`、`render.yaml`、`README.md` 和 `.gitignore`，提交保存。
5. 确认 `relay.py` 直接在仓库根目录，**不要上传整个 LOCK-5.1.zip，也不要只上传未解压的部署 ZIP**。

如果选择把完整工程上传到 GitHub，则启动脚本位于 `Source_code/Remote`，Render 的 Root Directory 应填写该路径；下文统一按“小包四文件直接在仓库根目录”操作。

## 五、在 Render 创建服务

打开 [Render Dashboard](https://dashboard.render.com)，选择 New → Web Service，连接刚才的 GitHub 仓库。找不到仓库时，在 GitHub 的 Render 应用授权中允许访问该仓库，再返回刷新。

| Render 字段 | 填写内容 |
| --- | --- |
| Name | `xinyu-lock-relay`，按实际可用名称调整 |
| Branch | 选择保存上述四个文件的分支，通常 main |
| Language / Runtime | Python 3 |
| Root Directory | 留空 |
| Build Command | `python -m py_compile relay.py` |
| Start Command | `python -u relay.py --host 0.0.0.0 --port $PORT --database /tmp/lock-events.sqlite3` |
| Instance Type | Free，用于先测试 |
| Health Check Path | `/healthz` |

服务必须监听 `0.0.0.0` 和 Render 分配的端口，上述命令已经包含。[Render Web Service 官方说明](https://render.com/docs/web-services)

在自己的电脑打开 PowerShell，执行一次生成两份令牌：

```powershell
python -c "import secrets; print('XINYU_DEVICE_TOKEN=' + secrets.token_hex(32)); print('XINYU_APP_TOKEN=' + secrets.token_hex(32))"
```

在 Render 的 Environment 添加同名两项，各复制等号后面的完整值。两份令牌都为 64 位小写十六进制，并且必须不同。自行妥善保存，后续沿用；不要把真实值提交到 GitHub，也不需要发到聊天里。

| 变量 | 使用位置 |
| --- | --- |
| XINYU_DEVICE_TOKEN | Render 环境变量，以及门锁固件的设备令牌 |
| XINYU_APP_TOKEN | Render 环境变量，以及手机/电脑客户端的 App 令牌 |

点击 Create / Deploy Web Service。状态为 Live 后复制真实服务地址，浏览器访问：

```text
https://你的真实服务名.onrender.com/healthz
```

返回 `ok` 表示服务能访问。此服务提供 API，不提供网页管理首页，直接打开根路径不出现控制面板不代表部署失败。`/healthz` 返回 ok 也不代表门锁已经在线。

## 六、填写固件配置并重新烧录

建议把 LOCK-5.1.zip 完整解压到 `C:\Projects\LOCK-5.1`，使用随包的通用源码配置。打开 ESP-IDF 5.5.5 PowerShell：

```powershell
Set-Location -LiteralPath 'C:\Projects\LOCK-5.1\Source_code\ESP32-S3'
$env:IDF_COMPONENT_MANAGER = '0'
$lockComponents = (Get-ChildItem -LiteralPath 'managed_components' -Directory |
    ForEach-Object { $_.FullName.Replace('\','/') }) -join ';'
idf.py -B build "-DEXTRA_COMPONENT_DIRS=$lockComponents" menuconfig
```

进入 Smart Lock，填写：

| 配置项 | 填写值 |
| --- | --- |
| Remote HTTPS relay origin | Render 给出的真实 `https://...onrender.com` 地址，不加 /healthz，末尾不加斜杠 |
| Remote relay device token | 刚才保存的 XINYU_DEVICE_TOKEN |

需要门磁时同时启用 Enable magnetic door contact，并核对 GPIO4、低电平为关门的配置。保存、退出后继续：

```powershell
idf.py -B build build
python -m serial.tools.list_ports -v
$lockPort = Read-Host '输入本次实际开发板串口，例如 COM26'
idf.py -B build -p $lockPort flash
idf.py -B build -p $lockPort monitor
```

不要照抄固定 COM 号；关闭占用该串口的串口助手。monitor 按 Ctrl+] 退出。若卡在 Connecting，按住 BOOT、短按 RST、松开 BOOT，然后重新核对串口。

让门锁连上**能上互联网的 2.4GHz Wi-Fi**；同一局域网测试不要求互联网，但 Render 跨网功能要求门锁和客户端都能访问服务器。设备还需要完成 SNTP 校时以验证公网 HTTPS 证书。保持门锁在主菜单，等待远程上线。

默认的 1.3.3 通用预编译镜像不含你的 Render 地址和令牌；只用旧的 firmware/flash_args 重刷不会自动包含本节新配置。

## 七、配置电脑或手机

### Windows 上位机

1. 打开解压目录的 `pc/open-lock-console.cmd`。
2. 切换“房东远程开锁”页。
3. 填真实 Render HTTPS 服务地址、XINYU_APP_TOKEN。
4. 点击“查询在线状态”，确认门锁远程在线。
5. 输入**门锁开锁 PIN**，确认现场人员身份后点击远程开锁，等待回执，并由现场观察舵机/锁舌。

### Android App

安装 app/Xinyu-Lock-1.4.4.apk，手机需要 Android 12+。在联网设置的外网部分填写同一服务地址和 XINYU_APP_TOKEN。手机切移动数据后，用“外网远程开锁”及门锁 PIN 测试跨网。

局域网的手机指纹、手机摄像头入口继续按原有流程测试。首次手机指纹先在系统设置录入，再在 App 绑定；手机人脸先在 App 录入，授予相机权限并测试前后摄像头切换。修改门锁 PIN 后须重新绑定/录入手机保存的凭据。

## 八、Free 实例限制

Render Free 服务约 15 分钟无入站流量时休眠，下次访问唤醒约需一分钟。门锁正常轮询形成入站流量；如果服务器已休眠，先在浏览器打开 /healthz，等返回 ok，再等待门锁重连并查询在线，最后开锁。[Render Free 官方说明](https://render.com/docs/free)

当前数据库在 /tmp；休眠、重启或重部署可能丢失服务器日志和状态，进程内的待执行指令也不会持久保存。Free 适合先验证流程；持续使用需选择合适实例并配置持久存储。一个实例对应一把门锁，不要扩成多个实例后期待它们共享当前内存状态。

## 九、最终实机验收顺序

| 步骤 | 操作 | 通过条件 |
| --- | --- | --- |
| 1 | 裸核心板联网 | 无非人工重启或欠压，Wi-Fi 稳定 |
| 2 | 逐个接屏幕、键盘、舵机和其他模块 | 信号、电源、共地符合供电图，接入后仍稳定 |
| 3 | 本地密码、手机密码、电脑局域网开锁 | 正确凭据实际开锁并回锁；错误凭据拒绝 |
| 4 | 手机指纹绑定/验证、人脸录入/验证/删除 | 本人通过，未通过/已删除时拒绝，摄像头切换正常 |
| 5 | RFID 增删、外置指纹和人脸 | 型号匹配，录入/匹配/删除/掉电恢复均符合预期 |
| 6 | 语音、蜂鸣、震动、启用后的门磁 | 提示对应操作，开关门状态正确，震动阈值已校准 |
| 7 | Render /healthz 和门锁在线状态 | ok，且上位机查询门锁在线 |
| 8 | 手机切移动数据或电脑换网络远程开锁 | 真实跨网、门锁回执和现场机械动作均成功 |
| 9 | 门锁断网、错误令牌、错误 PIN、服务器重启 | 有明确失败或结果未知提示，不误报成功、不重复开锁 |
| 10 | 多模块同时运行、连续开回锁、断电恢复 | 无欠压/意外重启，凭据与配置保存，记录时长及次数 |

## 十、文件位置

- [完整交付包 LOCK-5.1.zip](LOCK-5.1.zip)
- [交付包校验文件](LOCK-5.1.sha256.txt)
- [Render 小部署包](Render-门锁远程服务.zip)
- [完整使用流程](lock-烧录与完整功能流程.md)
- [44 针接线与供电说明](lock-44针扩展板功能与接线.md)
- [供电标注版图片](lock-44针扩展板-外设接线图-供电标注版.png)
- [固件源码](Lock/Source_code/ESP32-S3)
- [Android 源码](Lock/Source_code/Android)
- [Windows 上位机源码](Lock/lock_console.pyw)
- [远程上位机通信源码](Lock/remote_client.py)
- [Render 服务源码](Lock/Source_code/Remote/relay.py)

本报告依据本次实际文件与检查结果编写。没有以编译、模拟测试或串口初始化成功代替硬件实测。
