from pathlib import Path
import re, json, csv, math
from PIL import Image, ImageDraw, ImageFont
from docx import Document
from docx.shared import Cm, Pt, Inches, RGBColor
from docx.enum.text import WD_ALIGN_PARAGRAPH, WD_BREAK
from docx.enum.section import WD_SECTION_START
from docx.enum.table import WD_TABLE_ALIGNMENT, WD_CELL_VERTICAL_ALIGNMENT
from docx.oxml import OxmlElement
from docx.oxml.ns import qn

ROOT = Path(__file__).resolve().parents[1]
WORK = ROOT / 'work'
FIG = ROOT / 'figures'
FIG.mkdir(exist_ok=True)
TITLE = '基于ESP32-S3与Android的智能门锁系统设计与实现'
OUT = ROOT / (TITLE + '（具体数据补充版）.docx')
facts = json.loads((ROOT/'evidence/facts.json').read_text(encoding='utf-8'))
refs = json.loads((WORK/'references.json').read_text(encoding='utf-8'))
chapters = []
for p in sorted(WORK.glob('0*.md')):
    t = p.read_text(encoding='utf-8')
    if p.name.startswith('01_') and '[8]' not in t:
        t = t.replace('国内相关研究已经从单片机密码控制扩展到多种凭据和网络管理。',
          '国内相关研究已经从单片机密码控制扩展到多种凭据和网络管理。杨世恩较早讨论了单片机主控端与门禁端之间的通信及请求响应关系[8]，为理解门禁控制的分布式结构提供了参照。')
        p.write_text(t, encoding='utf-8')
    chapters.append(t)

# 顺序编码按首次引用次序重排，保留原始题录数据便于复核。
oldrefs = {r['id']:r for r in refs}
order = []
for match in re.finditer(r'\[(\d+(?:[—–\-,，]\d+)*)\]', '\n'.join(chapters)):
    token = match.group(1)
    if re.fullmatch(r'\d+[—–\-]\d+',token):
        aa,bb = map(int,re.split(r'[—–\-]',token)); ids=list(range(aa,bb+1))
    else: ids=list(map(int,re.split('[,，]',token)))
    for rid in ids:
        if rid not in order: order.append(rid)
assert set(order)==set(oldrefs)
mapping={old:new for new,old in enumerate(order,1)}
def remap_citation(m):
    token=m.group(1)
    if re.fullmatch(r'\d+[—–\-]\d+',token):
        aa,bb=map(int,re.split(r'[—–\-]',token));ids=range(aa,bb+1)
    else:ids=map(int,re.split('[,，]',token))
    return '['+','.join(str(mapping[i]) for i in ids)+']'
chapters=[re.sub(r'\[(\d+(?:[—–\-,，]\d+)*)\]',remap_citation,t) for t in chapters]
refs=[dict(oldrefs[rid],id=mapping[rid]) for rid in order]

abstract = '''针对住宅使用者忘带钥匙、门端采集硬件受限以及异地管理人员需要协助开门的问题，本文设计并实现由 ESP32-S3 门端、Android 客户端、Windows 上位机与 HTTPS 公网中继组成的智能门锁原型。门端利用事件队列与状态机统一处理密码、射频卡和串口生物识别请求，采用非易失存储保存配置，并将只校验密码的绑定操作与实际驱动舵机的开锁操作分离。Android 端分别调用系统强生物认证与手机摄像头，提供手机凭据绑定、采集和删除入口；电脑上位机提供局域网和公网协助开锁入口。远程服务通过设备与应用两类令牌区分角色，利用请求标识、领取期限和结果期限约束动作，并在结果不明时避免自动创建重复开锁请求。\n\n本文采用源码追踪、交付文件校验、主机模拟回归及实际服务器健康检查建立验证证据。现有回归集合共 41 项用例全部通过，交付清单的 6913 项文件哈希一致；应用镜像大小为 1372464 字节，约占 4MiB 应用分区的 32.72%；公网健康接口在记录的检查时刻返回 HTTP 200 与 ok。上述结果说明指定软件集合和服务部署具备继续联调的基础。由于本轮没有实体核心板和手机完整验收条件，本文不报告未经测量的识别准确率、开锁成功率、端到端时延或供电参数，并明确外置指纹、人脸模块及真实执行机构仍待实物验证。研究形成了面向工程原型的多入口控制方案、可追溯测试材料与后续验收路径。'''
english = '''To address forgotten keys, limitations of door-mounted sensing hardware, and the need for assistance from an off-site administrator, this thesis presents a smart door lock prototype built around an ESP32-S3 controller, an Android application, a Windows control client, and an HTTPS relay. The firmware coordinates password, RFID, and serial biometric requests through an event-driven state machine. Credential verification used for phone binding is separated from the command that drives the servo. The Android application provides distinct workflows for platform strong biometric authentication and application-managed camera-based face acquisition. The Windows client supports local and remote assistance. The relay separates application and device roles and bounds requests with identifiers, claim deadlines, and result deadlines. An uncertain outcome does not automatically trigger a new unlock request.\n\nEvidence is collected through source inspection, artifact verification, host-based regression tests, and a live server health request. All 41 cases in the existing regression suite passed, and hashes matched for 6913 manifest entries. The application image contains 1372464 bytes, occupying approximately 32.72% of its 4 MiB application partition. At the recorded observation time, the public health endpoint returned HTTP 200 and the body ok. These findings support the tested software behaviors and service reachability within their stated conditions. They do not establish physical lock reliability or biometric recognition performance. Because no physical controller and complete phone acceptance setup were available for this round, no unmeasured accuracy, unlocking success rate, end-to-end latency, or supply-voltage result is presented. External fingerprint and face modules and mechanical actuation remain subject to hardware validation. The work provides an integrated implementation, traceable evidence, and an explicit acceptance plan for subsequent integration.'''

