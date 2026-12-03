from pathlib import Path
import json, subprocess, re, hashlib
from PIL import Image, ImageDraw, ImageFont
from pdf2image import convert_from_path, pdfinfo_from_path
ROOT=Path(__file__).resolve().parents[1]
poppler=r'C:\Program Files\WindowsApps\OpenAI.CodexPrimaryRuntime.v26-1118-904-0_26.1118.904.0_x64__3k8sg7r9htsxt\dependencies\native\poppler\Library\bin'
pdf=ROOT/'work/thesis-review.pdf'
render=ROOT/('work/render_'+hashlib.sha256(pdf.read_bytes()).hexdigest()[:12]);render.mkdir(exist_ok=True)
info=pdfinfo_from_path(str(pdf),poppler_path=poppler)
pages=info['Pages']
for first in range(1,pages+1,6):
    if all((render/f'page-{i:02d}.png').exists() for i in range(first,min(first+6,pages+1))):continue
    ims=convert_from_path(str(pdf),dpi=110,first_page=first,last_page=min(first+5,pages),poppler_path=poppler,thread_count=2)
    for idx,im in enumerate(ims,first):im.save(render/f'page-{idx:02d}.png')
font=ImageFont.truetype(r'C:\Windows\Fonts\arial.ttf',20)
for first in range(1,pages+1,2):
    ims=[Image.open(render/f'page-{i:02d}.png').convert('RGB') for i in range(first,min(first+2,pages+1))]
    w,h=ims[0].size
    sheet=Image.new('RGB',(2*w,h+40),'#dddddd');draw=ImageDraw.Draw(sheet)
    for j,im in enumerate(ims):sheet.paste(im,(j*w,40));draw.text((j*w+20,10),f'PDF page {first+j}',font=font,fill='black')
    sheet.save(render/f'pair-{first:02d}.jpg',quality=92)
txt=ROOT/'work/qa-extracted.txt'
import pdfplumber
with pdfplumber.open(pdf) as dd:
    sp=[p.extract_text(layout=False) or '' for p in dd.pages]
    outside=[]
    for i,p in enumerate(dd.pages,1):
        bad=[c for c in p.chars if c['x0']<60 or c['x1']>p.width-55 or c['top']<22 or c['bottom']>p.height-25]
        if bad:outside.append({'page':i,'count':len(bad),'sample':''.join(c['text'] for c in bad[:60])})
text='\f'.join(sp);txt.write_text(text,encoding='utf-8')
report={'pages':pages,'render_dir':str(render),'page_characters':[len(p.strip()) for p in sp], 'replacement_characters':text.count('\ufffd'),'blank_page_numbers':[i+1 for i,p in enumerate(sp) if len(p.strip())<5],'outside_generous_page_bounds':outside}
(ROOT/'work/layout-check.json').write_text(json.dumps(report,ensure_ascii=False,indent=2),encoding='utf-8')
stats=json.loads((ROOT/'字数与检查记录.json').read_text(encoding='utf-8'));stats['rendered_pages']=pages
(ROOT/'字数与检查记录.json').write_text(json.dumps(stats,ensure_ascii=False,indent=2),encoding='utf-8')
print(json.dumps(report,ensure_ascii=True))
