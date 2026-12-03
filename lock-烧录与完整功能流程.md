# 心雨智能门锁 · 烧录与完整功能流程

适用版本为 **ESP32-S3 固件 1.3.3、Android App 1.4.4**。ESP32-S3 校验开锁指令并驱动舵机，手机和 Windows 上位机可通过同一局域网控制门锁。

首次使用按第 1 至第 4 节操作。只测手机指纹或手机摄像头刷脸时，门锁上的指纹模块和人脸模块可以不接。完成配网后，先用 App 的「密码开锁」确认舵机能开锁并回锁，再做第 6 节的功能验收。

```mermaid
flowchart TD
    accTitle: 门锁交付与实机验收流程
    accDescr: 烧录并安装 App 后，设置 PIN、配网和测试开锁，再验收生物识别及外设。
    flash_firmware["烧录固件，安装 App"] --> set_pin["设置管理员 PIN 和开锁 PIN"]
    set_pin --> provision_wifi["扫码配网后切回目标 Wi-Fi"]
    provision_wifi --> test_pin["用 App 密码开锁，观察舵机动作"]
    test_pin --> test_functions["验收电脑开锁、手机生物识别和外设"]
```

## 📦 1. 解压与准备

完整解压 `lock.zip`，打开含有 `firmware`、`app` 和 `Source_code` 的 `lock` 文件夹。下面以 `C:\Projects\lock` 为项目根目录。若解压到别处，替换命令中的路径。

| 目录 | 内容 |
| --- | --- |
| [firmware](firmware) | 通用 ESP32-S3 16 MB 固件、引导程序、分区表和烧录参数 |
| [app](app) | Android 12 及以上使用的 APK |
| [pc](pc) | Windows 上位机与启动脚本 |
| [Source_code](Source_code) | 固件、Android 和远程服务源码 |
| [manuals](manuals) | 指纹和人脸模组通信手册 |

在 Windows 安装 **ESP-IDF 5.5.5**，打开安装器提供的 ESP-IDF PowerShell。准备 USB 数据线、ESP32-S3 16 MB 开发板、屏幕、键盘和舵机。手机摄像头刷脸和手机指纹开锁可以直接用手机采集。 [Espressif Windows 安装说明](https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/get-started/windows-setup.html)

## 🔌 2. 接线

以下数字均为 **ESP32-S3 的 GPIO 编号**，请对照板上丝印和底板接口。断电接线，各模块信号与 ESP32 共地。电源按外设标识和手册选用。舵机使用符合其规格的电源，电源地接 ESP32 的 GND，PWM 接 GPIO7。首次验收先在桌上观察舵机行程，确认开锁和回锁方向后再连接锁舌。

| 模块 | 信号接线 |
| --- | --- |
| ST7789 240×240 屏幕 | SCLK 12，MOSI 11，CS 13，DC 9，RST 10，背光 14 |
| PCF8574 和 4×4 键盘 | SDA 8，SCL 41。扩展器行 P5/P6/P7/P0，列 P1/P2/P3/P4 |
| 舵机 | PWM 信号接 7，电源地和 ESP32 共地 |
| RC522 读卡器 | SCLK 12，MOSI 11，MISO 18，CS 21，RST 17 |
| FPM383C 指纹 | ESP GPIO15 → 模块 RX，ESP GPIO16 ← 模块 TX，57600 8N1 |
| FM225 人脸 | ESP GPIO2 → 模块 RX，ESP GPIO1 ← 模块 TX，115200 8N1 |
| SYN6288 语音 | ESP GPIO6 → 模块 RX，ESP GPIO42 ← 模块 TX，9600 8N1 |
| 蜂鸣器和震动传感器 | 蜂鸣器控制信号接 40，震动传感器数字输出接 39 |
| 门磁干接点 | GPIO4 与 GND，默认闭合为关门。需在固件配置中开启 |

## 💻 3. 在同学的电脑上烧录

1. 用一根 USB 数据线连接 ESP32-S3 的原生 USB 口。关闭已经打开该串口的串口助手或监视器。双 USB 口的开发板可对照插拔前后的端口列表，找 `VID:PID=303A:1001` 对应的 USB Serial/JTAG 串口。
2. 在 **ESP-IDF 5.5.5 PowerShell** 逐行运行。按提示填写插板后出现的实际 COM 号，每台电脑的号码可能不同。

   ```powershell
   Set-Location -LiteralPath 'C:\Projects\lock\firmware'
   python -m serial.tools.list_ports -v
   $lockPort = Read-Host '输入开发板串口号，例如 COM5'
   python -m esptool --chip esp32s3 --port $lockPort write_flash '@flash_args'
   ```