def font(size):
    return ImageFont.truetype(r'C:\Windows\Fonts\msyh.ttc', size)

def diagram(filename, nodes, edges, size=(1500,650)):
    im = Image.new('RGB', size, 'white'); dr = ImageDraw.Draw(im)
    for a,b,label in edges:
        x1,y1,x2,y2 = a; xx1,yy1,xx2,yy2 = b
        sx,sy=(x2,(y1+y2)/2); ex,ey=(xx1,(yy1+yy2)/2)
        dr.line((sx,sy,ex,ey),fill='black',width=3)
        angle=math.atan2(ey-sy,ex-sx)
        tip=[(ex,ey),(ex-16*math.cos(angle-.45),ey-16*math.sin(angle-.45)),(ex-16*math.cos(angle+.45),ey-16*math.sin(angle+.45))]
        dr.polygon(tip, fill='black')
        if label:
            mid=((sx+ex)/2,(sy+ey)/2-28)
            bb=dr.textbbox((0,0),label,font=font(23))
            dr.rectangle((mid[0]-(bb[2]-bb[0])/2-6,mid[1]-3,mid[0]+(bb[2]-bb[0])/2+6,mid[1]+30), fill='white')
            dr.text(mid,label,anchor='mt',font=font(23),fill='black')
    for rect,text in nodes:
        dr.rounded_rectangle(rect,radius=12,outline='black',width=3,fill='white')
        x1,y1,x2,y2=rect
        dr.multiline_text(((x1+x2)/2,(y1+y2)/2),text,anchor='mm',align='center',font=font(29),spacing=14,fill='black')
    im.save(FIG/filename, dpi=(240,240))

a=(25,70,340,225); b=(595,215,940,425); c=(1190,215,1475,425); d=(25,420,340,575)
diagram('architecture.png',[(a,'Android 手机\n系统认证／摄像头'),(d,'Windows 上位机\n局域网／公网入口'),(b,'ESP32-S3 门端\n凭据检查与状态机'),(c,'门端外设\n显示／采集／舵机')],[(a,b,'局域网 HTTPS'),(d,b,'局域网 HTTPS'),(b,c,'GPIO／总线')])
a=(30,65,380,210);b=(555,65,925,210);c=(1100,65,1470,210)
d=(30,385,380,530);e=(555,385,925,530);f=(1100,385,1470,530)
diagram('verify_actuate.png',[(a,'绑定或管理请求'),(b,'PHONE_CHECK_PIN\n验证凭据'),(c,'返回校验结果\n不驱动舵机'),(d,'用户确认开锁'),(e,'PHONE_UNLOCK_PIN\n门端再次校验'),(f,'允许后执行\n舵机控制')],[(a,b,''),(b,c,''),(d,e,''),(e,f,'')],(1500,600))
a=(25,220,300,395);b=(425,220,700,395);c=(825,220,1100,395);d=(1220,220,1485,395)
diagram('relay_states.png',[(a,'创建请求\n记录唯一标识'),(b,'设备领取\n领取期限 5 s'),(c,'等待设备结果\n总期限 18 s'),(d,'结果／过期\n不明时人工确认')],[(a,b,''),(b,c,''),(c,d,'')],(1500,600))
a=(30,60,460,245);b=(535,60,965,245);c=(1040,60,1470,245)
d=(30,365,460,545);e=(535,365,965,545);f=(1040,365,1470,545)
diagram('credential_domains.png',[(a,'手机系统生物认证\n模板由 Android 管理'),(b,'手机摄像头人脸\n应用本地特征与凭据'),(c,'门端采集模块\n模块内模板与编号'),(d,'系统认证授权\n应用不能读取原始指纹'),(e,'应用采集与删除\n前后摄像头切换'),(f,'串口协议管理\n不与手机模板通用')],[],(1500,610))

