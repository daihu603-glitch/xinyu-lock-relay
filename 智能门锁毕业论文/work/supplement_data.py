from pathlib import Path
import json,re,csv,shutil,hashlib

ROOT=Path(__file__).resolve().parents[1]
WORK=ROOT/'work'
SRC=Path(r'C:\Users\m1332\Desktop\xinyu\Lock\Source_code')
LOCK=SRC.parent
facts=json.loads((ROOT/'evidence/facts.json').read_text(encoding='utf-8'))
backup=WORK/'backups';backup.mkdir(exist_ok=True)
doc=ROOT/'基于ESP32-S3与Android的智能门锁系统设计与实现.docx'
if not (backup/'补充具体数据前.docx').exists():shutil.copy2(doc,backup/'补充具体数据前.docx')

sources={}
def check(name,rel,pattern):
    p=(LOCK/rel) if rel.startswith(('lock_console','remote_client')) else SRC/rel
    text=p.read_text(encoding='utf-8');m=re.search(pattern,text)
    assert m,(name,str(p),pattern)
    sources[name]={'file':str(p),'line':text[:m.start()].count('\n')+1,'matched':m.group(0),'sha256':hashlib.sha256(p.read_bytes()).hexdigest()}

checks=[
 ('RFID SPI默认频率','ESP32-S3/managed_components/abobija__rc522/src/driver/rc522_spi.c',r'clock_speed_hz = 5000000'),
 ('RFID默认轮询间隔','ESP32-S3/managed_components/abobija__rc522/internal/rc522_types_internal.h',r'RC522_POLL_INTERVAL_MS_DEFAULT \(120\)'),
 ('RFID UID长度','ESP32-S3/main/src/rfid_app.c',r'uid->length != 4 && uid->length != 7 && uid->length != 10'),
 ('卡容量','ESP32-S3/main/inc/lock_store.h',r'LOCK_CARD_CAPACITY 32'),
 ('日志容量','ESP32-S3/main/inc/lock_store.h',r'LOCK_LOG_CAPACITY 64'),
 ('指纹串口','ESP32-S3/main/inc/pins.h',r'FP_BAUD 57600'),
 ('指纹在位等待','ESP32-S3/main/src/biometric.c',r'deadline = esp_timer_get_time\(\) \+ 8000000LL'),
 ('指纹匹配等待','ESP32-S3/main/src/biometric.c',r'fpm383c_match_sync\(&result, 10000\)'),
 ('指纹采集轮询','ESP32-S3/main/src/biometric.c',r'vTaskDelay\(pdMS_TO_TICKS\(100\)\)'),
 ('指纹录入采样','ESP32-S3/main/src/fpm383c.c',r'args\[\] = \{1, 3, 0xFF, 0xFF\}'),
 ('人脸串口','ESP32-S3/main/inc/pins.h',r'FM_BAUD 115200'),
 ('人脸模块识别期限','ESP32-S3/main/src/fm225.c',r'FACE_TIMEOUT_SECONDS 10'),
 ('人脸模块接收期限','ESP32-S3/main/src/fm225.c',r'\(FACE_TIMEOUT_SECONDS \+ 2\) \* 1000000LL'),
 ('密码失败限制','ESP32-S3/main/src/app_fsm.c',r'MAX_PIN_FAILURES 5'),
 ('密码锁定','ESP32-S3/main/src/app_fsm.c',r'LOCKOUT_US 30000000LL'),
 ('管理员会话','ESP32-S3/main/src/app_fsm.c',r'ADMIN_IDLE_US 60000000LL'),
 ('业务租约','ESP32-S3/main/src/phone_service.c',r'POLL_LEASE_US 12000000LL'),
 ('业务总期限','ESP32-S3/main/src/phone_service.c',r'OPERATION_LIMIT_US 75000000LL'),
 ('舵机开锁角','ESP32-S3/main/src/servo.c',r'iot_servo_write_angle\(s_servo, 90\)'),
 ('舵机保持','ESP32-S3/main/src/lock_action.c',r'vTaskDelay\(pdMS_TO_TICKS\(3000\)\)'),
 ('APP版本','Android/Build-Android.ps1',r'--version-code 144 --version-name 1.4.4 --min-sdk-version 31 --target-sdk-version 35'),
 ('特征维度','Android/src/main/java/cn/xinyu/lock/FaceModels.java',r'FEATURES = 128'),
 ('匹配阈值','Android/src/main/java/cn/xinyu/lock/FaceModels.java',r'MATCH = 0.50f'),
 ('检测输入','Android/src/main/java/cn/xinyu/lock/FaceModels.java',r'DETECTION_SIZE = 640'),
 ('检测阈值','Android/src/main/java/cn/xinyu/lock/FaceModels.java',r'score >= 0.83f'),
 ('活体阈值','Android/src/main/java/cn/xinyu/lock/FaceModels.java',r'live >= .90'),
 ('人脸采集期限','Android/src/main/java/cn/xinyu/lock/PhoneFaceCamera.java',r'deadline = SystemClock.elapsedRealtime\(\) \+ 25000'),
 ('人脸再次采集间隔','Android/src/main/java/cn/xinyu/lock/PhoneFaceCamera.java',r'capture\(current, attempt\), 300'),
 ('APP连接超时','Android/src/main/java/cn/xinyu/lock/NetworkUnlock.java',r'setConnectTimeout\(3500\)'),
 ('APP远程查询间隔','Android/src/main/java/cn/xinyu/lock/NetworkUnlock.java',r'Thread.sleep\(650\)'),
 ('APP远程等待窗口','Android/src/main/java/cn/xinyu/lock/NetworkUnlock.java',r'deadline = SystemClock.elapsedRealtime\(\) \+ 19000'),
 ('电脑局域网超时','lock_console.pyw',r'HTTPSConnection\(address, 8443, timeout=12'),
 ('电脑界面队列检查','lock_console.pyw',r'remote.after\(100, poll\)'),
 ('电脑公网单次超时','remote_client.py',r'port or 443, timeout=3.5'),
 ('电脑公网查询间隔','remote_client.py',r'time.sleep\(0.65\)'),
 ('电脑公网等待窗口','remote_client.py',r'deadline = time.monotonic\(\) \+ 19'),
 ('电脑响应体上限','remote_client.py',r'len\(data\) > 16384'),
 ('服务领取期限','Remote/relay.py',r'CLAIM_SECONDS = 5'),
 ('服务结果期限','Remote/relay.py',r'RESULT_SECONDS = 18'),
 ('服务任务保留','Remote/relay.py',r'KEEP_SECONDS = 90'),
 ('在线判定','Remote/relay.py',r'now - self.last_poll > 7'),
]
for c in checks:check(*c)
sources['RFID射频载波']={'url':'https://www.nxp.com/docs/en/data-sheet/MFRC522.pdf','reference':'NXP MFRC522 Rev.3.9, 27 April 2016, TX1/TX2及RF定义','value':'13.56 MHz','type':'厂商标称参数，未对实物测量','checked_on':'2026-11-20'}

