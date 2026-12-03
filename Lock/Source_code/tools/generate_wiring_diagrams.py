"""Generate exact SVG/PNG wiring references from the checked-in GPIO definitions.

This is an engineering diagram, not a photograph or an electrical schematic.
No peripheral connector pin order or unidentified module supply is inferred.
"""
from pathlib import Path
import html
import json
import re
from PIL import Image, ImageDraw, ImageFont

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT.parent
PIN_FILE = ROOT / 'Source_code/ESP32-S3/main/inc/pins.h'
PINS = {k: int(v) for k, v in re.findall(r'^#define\s+(\w+)\s+(\d+)\b', PIN_FILE.read_text(encoding='utf-8'), re.M)}
FONT = Path('C:/Windows/Fonts/msyh.ttc')
BOLD = Path('C:/Windows/Fonts/msyhbd.ttc')
INK, MUTED, BG, TEAL, ORANGE = '#173044', '#526579', '#f1f6f9', '#087e83', '#ae560b'


class Canvas:
    def __init__(self, width, height):
        self.im = Image.new('RGB', (width, height), BG)
        self.draw = ImageDraw.Draw(self.im)
        self.svg = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{width}" height="{height}" viewBox="0 0 {width} {height}">',
                    f'<rect width="100%" height="100%" fill="{BG}"/>']

    def rect(self, box, fill='white', outline=None, radius=16):
        self.draw.rounded_rectangle(box, radius, fill, outline, width=2)
        x, y, x2, y2 = box
        self.svg.append(f'<rect x="{x}" y="{y}" width="{x2-x}" height="{y2-y}" rx="{radius}" fill="{fill}" stroke="{outline or fill}" stroke-width="2"/>')

    def text(self, xy, value, size=29, fill=INK, bold=False):
        value = value.replace('↔', '—')
        font = ImageFont.truetype(str(BOLD if bold else FONT), size)
        self.draw.text(xy, value, font=font, fill=fill, anchor='lt')
        x, y = xy
        self.svg.append(f'<text x="{x}" y="{y}" dominant-baseline="text-before-edge" font-family="Microsoft YaHei, sans-serif" font-size="{size}" font-weight="{700 if bold else 400}" fill="{fill}">{html.escape(value)}</text>')

    def line(self, start, end, fill=TEAL, width=3):
        self.draw.line([start, end], fill=fill, width=width)
        self.svg.append(f'<line x1="{start[0]}" y1="{start[1]}" x2="{end[0]}" y2="{end[1]}" stroke="{fill}" stroke-width="{width}"/>')

    def save(self, name):
        self.im.save(OUT / (name + '.png'))
        (OUT / (name + '.svg')).write_text('\n'.join(self.svg + ['</svg>']), encoding='utf-8')


def gp(key):
    return f'GPIO{PINS[key]}'