insertions = {
 '02': ('## 2.5', '![图2-1 系统主要组成与局域网控制关系（公网链路见第6章）](figures/architecture.png)\n\n'),
 '04': ('## 4.5', '![图4-1 凭据校验与开锁执行的职责分离](figures/verify_actuate.png)\n\n'),
 '05': ('## 5.3', '![图5-1 三类生物凭据的数据与管理边界](figures/credential_domains.png)\n\n'),
 '06': ('## 6.5', '![图6-1 远程请求的正常路径及期限约束](figures/relay_states.png)\n\n'),
}
for i,(key,(anchor,fig)) in enumerate(insertions.items()):
    idx=int(key)-1; chapters[idx]=chapters[idx].replace(anchor,fig+anchor,1)

# 预留空白图位：只写应补图片的说明，不生成虚构实物或成功截图。
placeholders = [
 (3,'## 3.2','图3-1 ESP32-S3核心板与44针扩展板实物','拍摄核心板型号、扩展板方向和插接状态'),
 (3,'## 3.3','图3-2 智能门锁整机与模块布置实物','拍摄屏幕、键盘、RFID、识别模块和执行机构全貌'),
 (3,'## 3.5','图3-3 显示、键盘与RC522接线实物','拍摄模块标签和信号、电源、共地接线'),
 (3,'## 3.6','图3-4 外置指纹与人脸模块型号实物','拍摄实际型号、供电标识、端子和串口接线'),
 (3,'## 3.7','图3-5 舵机、语音与告警模块接线实物','拍摄执行机构、驱动接口及独立供电连接'),
 (4,'## 4.2','图4-2 固件启动与外设初始化串口截图','放置当前版本启动、模块识别及错误诊断日志'),
 (4,'## 4.8','图4-3 门端配网与局域网服务启动截图','放置联网成功、分配地址和服务启动的实际日志'),
 (5,'## 5.2','图5-2 Android应用设备主页截图','放置实际安装版本、连接状态与操作入口'),
 (5,'## 5.3','图5-3 APP配网与设备绑定截图','放置热点配置、设备选择及绑定结果界面'),
 (5,'## 5.4','图5-4 手机系统指纹绑定与验证截图','并列放置绑定入口、系统认证和实际返回结果'),
 (5,'## 5.5','图5-5 手机前后摄像头采集界面截图','并列放置前置、后置切换及人脸录入界面'),
 (5,'## 5.6','图5-6 手机人脸验证实际结果截图','放置真人验证与拒绝情况，结果以实际测试为准'),
 (5,'## 5.8','图5-7 APP管理员与凭据管理截图','放置密码修改及人脸、指纹、RFID录入删除入口'),
 (6,'## 6.2','图6-2 Windows上位机局域网与远程界面','放置实际电脑客户端连接、确认及结果显示'),
 (6,'## 6.6','图6-3 Render部署与健康检查截图','放置Live状态及实际healthz响应页面'),
 (6,'## 6.8','图6-4 远程请求与设备回执截图','并列放置应用请求、设备领取与同一请求的结果'),
 (7,'## 7.7','图7-1 实物验收测试环境照片','拍摄实际供电、网络设备、手机、电脑及门锁'),
 (8,'## 8.8','图8-1 本地开锁及自动回位实测照片','并列放置开锁前、舵机动作和回位后的实物'),
 (8,'## 8.9','图8-2 不同网络远程开锁端到端实测','放置不同网络条件、上位机结果和门端实际动作'),
]
for no,anchor,caption,hint in placeholders:
    name='reserved_'+re.search(r'图(\d+-\d+)',caption)[1]+'.png'
    im=Image.new('RGB',(1500,650),'white');dr=ImageDraw.Draw(im)
    dr.rectangle((8,8,1491,641),outline='#777777',width=2)
    dr.text((750,230),'此处预留图片空白',anchor='mm',font=font(38),fill='#555555')
    dr.text((750,315),re.sub(r'^图\d+-\d+ ','',caption),anchor='mm',font=font(33),fill='black')
    # 中文按行宽分行，避免提示超出图片边界。
    lines=[hint[i:i+32] for i in range(0,len(hint),32)]
    dr.multiline_text((750,405),'\n'.join(lines),anchor='mm',align='center',font=font(29),spacing=12,fill='#555555')
    im.save(FIG/name,dpi=(240,240))
    mark=f'![{caption}（预留，待补实物或实测截图）](figures/{name})\n\n'
    if anchor:chapters[no-1]=chapters[no-1].replace(anchor,mark+anchor,1)
    else:chapters[no-1]+='\n\n'+mark