all_rows=[]
def table(caption,rows):
    all_rows.extend([(caption,*row) for row in rows])
    return caption+'\n\n| 数据项目 | 具体数值 | 来源及含义 |\n| --- | --- | --- |\n'+'\n'.join('| '+' | '.join(row)+' |' for row in rows)+'\n'
def add(chapter,prefix,section):
    p=next(WORK.glob(chapter+'_*.md'));t=p.read_text(encoding='utf-8')
    t=t.split('\n\n'+prefix)[0].rstrip()+'\n\n'+section.strip()+'\n'
    p.write_text(t,encoding='utf-8')

rfid=[
 ('RFID射频载波','13.56 MHz','NXP MFRC522标称参数；实物型号仍应核对'),
 ('主控与RC522的SPI时钟','5 MHz','rc522_spi.c默认值；本工程未覆盖该字段'),
 ('读卡默认轮询间隔','120 ms','rc522_types_internal.h默认扫描配置'),
 ('扫描任务基础等待','50 ms','rc522.c循环延时；不等于卡到开锁时间'),
 ('接受的UID长度','4、7、10字节','rfid_app.c输入检查'),
 ('授权卡存储上限','32张','lock_store.h软件表容量'),
 ('指纹串口初始配置','57600 bit/s，8N1','pins.h；以FPM383C协议为当前驱动基线'),
 ('指纹在位等待窗口','8 s','biometric.c等待手指阶段期限'),
 ('指纹在位查询等待间隔','100 ms','biometric.c未检测到手指后的任务延时'),
 ('指纹同步匹配接收等待','10000 ms','biometric.c传入驱动的等待参数'),
 ('指纹录入请求采样次数','3次','fpm383c.c命令参数；不是3次实测成功'),
 ('外置人脸串口配置','115200 bit/s，8N1','pins.h；当前为FM225协议实现'),
 ('外置人脸命令时间参数','10 s','fm225.c识别与录入命令参数'),
 ('外置人脸主控接收期限','12 s','10+2 s，由驱动表达式计算'),
]
add('03','## 3.8', '''## 3.8 RFID与生物识别接口的定量参数

表3-2将射频载波、主控通信时钟和软件轮询参数分开列出。13.56 MHz来源于NXP的MFRC522数据手册，不是通过本项目串口测得；5 MHz是ESP32与读卡芯片之间的SPI时钟，两者不能互换。读卡默认轮询间隔为120 ms，但扫描任务还包含50 ms基础等待、总线交易和卡状态处理，因此不能从该参数直接宣称刷卡开锁仅需120 ms。制造商资料的完整网址见随附数据来源索引。

指纹与外置人脸的数值反映当前驱动所采用的协议和等待策略。实物型号尚待提供，故不填写模块厂商的模板容量、采集分辨率、误识率或工作电流。指纹8 s在位窗口和10 s匹配等待属于不同阶段，录入还可能包含多次应答；这些期限不能被写成实际平均识别时间。

'''+table('表3-2 射频卡及外置生物识别的参数',rfid))