def connections():
    c = Canvas(2400, 2820)
    c.text((70, 40), '心雨智能门锁 · 全外设接线与供电图', 56, bold=True)
    c.text((70, 120), 'ESP32-S3 N16R8 / 44 针 · 各模块分别标注 VCC、GND · GPIO 信号使用 3.3V 逻辑', 31, MUTED)
    cards = [
        ('01  ST7789 屏幕',
         [f'{gp("LCD_SCLK")} → SCL / SCK', f'{gp("LCD_MOSI")} → SDA / MOSI', f'{gp("LCD_CS")} → CS', f'{gp("LCD_DC")} → DC', f'{gp("LCD_RST")} → RES / RST', f'{gp("LCD_BLK")} → BLK 控制'],
         ['VCC → 3V3（须确认屏幕板支持 3.3V）', 'GND → 扩展板 GND', '5V：仅在屏幕小板明确支持时使用'],
         '240×240；背光按小板规格接，GPIO14 为控制脚'),
        ('02  RC522 刷卡模块',
         [f'{gp("LCD_SCLK")} → SCK', f'{gp("LCD_MOSI")} → MOSI', f'{gp("LCD_MISO")} ← MISO', f'{gp("RFID_CS")} → SDA / SS / CS', f'{gp("RFID_RST")} → RST', 'IRQ 不接'],
         ['3.3V / VCC → 扩展板 3V3', 'GND → 扩展板 GND', '5V：不接到常见 RC522 小板的 3.3V 脚'],
         '这里的 SDA 为 SPI 片选；按常见 3.3V 小板接'),
        ('03  PCF8574 + 4×4 键盘',
         [f'{gp("KEY_I2C_SDA")} ↔ SDA', f'{gp("KEY_I2C_SCL")} → SCL', '键盘 R1/R2/R3/R4', '    → P5 / P6 / P7 / P0', '键盘 C1/C2/C3/C4', '    → P1 / P2 / P3 / P4'],
         ['VCC → 3V3（按 3.3V 兼容小板方案）', 'GND → 扩展板 GND；上拉接 3V3', '5V 供电方案须另核对 I²C 电平转换'],
         'I²C 100kHz；先核对小板现有上拉和工作电压'),
        ('04  FPM383C 指纹（待确认型号）',
         [f'{gp("FP_TX")} → 模块 RX', f'{gp("FP_RX")} ← 模块 TX', 'UART1 / 57600 / 8N1', 'GPIO5 触摸脚：当前不使用', '录入 / 匹配 / 删除：已有代码', '端子按标签接，不按线色猜'],
         ['VCC → 待确认；先不要猜接 3V3 或 5V', 'GND → 扩展板 GND', '查具体型号规格后确定电压和供电针'],
         '通信手册未列各变体供电；实物尚未确认'),
        ('05  FM225 人脸（待确认型号）',
         [f'{gp("FM_TX")} → 模块 RX', f'{gp("FM_RX")} ← 模块 TX', 'UART0 / 115200 / 8N1', '录入 / 匹配 / 删除：已有代码', '只适用于匹配协议的串口算法模组', '不适用于 OV2640 等裸摄像头'],
         ['若适用随附 FM22x 手册：VCC → 5.5–9V', '独立电源 ≥1A；电源负极与 GND 共地', '该手册方案：不使用 3V3 或普通 5V'],
         '必须先核实型号；UART 信号为 3.3V'),
        ('06  SYN6288 语音模块',
         [f'{gp("TTS_TX")} → 模块 RXD', f'{gp("TTS_RX")} ← 模块 TXD', 'UART2 / 9600 / 8N1', '扬声器 → 模块音频输出端', 'GPIO 不直接接扬声器', '喇叭阻抗和功率按模块规格'],
         ['VCC → 3V3 / 5V 待核对小板规格', '确认支持 5V：VCC → 5V；支持 3.3V 则接 3V3', 'GND → 扩展板 GND；UART 须兼容 3.3V'],
         '仅有芯片名称不足以确认语音小板的供电'),
        ('07  SG90 舵机 / 锁执行机构',
         [f'{gp("SERVO_GPIO")} → 信号 S / PWM', '对应此前照片中的 SG90 舵机', '启动：0°；开锁：90°', '约 3 秒后回到 0°', '实体锁舌需要核对机械行程', '更换舵机须重新核对额定电压'],
         ['SG90 V+ → 独立稳压 5V 电源正极', '舵机 GND → 电源负极 → ESP32 GND', '3V3：不接舵机正极；GPIO7 仅作信号'],
         '按启动/堵转电流选电源；扩展板供电能力待核'),
        ('08  蜂鸣器模块',
         [f'{gp("BUZZER_GPIO")} → 驱动 IN / 信号 S', '代码输出 PWM 提示音', '功率负载使用驱动级', '裸蜂鸣器不能照三针模块方式接', '有源/无源及有效极性需核对', '模块 IN 须兼容 3.3V 信号'],
         ['VCC → 3V3 / 5V 待确认额定电压', '标 5V 的模块接 5V；标 3.3V 的接 3V3', 'GND → 扩展板 GND'],
         '供电电压按实际蜂鸣器驱动板标签确定'),
        ('09  震动传感器模块',
         [f'{gp("VIBRATION_GPIO")} ← 数字输出 DO', 'AO 不接此数字输入', '震动默认低电平有效', '轻中重告警需现场校准', '先核对具体传感器型号', 'DO 不能向 ESP32 输出 5V 高电平'],
         ['VCC → 3V3（仅限支持 3.3V 的模块）', 'GND → 扩展板 GND', '仅支持 5V 时：5V 供电 + DO 电平转换'],
         '模块支持 3.3V 时，优先采用 3V3 方案'),
        ('10  门磁干接点',
         ['GPIO4 ← 门磁开关一端', '另一端 → 扩展板 GND', '接点闭合读低电平 = 门关', '默认配置关闭：须启用并重编译', '适用于无源干接点开关', '带电门磁输出须另核对接口'],
         ['无源干接点：不接 VCC', '3V3 / 5V：均无需连接', '只接 GPIO4 与 GND；内部启用上拉'],
         '不能将带电输出直接当作干接点接入'),
        ('11  ESP32-S3 核心板 / USB',
         ['USB 接电脑可烧录和查看日志', 'GPIO19 / GPIO20 留给原生 USB', 'GPIO35 / 36 / 37 留给板内存储', '不要把 USB 数据脚接给其他外设', '插入扩展板前核对方向与针序', 'Wi-Fi 启动时也要检查供电稳定'],
         ['核心板供电：通过 USB 输入 5V', '板载稳压转换为芯片需要的 3.3V', 'GND → 模块公共地；5V 不接 3V3 脚'],
         '选一种确认可用的供电路径，勿盲目并联电源'),
        ('12  扩展板电源排针',
         ['S / IO：GPIO 信号脚，逻辑 3.3V', 'V：电源脚，按具体丝印确认', 'G / GND：公共地', '红色排针不代表整板都为 5V', 'DC 插座按实物范围与极性供电', '不能用 GPIO 给舵机/喇叭供电'],
         ['3V3 排针 → 已确认支持 3.3V 的模块', '5V 排针 → 已确认支持 5V 且电流允许的模块', '所有独立电源负极 → 公共 GND'],
         '有 5V 排针不代表可承担全部外设启动电流'),
    ]
    for n, (title, rows, power, foot) in enumerate(cards):
        x, y = 70 + (n % 3)*760, 195 + (n // 3)*590
        c.rect((x, y, x+720, y+558), outline='#d6e2ea')
        c.text((x+22, y+20), title, 29, TEAL, True)
        for i, row in enumerate(rows):
            c.text((x+23, y+73+i*39), row, 27)
        c.rect((x+16, y+327, x+704, y+480), '#fff2df', radius=10)
        c.text((x+28, y+338), '电源 / GND', 24, ORANGE, True)
        for i, row in enumerate(power):
            c.text((x+28, y+376+i*33), row, 24, INK)
        c.text((x+22,y+506), foot, 23, MUTED)
    c.rect((70,2580,2310,2765), '#fff2df')
    for i, row in enumerate([
        '各方框黄色区域列出供电接法；“待确认”表示缺少实物规格，暂不能指定 3V3 或 5V。',
        '屏幕和 RC522 共用 GPIO11/12，分别使用 GPIO13/21 片选，可共用总线。',
        '指纹和摄像头型号未知；其他模块标注的条件也须满足后再供电，不能依据颜色猜插头针序。',
        '先断电接线；独立供电的模块与 ESP32 共地。两个 USB 不等于可供电流翻倍。',
    ]): c.text((95,2598+i*39), row, 28, INK)
    c.save('lock-44针扩展板-外设接线图')
    c.save('lock-44针扩展板-外设接线图-供电标注版')


def location():
    c = Canvas(1900, 2090)
    c.text((65,35), '44 针扩展板 · GPIO 定位与用途', 52, bold=True)
    c.text((65,112), '正面朝上，USB 朝下。根据用户图片的插座丝印绘制，实物逐项核对。', 29, MUTED)
    c.rect((665,185,1225,1795), '#173044')
    c.rect((785,270,1105,640), '#cbd7de', radius=9)
    c.text((810,370),'ESP32-S3',43,bold=True)
    c.text((810,440),'N16R8',43,bold=True)
    c.text((800,760),'GPIO 引出',40,'white',True)
    c.text((806,830),'3.3V 逻辑',32,'white')
    c.text((810,930),'RST / BOOT',31,'white')
    c.rect((760,1600,930,1750),'#8ca6b5')
    c.rect((970,1600,1140,1750),'#8ca6b5')
    c.text((783,1650),'USB',37)
    c.text((993,1650),'USB',37)
    left = ['3V3','3V3','RST','IO4','IO5','IO6','IO7','IO15','IO16','IO17','IO18','IO8','IO3','IO46','IO9','IO10','IO11','IO12','IO13','IO14','5V','GND']
    right = ['GND','TX','RX','IO1','IO2','IO42','IO41','IO40','IO39','IO38','IO37','IO36','IO35','IO0','IO45','IO48','IO47','IO21','IO20','IO19','GND','GND']
    uses = {
        '3V3':'3.3V 电源', '5V':'5V 电源', 'GND':'公共地', 'RST':'复位',
        'IO4':'门磁（默认关闭）', 'IO5':'未使用；触摸宏未启用',
        'IO6':'语音模块 RXD', 'IO7':'舵机 PWM', 'IO15':'指纹模块 RX',
        'IO16':'指纹模块 TX', 'IO17':'RC522 RST', 'IO18':'RC522 MISO',
        'IO8':'键盘 SDA', 'IO9':'LCD DC', 'IO10':'LCD RST',
        'IO11':'LCD / RC522 MOSI', 'IO12':'LCD / RC522 SCK',
        'IO13':'LCD CS', 'IO14':'LCD 背光控制', 'IO1':'人脸模块 TX',
        'IO2':'人脸模块 RX', 'IO42':'语音模块 TXD', 'IO41':'键盘 SCL',
        'IO40':'蜂鸣器驱动 IN', 'IO39':'震动 DO', 'IO21':'RC522 CS',
        'IO19':'原生 USB D−（保留）','IO20':'原生 USB D+（保留）',
        'IO35':'板内存储占用，勿接', 'IO36':'板内存储占用，勿接','IO37':'板内存储占用，勿接',
    }
    for labels, isleft in ((left,True),(right,False)):
        for i,label in enumerate(labels):
            y=215+i*69
            used=label in uses
            note=uses.get(label, '本项目不使用')
            color=ORANGE if label in ('IO35','IO36','IO37','IO19','IO20') else (TEAL if used else MUTED)
            px=622 if isleft else 1240
            c.rect((px,y,px+38,y+38), '#ead070', radius=3)
            c.text((505 if isleft else 1295,y+4),label,27,color,True)
            c.text((65 if isleft else 1445,y+4),note,26,color)
    c.rect((65,1840,1830,2030),'#fff2df')
    for i,t in enumerate([
        '按 GPIO 名称接线；图中 IO15 就是源码 GPIO15，不是插座“第15针”。',
        '各 S / V / G 排针以丝印为准；红色电源列不能一概当作 5V。',
        '指纹与人脸的 RX/TX 为模块端名称，与 ESP32 交叉连接。',
        '扩展板仅引出/分配接口；不增加指纹、人脸识别能力，也不保证解决欠压。',
    ]): c.text((90,1860+i*39),t,27)
    c.save('lock-44针扩展板-引脚定位图')


if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True)
    connections()
    location()
    assignments = [
        (key, protocol, direction) for key,protocol,direction in [
            ('LCD_SCLK','spi','output'),('LCD_MOSI','spi','output'),('LCD_MISO','spi','input'),
            ('LCD_CS','spi','output'),('LCD_DC','gpio','output'),('LCD_RST','gpio','output'),
            ('LCD_BLK','gpio','output'),('RFID_CS','spi','output'),('RFID_RST','gpio','output'),
            ('FP_TX','uart','output'),('FP_RX','uart','input'),('FM_TX','uart','output'),
            ('FM_RX','uart','input'),('TTS_TX','uart','output'),('TTS_RX','uart','input'),
            ('KEY_I2C_SDA','i2c','inout'),('KEY_I2C_SCL','i2c','output'),
            ('SERVO_GPIO','pwm','output'),('BUZZER_GPIO','pwm','output'),('VIBRATION_GPIO','gpio','input')
        ]
    ]
    config = {'platform':'esp32s3','variant':'esp32s3','module':'WROOM','wifi_enabled':True,
              'pins':[{'gpio':PINS[k],'function':k,'protocol_bus':p,'direction':d} for k,p,d in assignments]}
    config['pins'].append({'gpio':4,'function':'OPTIONAL_DOOR_CONTACT','protocol_bus':'gpio','direction':'input'})
    (OUT / 'lock-44针扩展板-引脚校验.json').write_text(json.dumps(config,ensure_ascii=False,indent=2),encoding='utf-8')
    print('Generated wiring/power PNG + SVG, pin location PNG + SVG and GPIO validation JSON in', OUT)