figure_map={}
for idx,t in enumerate(chapters):
    counter=[0]
    def number_figure(m):
        counter[0]+=1
        caption=f'图{idx+1}-{counter[0]} {m[1]}'
        figure_map[m[2]]=caption
        return f'![{caption}]({m[2]})'
    chapters[idx]=re.sub(r'!\[图\d+-\d+ (.*?)\]\((.*?)\)',number_figure,t)
picguide='# 图片补充清单\n\n论文对应位置已预留带说明的空白图框。请用真实照片或原始截图替换，正文中的图号保持一致；图号按章编号，预留位置位于对应小节末尾。图框不构成已完成测试的证据。\n\n'
for no,anchor,caption,hint in placeholders:
    name='reserved_'+re.search(r'图(\d+-\d+)',caption)[1]+'.png'
    picguide+=f'- {figure_map["figures/"+name]}：{hint}。\n'
(ROOT/'图片补充清单.md').write_text(picguide,encoding='utf-8')

doc = Document()
def setfont(run, name='宋体', size=12, bold=None):
    run.font.name='Times New Roman'; run.font.size=Pt(size); run.font.color.rgb=RGBColor(0,0,0)
    if bold is not None: run.bold=bold
    pr=run._element.get_or_add_rPr(); ff=pr.find(qn('w:rFonts'))
    if ff is None: ff=OxmlElement('w:rFonts');pr.insert(0,ff)
    ff.set(qn('w:eastAsia'),name)
    for att in ('asciiTheme','eastAsiaTheme','hAnsiTheme','cstheme'):
        ff.attrib.pop(qn('w:'+att),None)

for name in ('Normal','Body Text','Heading 1','Heading 2','Heading 3','Title','Caption'):
    s=doc.styles[name];s.font.name='Times New Roman';s.font.color.rgb=RGBColor(0,0,0)
    s._element.get_or_add_rPr().append(OxmlElement('w:rFonts')) if s._element.get_or_add_rPr().find(qn('w:rFonts')) is None else None
    s._element.rPr.find(qn('w:rFonts')).set(qn('w:eastAsia'),'黑体' if name.startswith('Heading') or name=='Title' else '宋体')
    s.font.size=Pt(12)
norm=doc.styles['Normal'].paragraph_format
norm.line_spacing=1.5; norm.first_line_indent=Pt(24); norm.space_after=Pt(0);norm.widow_control=True
for lev,sz in [(1,16),(2,14),(3,12)]:
    s=doc.styles[f'Heading {lev}'];s.font.size=Pt(sz);s.font.bold=True
    f=s.paragraph_format;f.first_line_indent=Pt(0);f.space_before=Pt(15 if lev>1 else 0);f.space_after=Pt(9);f.keep_with_next=True
    if lev==1: f.page_break_before=True;f.alignment=WD_ALIGN_PARAGRAPH.CENTER
for n in ['FrontTitle','Reference','SmallText','TableText']:
    s=doc.styles.add_style(n,1);s.base_style=doc.styles['Normal']
doc.styles['FrontTitle'].font.size=Pt(16);doc.styles['FrontTitle'].font.bold=True
doc.styles['FrontTitle'].paragraph_format.first_line_indent=Pt(0)
doc.styles['FrontTitle'].paragraph_format.alignment=WD_ALIGN_PARAGRAPH.CENTER
doc.styles['FrontTitle'].paragraph_format.space_after=Pt(18)
doc.styles['Reference'].paragraph_format.first_line_indent=Pt(-22)
doc.styles['Reference'].paragraph_format.left_indent=Pt(22)
doc.styles['Reference'].paragraph_format.line_spacing=1.25
doc.styles['Reference'].paragraph_format.space_after=Pt(6)
doc.styles['Reference'].font.size=Pt(10.5)
for n in ['SmallText','TableText']:
    s=doc.styles[n];s.font.size=Pt(10.5);s.paragraph_format.first_line_indent=Pt(0);s.paragraph_format.line_spacing=1.15

def config_section(sec):
    sec.page_width=Cm(21);sec.page_height=Cm(29.7)
    sec.top_margin=Cm(2.5);sec.bottom_margin=Cm(2.5);sec.left_margin=Cm(3);sec.right_margin=Cm(2.5)
    sec.header_distance=Cm(1.3);sec.footer_distance=Cm(1.4)
config_section(doc.sections[0])
def field(p,instruction):
    r=p.add_run();f=OxmlElement('w:fldSimple');f.set(qn('w:instr'),instruction)
    rr=OxmlElement('w:r');tt=OxmlElement('w:t');tt.text='';rr.append(tt);f.append(rr);r._r.addnext(f)