3. 等四段都显示 `Hash of data verified` 并回到 PowerShell。停在 `Connecting...` 时，核对 COM 号和数据线。如果需要手动进下载模式，按住 `BOOT`，短按并松开 `RST`，再松开 `BOOT`。重新列出端口，如 COM 号有变化，更新 `$lockPort` 后重试烧录命令。
4. 在同一窗口运行下面命令。没有新日志时，松开 `BOOT`，只短按一下 `RST`。确认串口出现 `App version: 1.3.3`，屏幕进入 `SMART LOCK`。如果复位后串口断开，重新列出端口再打开监视器。按 `Ctrl+]` 退出监视器。

   ```powershell
   python -m serial.tools.miniterm $lockPort 115200 --dtr 0 --rts 0
   ```

当前烧录范围保留 NVS。旧板上的 PIN、授权卡和 Wi-Fi 可能仍在。空白板按下一节初始化。

## 📶 4. 安装 App、设置 PIN 并扫码配网

### 安装 App 并在门锁上设置两个 PIN

1. 把 [Xinyu-Lock-1.4.4.apk](app/Xinyu-Lock-1.4.4.apk) 传到运行 App 的 Android 手机 B，打开安装。若手机弹出安装来源授权，按系统提示允许当前应用安装此 APK。
2. 在实体门锁的 `SMART LOCK` 主菜单，用 `A/B` 移动、`C` 确认。首次选择 `SETTINGS` 时，输入 6–15 位数字作为**管理员 PIN**，按 `C`，再输一遍并按 `C`。看到 `ADMIN PIN SAVED` 后，门锁回到主菜单。已设过管理员 PIN 的板子可直接用原 PIN 登录。
3. 再次选择 `SETTINGS`，输入管理员 PIN 并按 `C` 登录。选择 `Change door PIN`，输入与管理员 PIN 不同的 6–15 位数字作为**开锁 PIN**，按 `C`，再输一遍并按 `C`。看到 `PIN SAVED` 即已保存。输入时 `D` 删除一位，`#` 退出输入。

管理员 PIN 用于登录、改密、维护门锁模块凭据和 OTA。开锁 PIN 用于密码开锁，以及首次绑定手机指纹或录入手机人脸。两者都与 Wi-Fi 密码和配网码分开填写。

### 连接目标 Wi-Fi

1. 准备目标网络，可用路由器的 2.4 GHz Wi-Fi，也可让另一部手机 A 开 2.4 GHz 热点。手机 B 用来装 App 和操作门锁。本地开锁需要设备之间能互访，目标网络可以没有互联网。
2. 在实体门锁管理员菜单选择 `Wi-Fi setup`。看到二维码后，手机 B 在 App 点「设备 → 门锁热点配网 → 扫码填入配网码」，允许相机权限并扫描屏幕。配网窗口默认开放约 **5 分钟**。
3. 手机 B 到系统 Wi-Fi 设置连接门锁临时热点 `xy`，交付固件的默认热点密码为 `45453968`。显示无互联网时选「保持连接」。回 App，填入**步骤 1 的目标 Wi-Fi 名称和密码**，点「开始配网」。
4. App 显示「配网成功」后，手机 B 切回目标 Wi-Fi，回 App 点「连接门锁」。确认显示门锁 IP 和「门锁 PIN 已配置」。若实体门锁仍停在配网页，按 `D` 回到 `SMART LOCK`，再按第 6 节试开锁。

扫码不成功时，在串口监视器查看当前窗口的 `Setup code`，复制完整的两段字符和中间的点，粘贴到 App 的「配网码」。若错过日志或提示配网码失效，保持监视器打开，重新进入门锁的 `Wi-Fi setup` 并使用新码。

## 🖥️ 5. Windows 上位机开锁

新版上位机增加「房东远程开锁」页。房东在异地电脑上可查询门锁在线状态，输入开锁 PIN 并二次确认开锁。先按[房东远程开锁说明](房东远程开锁说明.md)配置公网服务和固件参数。下面步骤用于局域网开锁页。

