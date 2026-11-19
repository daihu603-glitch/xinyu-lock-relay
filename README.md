# Render 部署门锁远程服务

更新日期为 2026-11-18。此部署方式适用于当前单门锁远程服务，以及 App 1.4.4 和新版 Windows 上位机。

## 1. 上传部署包

解压 `Render-门锁远程服务.zip`，把其中的 `relay.py`、`render.yaml` 和 `README.md` 上传到自己的 GitHub 仓库根目录。可以使用私有仓库。此服务使用 Python 标准库。

## 2. 在 Render 创建服务

在 Render 点 `New → Web Service`，连接上述仓库，按下表填写。Render 会给 Web Service 提供 `onrender.com` 地址和 HTTPS。[Render Web Service 说明](https://render.com/docs/web-services)

| 字段 | 填写内容 |
| --- | --- |
| Name | `xinyu-lock-relay`，按账户内实际可用名称填写 |
| Language | `Python 3` |
| Root Directory | 留空，前提是仓库根目录直接包含 relay.py |
| Build Command | `python -m py_compile relay.py` |
| Start Command | `python -u relay.py --host 0.0.0.0 --port $PORT --database /tmp/lock-events.sqlite3` |
| Instance Type | `Free`，先测试功能 |
| Health Check Path | `/healthz` |

也可在 `New → Blueprint` 选择同一仓库，由 `render.yaml` 填入服务配置。一个服务实例对应一把门锁，使用单实例运行。

## 3. 填写两份令牌

在自己的电脑 PowerShell 运行以下命令，保存生成的两份值，后续沿用。

```powershell
python -c "import secrets; print('XINYU_DEVICE_TOKEN=' + secrets.token_hex(32)); print('XINYU_APP_TOKEN=' + secrets.token_hex(32))"
```

在 Render 的环境变量中添加同名的两项。每份都是 64 位小写十六进制，且两项值不同。

| 环境变量 | 还需要填写的位置 |
| --- | --- |
| `XINYU_DEVICE_TOKEN` | 固件 Smart Lock 的 `Remote relay device token` |
| `XINYU_APP_TOKEN` | 手机 App 外网设置、房东上位机的「远程 App 令牌」 |

点击部署。看到服务为 `Live` 后，打开 `https://你的服务名.onrender.com/healthz`，应返回 `ok`。这个页面用于检查服务运行，门锁是否在线需在上位机查询。

## 4. 门锁和上位机配置

1. 复制 Render 给出的真实 HTTPS 地址，例如 `https://xinyu-lock-relay-xxxx.onrender.com`。
2. 在 ESP-IDF `menuconfig → Smart Lock` 的 `Remote HTTPS relay origin` 填写这个地址，末尾去掉斜杠。
3. `Remote relay device token` 填写上一步生成的 `XINYU_DEVICE_TOKEN`，编译并烧录。详细命令见交付包的《房东远程开锁说明》。
4. 门锁连上可上互联网的 2.4 GHz Wi-Fi，回到主菜单。
5. 房东电脑打开新版上位机「房东远程开锁」，填同一 HTTPS 地址和 `XINYU_APP_TOKEN`，点击「查询在线状态」。
6. 显示门锁在线后，输入门锁开锁 PIN，点击「确认远程开锁」。让现场确认舵机和锁舌动作。
7. 手机 App 在「联网设置」的外网部分填写同一地址和 App 令牌，即可从移动数据网络使用「外网远程开锁」。

## 5. 免费实例的测试条件

Render 免费 Web Service 连续约 15 分钟没有入站请求会休眠，下一次请求唤醒约需一分钟。门锁正常轮询会形成入站请求；门锁离线较久后，首次恢复可能需要等待服务唤醒和门锁重新上线。先打开 `/healthz`，等返回 `ok` 后查询门锁在线状态，再操作开锁。[Render 免费实例说明](https://render.com/docs/free)

当前免费配置把 SQLite 放在临时文件系统。休眠、重启或重新部署会丢失已保存的日志和状态；待处理请求也保存在进程内存中，重启后需现场确认结果。持续使用时可选择付费实例并挂载持久磁盘，把启动命令的数据库路径改为该磁盘中的文件路径。开锁 PIN、授权卡和 Wi-Fi 配置保存在门锁端。[Render 数据存储说明](https://render.com/docs/disks)

## 6. 检查部署结果

| 检查 | 通过现象 |
| --- | --- |
| Render 服务 | Live，访问 /healthz 返回 ok |
| 错误令牌 | 上位机提示令牌不匹配 |
| 门锁联网 | 上位机显示门锁远程在线 |
| 跨网开锁 | 电脑连接其他网络或手机使用移动数据，正确 PIN 能请求开锁，现场看到舵机动作 |
| 门锁断网 | 等待离线状态更新后提示门锁离线 |
| 原有功能 | 同一 Wi-Fi 的手机密码、指纹和摄像头刷脸继续逐项验收 |

本次已适配监听地址、Render PORT 和健康检查，并完成本机测试。实际 Render 账户部署和真实跨网开锁需按上表验证。