def page_number(sec,fmt,start):
    n=OxmlElement('w:pgNumType');n.set(qn('w:fmt'),fmt);n.set(qn('w:start'),str(start));sec._sectPr.append(n)
    sec.footer.is_linked_to_previous=False
    p=sec.footer.paragraphs[0];p.alignment=WD_ALIGN_PARAGRAPH.CENTER;p.paragraph_format.first_line_indent=Pt(0)
    field(p,'PAGE')
def header(sec):
    sec.header.is_linked_to_previous=False;p=sec.header.paragraphs[0];p.alignment=WD_ALIGN_PARAGRAPH.CENTER;p.paragraph_format.first_line_indent=Pt(0)
    setfont(p.add_run('本科毕业论文　基于ESP32-S3与Android的智能门锁系统'),size=9)

def plain(text,style=None):
    p=doc.add_paragraph(style=style);p.alignment=WD_ALIGN_PARAGRAPH.JUSTIFY
    for token in re.split(r'(\[\d+(?:[—–\-,，]\d+)*\])',text):
        if not token: continue
        r=p.add_run(token.replace('`','').replace('**',''))
        size=10.5 if style in ('Reference','SmallText','TableText') else 12
        setfont(r,size=size)
        if re.fullmatch(r'\[\d+(?:[—–\-,，]\d+)*\]',token) and style!='Reference':
            r.font.superscript=True;r.font.size=Pt(9)
    return p

def centered(t,size,bold=False):
    p=doc.add_paragraph();p.alignment=WD_ALIGN_PARAGRAPH.CENTER;p.paragraph_format.first_line_indent=Pt(0)
    setfont(p.add_run(t),name='黑体' if bold else '宋体',size=size,bold=bold);return p

doc.add_paragraph().paragraph_format.space_after=Pt(35)
centered('本科毕业论文',28,True).paragraph_format.space_after=Pt(38)
centered('基于ESP32-S3与Android的',20,True)
centered('智能门锁系统设计与实现',20,True).paragraph_format.space_after=Pt(20)
centered('Design and Implementation of a Smart Door Lock System',12)
centered('Based on ESP32-S3 and Android',12).paragraph_format.space_after=Pt(32)
for label in ['学　　校','学　　院','专　　业','姓　　名','学　　号','指导教师']:
    centered(label+'：________________________',14).paragraph_format.space_after=Pt(12)
centered('2026 年 11 月',14).paragraph_format.space_before=Pt(20)

front=doc.add_section(WD_SECTION_START.NEW_PAGE);config_section(front);header(front);page_number(front,'upperRoman',1)
doc.add_paragraph('摘　要','FrontTitle')
for t in abstract.split('\n\n'): plain(t)
p=plain('关键词：智能门锁；ESP32-S3；Android；生物认证；HTTPS 中继；证据验证');p.paragraph_format.space_before=Pt(12)
doc.add_page_break();doc.add_paragraph('ABSTRACT','FrontTitle')
for t in english.split('\n\n'):
    p=plain(t);p.paragraph_format.first_line_indent=Pt(0);p.paragraph_format.space_after=Pt(9)
plain('Keywords: smart door lock; ESP32-S3; Android; biometric authentication; HTTPS relay; evidence-based verification')
doc.add_page_break();doc.add_paragraph('目　录','FrontTitle')
p=doc.add_paragraph();p.paragraph_format.first_line_indent=Pt(0);field(p,'TOC \\o "1-2" \\h \\z \\u')
main=doc.add_section(WD_SECTION_START.NEW_PAGE);config_section(main);header(main);page_number(main,'decimal',1)