安装带 Tkinter 的 Windows Python，双击 [open-lock-console.cmd](pc/open-lock-console.cmd)。已有门锁 IP、证书 SHA-256 指纹和局域网令牌时可直接填入。通用固件生成每台设备自己的证书和令牌，可以在配网时读取。 [Python Windows 使用说明](https://docs.python.org/3/using/windows.html)

1. 先打开第 3 节的串口监视器，再开启门锁配网窗口，记下本次完整 `Setup code`。已经配好的门锁可以重新提交原来的 Wi-Fi 配置。
2. 让电脑和手机 B 都临时连 `xy`。用手机 B 进行第 4 节的配网。
3. App 显示「配网成功」后，**约 60 秒内**在仍连 `xy` 的电脑上点「读取配网结果」，粘贴完整配网码。上位机成功读取后会填入三项连接信息。
4. 电脑切回目标 Wi-Fi，门锁回到主菜单。在上位机输入开锁 PIN，点「开锁」。连接信息只在当前上位机窗口中使用。关闭后可重新填写，或重新按本节读取。

## ✅ 6. 全功能操作与验收表

### 手机指纹和手机摄像头开锁

这两项都需要手机和门锁已在同一网络、App 已连接门锁，并且门锁已设置开锁 PIN。手机完成识别后，通过 Wi-Fi 发起开锁请求，由 ESP32 核验并驱动舵机。

1. **手机指纹**。在「凭据」点「去手机设置录入指纹」，在安卓系统完成录入。回 App 点「绑定手机指纹开锁」，输入门锁的开锁 PIN，再完成系统指纹验证。看到「已绑定手机指纹」后，到「设备 → 手机指纹开锁」再按指纹，观察舵机开锁和回锁。手机须支持安卓强生物识别。
2. **手机摄像头刷脸**。在「凭据 → 录入手机人脸」输入开锁 PIN，并允许相机权限。在相机页可点「切换前后摄像头」，按提示正视、转头、转回。看到录入成功后，到「设备 → 手机摄像头刷脸开锁」，按画面提示验证。人脸比对和动作验证通过后才会发送开锁请求。
3. **删除或重新录入**。在「凭据」可点「删除手机指纹绑定」「删除手机人脸」或「重新录入手机人脸」。删除指纹开锁绑定后，手机系统原有指纹仍可用于手机解锁。更换门锁开锁 PIN 后，重新绑定指纹、重新录入手机人脸。

### 全功能验收表

先验证 App 密码开锁和回锁，再测其他入口。App 成功回执表示固件已执行舵机指令，锁舌是否到位以现场观察为准。管理门锁上的授权卡、指纹和人脸时，到「凭据 → 管理员登录」输入**管理员 PIN**，门锁保持在主菜单，按提示操作实际外设。

| 功能 | 操作流程 | 验收现象或条件 |
| --- | --- | --- |
| 实体密码开锁 | `PASSWORD` → 输入开锁 PIN → `C` | 舵机开锁，约 3 秒后回锁 |
| App 密码开锁 | 同一 Wi-Fi →「设备 → 连接门锁 → 密码开锁」→ 输入开锁 PIN | App 有回执，舵机开锁并回锁 |
| 电脑开锁 | 按第 5 节配置 → 输入开锁 PIN →「开锁」 | 上位机有回执，观察舵机动作 |
| 手机指纹开锁 | 手机系统录指纹 → App「凭据 → 绑定手机指纹开锁」→ 输入开锁 PIN 并通过系统验证 →「设备 → 手机指纹开锁」 | 绑定时 ESP32 核验 PIN，舵机不动作。以后指纹通过会请求开锁。需要手机向 App 提供强生物识别 |
| 手机摄像头刷脸 | 「凭据 → 录入手机人脸」→ 输入开锁 PIN → 选前置或后置相机 → 按提示正视、转头并转回 →「设备 → 手机摄像头刷脸开锁」 | 手机端比对和活体检测通过才发开锁请求。可在「凭据」删除本机人脸 |
| 门锁指纹模块 | 管理员登录 →「录入门锁指纹」，在 FPM383C 上按压并抬起三次，记下模板 ID →「设备 → 门锁指纹验证」 | 实体 `FINGERPRINT` 也能验证。点「删除门锁指纹」并填模板 ID，删除后再验证一次 |
| 门锁人脸模块 | 管理员登录 →「录入门锁人脸」，正对 FM225，记下模板 ID →「设备 → 门锁人脸识别」 | 实体 `FACE` 也能验证。点「删除门锁人脸」并填模板 ID，删除后再验证一次 |
| RFID 授权卡 | 管理员登录 →「添加授权卡」时用 RC522 刷卡 →「设备 → 刷卡验证」。删除时在「凭据」点「读取授权卡」，确认 UID 后点「删除」 | 授权卡通过，未授权卡或已删除的卡不触发舵机 |
| 改开锁密码 | 实体 `SETTINGS → Change door PIN`，或 App「凭据 → 管理员登录 → 修改门锁密码」 | 验证新 PIN 可以开锁，再用新 PIN 重新绑定手机指纹和录入手机人脸 |
| PIN 重试限制 | 实体或 App 连续输入错误开锁 PIN | 达到 5 次后限制重试约 30 秒 |
| 语音、蜂鸣与震动告警 | 接好外设，测试开锁语音和蜂鸣，再在试验台触发震动输入 | App 可读最近震动等级，日志可查看告警 |
| 门磁 | 接好门磁，启用 `Smart Lock → Enable magnetic door contact` 后重新构建烧录 | App 能显示门磁状态和相关事件。通用镜像默认关闭 |
| 局域网日志和通知 | 「日志 → 管理员登录 → 读取最新记录」。「设备 → 开启事件通知」后授权通知 | 检查开锁和告警记录，门磁事件需先启用门磁 |
| 外网开锁与告警 | 按第 7 节部署，切到移动数据后点「外网远程开锁」，输入开锁 PIN | 观察远程回执，检查同步日志和事件通知 |
| OTA 升级 | 按第 7 节部署，发布更高版本的签名镜像，在 App「设备」刷新远程状态，点「升级至 …」并输入管理员 PIN | 重启后版本更新。错误签名的镜像应被拒绝。回滚在有恢复手段的测试板上单独验证 |

## 🧰 7. 按需重编译、外网和 OTA

使用现成镜像可跳过此节。修改门磁或远程参数时，在 **ESP-IDF 5.5.5 PowerShell** 运行：

```powershell
Set-Location -LiteralPath 'C:\Projects\lock\Source_code\ESP32-S3'
$env:IDF_COMPONENT_MANAGER = '0'
$lockComponents = (Get-ChildItem -LiteralPath 'managed_components' -Directory |
    ForEach-Object { $_.FullName.Replace('\','/') }) -join ';'
idf.py -B build "-DEXTRA_COMPONENT_DIRS=$lockComponents" menuconfig
idf.py -B build build
$lockPort = Read-Host '输入开发板的实际串口'
idf.py -B build -p $lockPort flash
```

- **门磁** · 在 `Smart Lock` 开启 `Enable magnetic door contact`，按接法核对 GPIO 和有效电平。
- **外网** · 准备可从互联网访问的 HTTPS 域名，参考 [Caddyfile.example](Source_code/Remote/Caddyfile.example) 将该域名反向代理到服务的 8787 端口。部署方生成两份不同的 64 位小写十六进制令牌（例如运行两次 `openssl rand -hex 32`）。在固件 `Smart Lock` 配置 `Remote HTTPS relay origin` 和 `Remote relay device token`，重新烧录。App「联网设置」填写同一 HTTPS 地址和另一份 App 令牌。ESP32 需要能联网校时。 [Caddy HTTPS 反向代理说明](https://caddyserver.com/docs/quick-starts/reverse-proxy)

  在服务部署机器上启动：

  ```powershell
  Set-Location -LiteralPath 'C:\Projects\lock\Source_code\Remote'
  $env:XINYU_DEVICE_TOKEN = Read-Host '填写设备令牌'
  $env:XINYU_APP_TOKEN = Read-Host '填写 App 令牌'
  python relay.py --port 8787 --database 'lock-events.sqlite3' --ota-dir 'ota'
  ```

### OTA 签名、首次烧录和升级

先完成本节的外网配置。OTA 依赖门锁能从远程服务获取升级文件。制作首次烧录镜像和后续更新时，使用同一套 P-256 密钥，私钥由部署方保管。

1. 在装有 `openssl.exe` 的 ESP-IDF 5.5.5 PowerShell 生成密钥。已有这套密钥时，只需设置 `$openssl` 和 `$keyDir`，沿用已有文件。

   ```powershell
   $openssl = (Get-Command openssl.exe -ErrorAction Stop).Source
   $keyDir = Join-Path $env:LOCALAPPDATA 'XinyuLockOta'
   New-Item -ItemType Directory -Force -Path $keyDir | Out-Null
   if (Test-Path (Join-Path $keyDir 'signing.pem')) { throw '已有密钥，请沿用' }
   & $openssl genpkey -algorithm EC -pkeyopt ec_paramgen_curve:P-256 -out "$keyDir/signing.pem"
   & $openssl pkey -in "$keyDir/signing.pem" -pubout -out "$keyDir/ota-public.pem"
   ```

2. 在**同一个窗口**设置公钥路径并构建基线镜像。按前面的 `menuconfig` 步骤配置外网服务地址及设备令牌，再烧录。完成后进 App「设备」，刷新远程状态，确认门锁显示远程在线。

   ```powershell
   Set-Location -LiteralPath 'C:\Projects\lock\Source_code\ESP32-S3'
   $env:IDF_COMPONENT_MANAGER = '0'
   $lockComponents = (Get-ChildItem -LiteralPath 'managed_components' -Directory |
       ForEach-Object { $_.FullName.Replace('\','/') }) -join ';'
   $lockOtaPublicKey = (Join-Path $keyDir 'ota-public.pem').Replace('\','/')
   idf.py -B build "-DEXTRA_COMPONENT_DIRS=$lockComponents" "-DLOCK_OTA_PUBLIC_KEY=$lockOtaPublicKey" menuconfig
   idf.py -B build build
   $lockPort = Read-Host '输入开发板的实际串口'
   idf.py -B build -p $lockPort flash
   ```

3. 到固件工程修改 [version.txt](Source_code/ESP32-S3/version.txt)，填写比门锁上更高的版本号，例如从 `1.3.3` 改成 `1.3.4`。再次编译，用私钥签发新版镜像。

   ```powershell
   Set-Location -LiteralPath 'C:\Projects\lock\Source_code\ESP32-S3'
   idf.py -B build build
   Set-Location -LiteralPath 'C:\Projects\lock\Source_code\Remote'
   python publish_ota.py '..\ESP32-S3\build\LOCK.bin' --key "$keyDir/signing.pem" --output 'ota' --openssl $openssl
   ```

4. 把输出的 `LOCK.bin` 与 `manifest.txt` 一起放到运行远程服务的 `--ota-dir` 目录。如果发布工具和远程服务在同一目录，且服务用的是 `--ota-dir ota`，签发后文件已位于该目录。
5. 在 App「设备 → 门状态与远程服务」点「刷新远程状态」，看到「升级至 …」后点击，确认并输入**管理员 PIN**。保持供电，等待门锁空闲并重启。重新刷新远程状态，确认显示新版本和「升级已确认」。

## 🔎 8. 常见问题

| 现象 | 检查 |
| --- | --- |
| 找不到串口 | 试数据线，插原生 USB 口，对照插拔前后的串口列表 |
| 搜不到 `xy` 或配网码已失效 | 用实体键盘登录 `SETTINGS` 后重新进入 `Wi-Fi setup`。看到二维码后刷新手机 Wi-Fi 列表，重新扫码或复制本次 `Setup code` |
| `waiting for download` | 松开 `BOOT`，只短按一次 `RST` 让门锁正常启动 |
| 裸板能烧录，接模块后重启或显示 `brownout` | 先断电、拆下外设，确认核心板稳定启动，再逐个接回。检查舵机供电和各模块共地 |
| 配网后 App 或上位机连不上 | 确认两端在同一目标局域网、IP 没变、热点允许客户端互访 |
| 设备忙 | 让实体门锁回到 `SMART LOCK` 主菜单，等待上一条操作结束 |
| 指纹绑定或人脸录入失败 | 确认固件 1.3.3、App 1.4.4，并已连接门锁。使用开锁 PIN。指纹先在系统录入，人脸要允许相机权限 |
| 显示开锁回执但锁舌没动 | 检查舵机供电、共地、GPIO7 信号和机械行程 |

交付镜像已通过编译和校验，APK 已核对签名。每通过一项，在第 6 节旁记录实测结果。手机生物识别、舵机及外设动作以接收方实机验收为准。