control=[('开锁PIN格式','6—15位数字','app_fsm.c与存储格式校验'),('连续失败限制','5次','MAX_PIN_FAILURES'),('锁定时长','30 s','LOCKOUT_US'),('管理员闲置期限','60 s','ADMIN_IDLE_US'),('手机业务轮询租约','12 s','POLL_LEASE_US'),('手机业务总期限','75 s','OPERATION_LIMIT_US'),('舵机开锁角与回锁角','90°、0°','servo.c驱动命令'),('动作保持延时','3000 ms','lock_action.c在回锁命令前的任务延时'),('访问日志环形容量','64条','LOCK_LOG_CAPACITY')]
add('04','## 4.9','''## 4.9 控制逻辑的定量配置

表4-1中的角度、计数和期限均来自当前源码。3000 ms只表示开锁驱动成功返回后、发出回锁命令前的一段任务延时；提示音和语音调用、任务调度与机械行程还会影响实际过程。两个角度也只是控制目标，没有实物位置反馈时不能把它们写成锁舌已经达到的位置。

'''+table('表4-1 门端控制与存储参数',control))

app=[('版本名称与版本代码','1.4.4、144','Build-Android.ps1构建参数'),('最低与目标API等级','31、35','构建配置；不构成所有机型兼容结论'),('检测模型输入边长','640','FaceModels.java检测输入配置'),('人脸特征向量维度','128','FEATURES常量'),('人脸特征匹配阈值','0.50','MATCH常量；不是50%准确率'),('检测置信度筛选阈值','0.83','score筛选条件'),('活体相关分数阈值','0.90','live判定条件；不是90%防攻击率'),('单次摄像头认证期限','25000 ms','Attempt期限与超时回调'),('继续采集的延时参数','300 ms','PhoneFaceCamera.java回调延时；不等于摄像头帧率'),('HTTPS连接超时','3500 ms','NetworkUnlock.java连接设置'),('远程指令单次读取超时','3500 ms','remoteCall的exchange参数'),('远程结果轮询等待间隔','650 ms','两次循环之间的线程休眠参数'),('远程结果查询窗口','19000 ms','从开始查询起的代码窗口'),('APK文件大小','87709405字节','facts.json文件层结果')]
add('05','## 5.8','''## 5.8 Android应用的定量实现参数

表5-1同时给出构建、模型和网络配置。手机系统指纹由操作系统执行，当前应用没有可直接导出的原始指纹模板，也没有为系统传感器固定统一的识别耗时。因此本文报告系统入口和应用层设置，不推测手机指纹硬件的工作频率或识别准确率。摄像头640边长与128维特征属于模型配置，不代表相机分辨率和受试者数量。

19 s是远程结果查询循环的预算，单次网络调用仍可能消耗额外时间；实际方法返回时刻还受连接、读取及调度影响。表中数值不能作为硬实时上界或网络响应实测值。手机前后摄像头能力及最终采集分辨率需根据具体手机运行时结果记录。

'''+table('表5-1 Android构建、模型与通信参数',app))