def table(rows):
    rows=[[c.strip().replace('`','') for c in x.strip().strip('|').split('|')] for x in rows]
    rows=[r for r in rows if not all(re.fullmatch(r':?-+:?',c.replace(' ','')) for c in r)]
    n=len(rows[0]); tb=doc.add_table(rows=0,cols=n);tb.alignment=WD_TABLE_ALIGNMENT.CENTER;tb.autofit=False
    widths=([4.1,4.0,7.4] if n==3 and rows[0][0]=='数据项目' else [3.7,6.6,5.2] if n==3 else [5,2.1,2.4,6])
    widths=[x/sum(widths)*15.5 for x in widths]
    for col,w in zip(tb.columns,widths): col.width=Cm(w)
    borders=OxmlElement('w:tblBorders')
    for edge in ['top','left','bottom','right','insideH','insideV']:
        x=OxmlElement('w:'+edge);x.set(qn('w:val'),'single');x.set(qn('w:sz'),'4');x.set(qn('w:color'),'D9D9D9');borders.append(x)
    tb._tbl.tblPr.append(borders)
    for ri,row in enumerate(rows):
        rr=tb.add_row();trpr=rr._tr.get_or_add_trPr();trpr.append(OxmlElement('w:cantSplit'))
        if ri==0: trpr.append(OxmlElement('w:tblHeader'))
        for ci,text in enumerate(row):
            cell=rr.cells[ci];cell.width=Cm(widths[ci]);cell.vertical_alignment=WD_CELL_VERTICAL_ALIGNMENT.CENTER
            tcpr=cell._tc.get_or_add_tcPr();mar=OxmlElement('w:tcMar')
            for side in ['top','bottom','left','right']:
                pad='55' if rows[0][0]=='数据项目' and side in ['top','bottom'] else '85'
                x=OxmlElement('w:'+side);x.set(qn('w:w'),pad);x.set(qn('w:type'),'dxa');mar.append(x)
            tcpr.append(mar)
            if ri==0:
                shade=OxmlElement('w:shd');shade.set(qn('w:fill'),'EEEEEE');tcpr.append(shade)
            p=cell.paragraphs[0];p.style=doc.styles['TableText'];p.alignment=WD_ALIGN_PARAGRAPH.CENTER if (ri==0 or (n==4 and ci in [1,2])) else WD_ALIGN_PARAGRAPH.LEFT
            if ri==0 or ri==len(rows)-2:p.paragraph_format.keep_with_next=True
            setfont(p.add_run(text),size=10.5,bold=ri==0)
    doc.add_paragraph().paragraph_format.space_after=Pt(3)

def markdown(t,first_chapter=False):
    ls=t.splitlines();i=0
    while i<len(ls):
        l=ls[i].strip()
        if not l: i+=1;continue
        if l.startswith('|'):
            rr=[]
            while i<len(ls) and ls[i].strip().startswith('|'):rr.append(ls[i]);i+=1
            table(rr);continue
        if l.startswith('#'):
            level=len(l)-len(l.lstrip('#'));p=doc.add_paragraph(l[level:].strip(),f'Heading {min(level,3)}')
            if first_chapter and level==1:p.paragraph_format.page_break_before=False
            for r in p.runs:setfont(r,'黑体',16 if level==1 else 14 if level==2 else 12,True)
        elif l.startswith('!['):
            m=re.fullmatch(r'!\[(.*)\]\((.*)\)',l)
            p=doc.add_paragraph();p.paragraph_format.first_line_indent=Pt(0);p.alignment=WD_ALIGN_PARAGRAPH.CENTER;p.paragraph_format.keep_with_next=True
            p.add_run().add_picture(str(ROOT/m[2]),width=Cm(15.3))
            p=doc.add_paragraph(m[1],'Caption');p.paragraph_format.first_line_indent=Pt(0);p.alignment=WD_ALIGN_PARAGRAPH.CENTER;p.paragraph_format.space_after=Pt(9)
            for r in p.runs:setfont(r,size=10.5)
        elif re.match(r'^表\d+-\d+\s',l):
            p=doc.add_paragraph(l,'Caption');p.alignment=WD_ALIGN_PARAGRAPH.CENTER;p.paragraph_format.first_line_indent=Pt(0);p.paragraph_format.keep_with_next=True
            for r in p.runs:setfont(r,size=10.5)
        else: plain(l)
        i+=1

for i,t in enumerate(chapters): markdown(t,first_chapter=i==0)

doc.add_paragraph('参考文献','Heading 1')
for r in refs:plain(f"[{r['id']}] {r['entry']}",'Reference')