pc=[('局域网与公网业务入口','2个标签页','lock_console.pyw：局域网开锁、房东远程开锁'),('局域网HTTPS端口','8443','open_lock连接参数'),('局域网连接对象超时','12 s','HTTPSConnection(timeout=12)'),('界面结果队列检查延时','100 ms','Tk after回调参数'),('公网HTTPS默认端口','443','remote_client.py默认端口'),('公网单次连接对象超时','3.5 s','remote_call连接参数'),('公网结果查询休眠间隔','0.65 s','time.sleep参数'),('公网结果查询窗口','19 s','remote_unlock循环期限'),('公网响应正文长度上限','16384字节','超长响应检测'),('远程App令牌格式','64位小写十六进制','输入格式规则；不公开实际令牌值')]
relay=[('请求标识长度','32位十六进制','relay.py ID校验'),('设备领取窗口','5 s','CLAIM_SECONDS'),('服务结果期限','创建起18 s','RESULT_SECONDS；包含等待领取阶段'),('内存任务保留期限','90 s','KEEP_SECONDS'),('近期在线判断阈值','7 s','最近轮询时间的差值检查'),('电脑与门锁网络关系','可处于不同网络','公网中继通道；门锁必须能访问服务')]
add('06','## 6.8','''## 6.8 电脑上位机与中继的定量参数

电脑上位机有两套连接条件。局域网通道使用门锁私网地址和8443端口；公网通道访问HTTPS中继，无需电脑与门锁处于同一局域网。100 ms界面队列检查是后台结果如何进入界面的调度参数，不能当作开锁响应时间。12 s和3.5 s为网络连接对象的超时配置，也不是实测平均耗时。

'''+table('表6-1 Windows上位机的通信参数',pc)+'''
中继的18 s结果期限从任务创建时刻开始，不能再与5 s领取窗口直接相加成为23 s。手机和电脑的19 s查询窗口与服务器期限属于不同位置的预算。两端轮询休眠时间相同不意味着实际请求频率完全相同，因为每次网络请求本身还占用时间。

'''+table('表6-2 公网中继的期限与接口约束',relay))