appendix = '''# 附录A 证据记录与复核说明

## A.1 采集基线

本轮记录时间为 2026年11月20日10时17分58秒（UTC+8）。证据对象为固件1.3.3、Android应用1.4.4、现有电脑上位机及Python中继。证据附件facts.json中的generic_config字段为“目标配置为空”的检查结果，true不表示远程功能已经启用。此次采集没有对真实门锁发送开锁请求，没有进行实体核心板或手机端到端测试。

源工程位于项目Source_code目录；可移交镜像来自经清理配置的handoff构建目录。论文正文中的软件参数与本次交付版本绑定，不适用于未经核查的其他分支或后续版本。接收方复核时应先核对版本和文件哈希，再执行测试脚本。

## A.2 文件指纹

固件LOCK.bin的SHA-256：4bfdd5b8354f0613a840886c521b46fb48b885d18c2d09eaac2daee07a1478b8。

LOCK-5.1.zip的SHA-256：43ca5af41159fb13fb633af3bc179692931e448b4f3fd28bdaa525404ce163b7。

压缩包完整性检查未发现CRC损坏成员。清单记录数6913，哈希不匹配数0。上述哈希用于核对本次讨论对象；若后续重建软件或修改文档导致文件更新，应重新生成并记录对应指纹。

## A.3 原始证据文件

evidence/facts.json保存结构化结果；evidence/regression_stdout.txt与regression_stderr.txt保存原始回归输出。work/collect_evidence.py记录采集逻辑。本论文没有将原始终端输出整页贴入正文，也没有把模拟设备的返回结果写成实际门锁动作成功。

回归入口为工程run_regression_tests.py。测试需要Python环境、主机C编译器及本机HTTP通信权限。工具依赖和路径应依据实际电脑调整；串口COM编号不是回归测试的前提。服务器健康检查使用GET /healthz，其响应只能证明该观察时刻接口可达。

# 附录B 功能验收记录表

以下为后续实物验收模板，状态均为待实测，不是已经完成的实验记录。执行人应填写设备、日期、输入、实际输出和原始日志位置，再得出是否满足预期的结论。

| 功能 | 验收输入与观察 | 当前实物状态 |
| --- | --- | --- |
| 本地密码与管理员 | 正误密码、锁定、超时、修改与掉电恢复 | 待实测 |
| RFID凭据 | 新增、允许卡、未知卡、删除后再刷 | 待实测 |
| 手机系统生物认证 | 正常认证、取消、系统模板变化与重新绑定 | 待实测 |
| 手机摄像头人脸 | 前后切换、录入、陌生人、删除与重启 | 待实测 |
| 外置指纹、人脸 | 核对型号、电源、协议后录入匹配删除 | 待实测 |
| 舵机与提示告警 | 独立供电、实际行程、声音和震动输入 | 待实测 |
| 远程协助开锁 | 不同网络、超时、断网、回执丢失 | 待实测 |
| 门磁 | 启用配置后确认门开关状态及断线表现 | 待实测 |

# 附录C 技术资料与文献检索方法

## C.1 正式参考文献的核验范围

正式参考文献15篇均提供知网期刊平台题录链接，已核对可见题名、作者、刊名、年卷期及页码，部分条目还列有DOI。文献核验表另外提供逐条链接和引用用途。此处的核验不代表已经取得每篇付费全文，也不代表完成学校要求的全部文献精读。正文仅利用可核实题录和摘要支持背景论述，没有移用这些论文的实验数据。

在中国知网检索时，选择学术期刊，以完整题名精确检索，再用作者和年份区分重名文章。若机构没有全文权限，可通过图书馆申请。提交前应按学校要求阅读所引全文、确认引用语境并复核格式；本文参考文献采用顺序编码和GB/T 7714的常见期刊著录形式，学校模板优先。

## C.2 官方技术资料

Android官方生物认证资料用于核对系统认证入口与应用职责；ESP-IDF的NVS和GPIO文档用于核对存储与接口约束；Render官方资料用于说明部署和免费实例的运行条件。这些网页单列为技术资料，不冒充知网期刊论文。网址与查阅日期见随附核验表，平台规则后续可能变化。

NXP的MFRC522数据手册用于核对13.56 MHz射频载波，采用Rev.3.9（2016年4月27日）版本。该值为制造商标称值，不是本项目实测射频结果。技术资料网址：https://www.nxp.com/docs/en/data-sheet/MFRC522.pdf，查阅日期为2026年11月20日。

## C.3 本文统计口径

正文长度以第1章至第9章中Unicode汉字数量统计；另行报告排除章节标题、图表标题和表格后连续段落的汉字数。英文、数字、标点和空格不算入该汉字统计。摘要、目录、参考文献和附录不用于凑足正文长度。学校对“字数”的统计口径可能不同，应以学校提交系统和最终模板为准。

# 致谢

本课题的设计与调试参考了芯片厂商、Android平台和开源工具提供的公开技术资料，相关期刊研究为方案比较和问题分析提供了依据，在此致谢。论文所列局限和待完成事项仍应在后续实验中逐项核实。

'''
markdown(appendix)
# 技术证据附录用紧凑字号，避免仅两行溢出形成整张空页。
in_appendix_a=False
for p in doc.paragraphs:
    if p.style.name=='Heading 1':in_appendix_a=p.text.startswith('附录A')
    if in_appendix_a and not p.style.name.startswith('Heading'):
        p.paragraph_format.line_spacing=1.15
        p.paragraph_format.space_after=Pt(5)
        p.paragraph_format.first_line_indent=Pt(21)
        for r in p.runs:setfont(r,size=10.5)
        if 'SHA-256' in p.text:
            p.alignment=WD_ALIGN_PARAGRAPH.LEFT
            p.paragraph_format.first_line_indent=Pt(0)
settings=doc.settings._element
uf=OxmlElement('w:updateFields');uf.set(qn('w:val'),'true');settings.append(uf)
doc.core_properties.title=TITLE;doc.core_properties.subject='本科毕业论文通用格式初稿；保留实物验收边界'
doc.core_properties.author='';doc.core_properties.keywords='ESP32-S3,Android,智能门锁,软件回归'
doc.save(OUT)

md = '# '+TITLE+'\n\n本科毕业论文（通用格式，封面个人信息留空）\n\n## 中文摘要\n\n'+abstract+'\n\n关键词：智能门锁；ESP32-S3；Android；生物认证；HTTPS 中继\n\n## ABSTRACT\n\n'+english+'\n\n'+'\n\n'.join(chapters)+'\n\n# 参考文献\n\n'+'\n\n'.join(f"[{r['id']}] {r['entry']}" for r in refs)+'\n\n'+appendix
(ROOT/(TITLE+'（具体数据补充版）.md')).write_text(md,encoding='utf-8')
body='\n'.join(chapters)
prose='\n'.join(l for l in body.splitlines() if not re.match(r'^(#|\||!\[|表\d+-\d+\s)',l))
stats={'body_han_including_headings_tables':len(re.findall('[\u4e00-\u9fff]',body)),'body_prose_han':len(re.findall('[\u4e00-\u9fff]',prose)),'references':len(refs),'original_diagrams':4,'reserved_photos_screenshots':len(placeholders),'tables':len(doc.tables),'docx':str(OUT),'generated_at':'2026-11-20'}
(ROOT/'字数与检查记录.json').write_text(json.dumps(stats,ensure_ascii=False,indent=2),encoding='utf-8')
with (ROOT/'参考文献核验表.csv').open('w',encoding='utf-8-sig',newline='') as f:
    w=csv.writer(f);w.writerow(['序号','参考文献','知网期刊平台链接','引用用途','核验范围','查阅日期'])
    for r in refs:w.writerow([r['id'],r['entry'],r['url'],r['use'],'可见题录与摘要；不等于全文精读','2026-11-20'])
verify='# 参考文献核验表\n\n核验范围：知网期刊平台可见题录、摘要和出版信息。未声明已下载或精读全部付费全文。正式引用前请通过学校图书馆进一步阅读全文。所有条目均早于或截至2026年11月20日。\n\n'
for r in refs:verify+=f"## [{r['id']}] {r['title']}\n\n{r['entry']}\n\n[知网期刊平台题录]({r['url']})\n\n用途：{r['use']}。\n\n"
verify+='## 官方技术资料（不计入15篇期刊文献）\n\n'
for title,url in [('NXP MFRC522数据手册','https://www.nxp.com/docs/en/data-sheet/MFRC522.pdf'),('Android生物认证','https://developer.android.com/identity/sign-in/biometric-auth'),('ESP-IDF NVS','https://docs.espressif.com/projects/esp-idf/en/v5.5.5/esp32s3/api-reference/storage/nvs_flash.html'),('ESP32-S3 GPIO','https://docs.espressif.com/projects/esp-idf/en/stable/esp32s3/api-reference/peripherals/gpio.html'),('Render免费实例','https://render.com/docs/free'),('Render Web Service','https://render.com/docs/web-services')]:verify+=f'- [{title}]({url})，查阅日期2026-11-20。\n'
(ROOT/'参考文献核验表.md').write_text(verify,encoding='utf-8')
readme=f'''# 论文使用说明

主文件：{OUT.name}。封面学校、学院、专业、姓名、学号及指导教师留空。采用通用本科格式，非特定学校模板。

正文连续段落汉字数：{stats['body_prose_han']}；第1—9章含标题及表格汉字数：{stats['body_han_including_headings_tables']}。统计不含摘要、目录、文献与附录，英文数字标点不计入汉字。

正式参考文献15篇，另附逐条知网题录链接。核验题录和摘要不等于全文阅读，请在提交前依照学校要求精读所引文献。

本文如实报告软件回归、文件一致性和服务器健康检查；实体板、手机完整验收和外置指纹及人脸模块尚待实测。没有编造识别率、成功率、时延、电流或电压。请取得实物后按第7章与附录B补全测试，再评估是否作为最终答辩稿。

Word目录为自动目录。内容修改后可在Word/WPS中全选并更新域，再检查目录页码。学校模板优先于本通用排版。

Markdown为可编辑文本源；figures保存原创流程图；evidence保存本轮原始证据；work保存分章草稿和生成程序；排版检查图像不属于论文正文。
'''
(ROOT/'论文使用说明.md').write_text(readme,encoding='utf-8')
assert stats['body_prose_han']>=25000,stats
assert len(refs)==15
assert {int(x) for x in re.findall(r'\[(\d+)\]',body)}.issubset(set(range(1,16)))
print(json.dumps(stats,ensure_ascii=True,indent=2))