resources=[('固件镜像','1372464字节','已有交付文件测量值'),('应用分区容量','4194304字节','4 MiB分区长度'),('应用分区占用比例',f"{facts['app_partition_percent']:.2f}%",'镜像大小÷分区容量×100%'),('应用分区剩余字节',str(facts['app_partition_bytes']-facts['firmware_bytes'])+'字节','分区长度减镜像大小'),('APK大小','87709405字节','文件大小，不是运行时内存'),('交付ZIP大小','209728643字节','文件大小，不是Flash占用'),('清单检查记录','6913项','文件哈希核对范围'),('不匹配哈希与CRC坏成员','0项、0项','指定清单与ZIP检查结果'),('软件回归通过比例','41/41＝100%','仅既有受控用例，不是实物开锁成功率'),('公网健康检查','HTTP 200；正文ok','2026-11-20 10:17:58 UTC+8记录批次')]
actual=[('当前待验收门锁固件','尚未烧录','2026-11-20用户确认'),('当前待验收门锁Wi-Fi','尚未配网','同次用户确认'),('上位机远程状态显示','门锁远程离线','用户提供的实际界面截图'),('刷卡到门端授权耗时','待实测','需刷卡与授权事件时间戳'),('手机指纹到门端执行耗时','待实测','需认证与门端执行的关联记录'),('手机人脸识别耗时与拒识率','待实测','需实际相机输入、标注和原始样本'),('公网请求到机械开锁耗时','待实测','需跨网络请求与现场动作记录'),('实物开锁成功率','待实测','没有可统计的本轮系统级样本')]
add('08','## 8.9','''## 8.9 已有定量结果与当前实物状态

表8-2集中列出现有文件和软件检查所支持的具体结果。统计沿用facts.json所记载的原始批次，不把历史健康结果当成论文修改时刻的新一次检查。6913项清单检查全匹配，与指定41项软件用例全通过，属于不同的检查集合，不能合并计算一个所谓综合可靠率。

'''+table('表8-2 构建、文件与软件验证的具体结果',resources)+'''
作者在2026年11月20日后续确认，当前待验收门锁还没有烧录目标固件，也没有完成配网；电脑上位机截图显示远程离线。该事实说明目前只能报告软件配置及服务器侧证据，不能将远程业务写成实物已经联调成功。既往调试过其他版本和本轮待验收设备的状态也应分别记录。

'''+table('表8-3 当前实物状态与尚待采集的数据',actual)+'''
后续响应时间至少应分为认证耗时、网络提交耗时、门端排队及授权耗时、执行保持时间与机械动作时间。推荐为每次操作记录请求标识、起止事件和同一时钟域内的时间戳，再报告样本数、平均值、中位数与较高分位数。不同电脑、手机和ESP32的单调时钟不能直接相减；若观察的是跨设备端到端时间，应采用同一观察设备的视频或经验证的时钟同步方案。

现有代码可以解释各阶段的期限和预期行为，不能补出未采集的平均响应时间。对于识别效果，还应区分合法用户被拒绝与非授权人员被接受。表8-3明确保留待测项，使软件参数和真实实验结果同时完整呈现，而不以看似精确的推算数值替代现场测量。
''')

record={'updated_on':'2026-11-20','data_policy':'源码设定、厂商标称、文件测量和实物测试分别标注；不从超时推算平均响应','source_checks':sources,'evidence_batch':facts['checked_at'],'current_device':{'firmware_flashed':False,'wifi_provisioned':False,'source':'用户于2026-11-20明确确认；上位机截图显示远程离线'}}
(ROOT/'evidence/补充数据来源.json').write_text(json.dumps(record,ensure_ascii=False,indent=2),encoding='utf-8')
with (ROOT/'具体数据汇总.csv').open('w',encoding='utf-8-sig',newline='') as f:
    w=csv.writer(f);w.writerow(['论文表格','数据项目','数值或状态','来源及含义']);w.writerows(all_rows)
md='# 具体数据汇总与来源\n\n已将RFID、外置指纹与人脸、Android应用、电脑上位机、中继及文件验证数据写入论文。实物型号待用户补充；当前设备尚未烧录与配网，实物响应时间及识别统计保持待测。\n\n'
for group in dict.fromkeys(r[0] for r in all_rows):
    md+='## '+group+'\n\n| 数据项目 | 数值或状态 | 来源及含义 |\n| --- | --- | --- |\n'
    for r in all_rows:
        if r[0]==group:md+='| '+' | '.join(r[1:])+' |\n'
    md+='\n'
md+='## 可复核来源\n\nRFID射频载波13.56 MHz来自[NXP MFRC522数据手册](https://www.nxp.com/docs/en/data-sheet/MFRC522.pdf)，Rev.3.9，2016-04-27，厂商标称值。\n\n每条源码参数的文件路径、行号、匹配片段及SHA-256见evidence/补充数据来源.json。其余文件与软件结果见evidence/facts.json和原始回归输出。\n'
(ROOT/'具体数据汇总与来源.md').write_text(md,encoding='utf-8')
print(json.dumps({'source_checks':len(checks),'data_rows':len(all_rows),'chapters_updated':[3,4,5,6,8]},ensure_ascii=True))
