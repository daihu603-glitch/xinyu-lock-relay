# 《心雨》MV 分镜脚本 —— 方案二《只淋我的雨》

- 成品时长：4:29（269 秒）｜画幅 16:9｜共 34 镜｜风格：魔幻写实 + 35mm 胶片
- 核心视觉钩子：**全世界的雨只下在他一个人身上**；透明伞全程不撑开，直到终章唯一一次撑开——雨停。

---

## 一、全局一致性（每条提示词里已内嵌，不要删）

每条英文提示词都自带以下三件套，生成任何一镜时保持原句不动，只改 ACTION/CAMERA/LIGHT：

1. **风格句**：`Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9.`
2. **男主句**：`the young man: mid-20s East Asian, short black hair, oversized oatmeal knit sweater, dark wide trousers, white sneakers, holding a closed transparent umbrella`
3. **雨规则句**：`heavy rain falls ONLY on him inside a vertical column about 2 meters wide with a sharp visible boundary; the surrounding world is completely dry and bathed in warm golden sunlight`

**变体规则（只在对应段落替换）：**
- 记忆段（S04/S06/S15）用**记忆句**替换雨规则句：`flashback memory: the whole world is warm, dry and golden, no rain anywhere`；女主句：`the girl: early-20s East Asian, long black hair, warm smile, light summer dress, always in dry golden sunlight`
- 终章反规则（S30–S32）用**反转句**：`INVERTED WORLD: heavy rain falls on the entire city EXCEPT the small dry circle under his transparent umbrella`

**通用负面提示词（每次都带）：**
`no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column, no visible cloud in the sky above the column`

---

## 二、使用方法（MUSE 工作流）

1. **先关键帧后视频**：优先用已有概念图 `vibe_images\mv-concept-2-surreal-rain_1796105961909_ccf139db.png` 作为 S01/S02 的首帧参考（图生视频），一致性最稳。其余关键镜头可先用文生图出首帧再图生视频。
2. **一镜一条**：一个提示词只描述一个动作、一个机位；单镜生成 8–10 秒，够用就截取。
3. **固定 seed**：如果 MUSE 支持，同一段落的镜头沿用同一 seed + 同一男主描述句。
4. **每镜出 2–3 版**：雨柱边界是最容易漂移的元素，挑"边界清晰、全世界确实干燥"的那版。
5. **先验证后量产**：建议先只做 S01、S09、S15、S22、S28、S30 六镜验证风格成立，再批量生成其余。

---

## 三、分镜表

### 段落 1｜前奏 0:00–0:20（钢琴独白）

**S01｜0:00–0:08｜8s｜大远景·缓推**
晴日午后金色大道，人流穿行，世界干燥温暖；画面正中央，一柱大雨凭空落在空地上，柱内无人。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. A sunlit city avenue in golden late afternoon, crowds walking on dry pavement; in the exact center of frame a single vertical column of heavy rain about 2 meters wide falls on the empty ground, with a sharp visible boundary between the dark blue-gray rain and the warm dry sunlit world around it. CAMERA: slow dolly push-in, wide symmetrical composition. LIGHT: warm golden backlight. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column, no visible cloud in the sky above the column
```

**S02｜0:08–0:14｜6s｜全景·环绕**
他站在雨柱中央，低头淋雨，干燥的黄叶只在柱内飞旋。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black hair, oversized oatmeal knit sweater, dark wide trousers, white sneakers, holding a closed transparent umbrella. He stands head bowed in the middle of a dry sunlit avenue, heavy rain falls ONLY on him inside a vertical column about 2 meters wide with a sharp visible boundary; the surrounding world is completely dry and bathed in warm golden sunlight; dry amber leaves swirl inside his rain column only. CAMERA: slow 90-degree orbit around him. LIGHT: cool blue-gray inside the column, warm gold outside. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column, no visible cloud in the sky above the column
```

**S03｜0:14–0:20｜6s｜特写·固定**
湿发贴额，闭眼，透明伞从指间垂着；雨滴在浅景深里成光斑。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Close-up of the young man: mid-20s East Asian, short black wet hair flattened by rain, oversized oatmeal knit sweater, eyes closed, jaw tight with restrained sorrow, rain falls ONLY on him inside a vertical column with a sharp visible boundary; the closed transparent umbrella hangs loosely from two fingers. CAMERA: static close-up, shallow depth of field, rain bokeh. LIGHT: soft cool key light on his face. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column, no visible cloud in the sky above the column
```

### 段落 2｜主歌一 0:20–1:09（橡树·圣诞卡·装傻）

**S04｜0:20–0:28｜8s｜记忆·手持**
（记忆）绿橡树+白竹篱笆，她在阳光里举着手机拍风景，他在一旁看着她笑。全片唯一"世界完整"的画面之一。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. flashback memory: the whole world is warm, dry and golden, no rain anywhere. A sunny park with a green oak tree beside a white picket fence; the girl: early-20s East Asian, long black hair, warm smile, light summer dress, raises her phone to take a picture, laughing in golden sunlight; the young man: mid-20s East Asian, short black dry hair, oversized oatmeal knit sweater, watches her from off-center. CAMERA: gentle handheld, 35mm. LIGHT: warm summer gold, soft lens flare. no text, no watermark, no logo, no cartoon or anime style
```

**S05｜0:28–0:36｜8s｜过肩→变焦**
（现实）他坐在秋橡树下长椅的雨柱里写明信片，雨水晕开墨迹，唯独画上的她保持干燥。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black hair, oversized oatmeal knit sweater, dark wide trousers, sits on a park bench under an autumn oak tree writing a postcard, heavy rain falls ONLY on him inside a vertical column about 2 meters wide with a sharp visible boundary; the surrounding world is completely dry and bathed in warm golden sunlight; raindrops smear the wet ink on the postcard except the small hand-drawn portrait of a smiling girl, which stays perfectly dry. CAMERA: over-the-shoulder onto the postcard, rack focus to his face. LIGHT: cold blue-gray rain vs golden autumn background. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column, no visible cloud in the sky above the column
```

**S06｜0:36–0:44｜8s｜记忆·静态**
（记忆）圣诞夜，她把圣诞卡塞进他手里，彩灯虚化成光斑，两人干燥大笑。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. flashback memory: the whole world is warm, dry and golden, no rain anywhere. A cozy Christmas living room with fairy lights; the girl: early-20s East Asian, long black hair, warm smile, hands a red Christmas card to the young man: mid-20s East Asian, short black dry hair, oversized oatmeal knit sweater; both laugh, dry and happy. CAMERA: static warm tableau, 35mm, bokeh background. LIGHT: tungsten warmth, christmas lights bokeh. no text, no watermark, no logo, no cartoon or anime style
```

**S07｜0:44–0:52｜8s｜镜面·缓推**
浴室镜前，他盯着自己的胡渣；镜子里的他也淋着雨，窗外街道却是晴的。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, light stubble, oversized oatmeal knit sweater, stares at his own reflection in a bathroom mirror; heavy rain falls ONLY on him inside a vertical column with a sharp visible boundary — the rain continues inside the mirror reflection too; through the frosted window behind him the street is completely dry and sunlit. CAMERA: slow push-in on the mirror reflection. LIGHT: cold bathroom light against warm window glow. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S08｜0:52–1:00｜8s｜微距**
他在室内雨柱里翻看照片：雨水打湿桌面和一切，唯独她的照片干燥完好。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, sits at a table inside his indoor rain column flipping through printed photos; heavy rain falls ONLY on him with a sharp visible boundary; raindrops soak the table and everything on it, yet every photo of the smiling girl stays perfectly dry as if water refuses to touch her image. CAMERA: macro inserts of raindrops landing around the untouched photo. LIGHT: cool rain shadow vs warm photo tones. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S09｜1:00–1:09｜9s｜侧面跟拍**
他走在人行道上，行人从雨柱边界绕开、侧目；他扬起一个"没事"的假笑（装傻）。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, dark wide trousers, white sneakers, walks down a crowded sidewalk carrying a closed transparent umbrella; heavy rain falls ONLY on him inside a vertical column about 2 meters wide with a sharp visible boundary; the surrounding world is completely dry and bathed in warm golden sunlight, passersby step around the edge of his rain and stare; he lifts a faint pretending smile. CAMERA: steady lateral tracking shot, 35mm. LIGHT: golden afternoon outside, cool rain on him. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column, no visible cloud in the sky above the column
```

### 段落 3｜副歌一 1:09–1:49（泡花茶·守着电话·泪晕开明信片）

**S10｜1:09–1:17｜8s｜对称纵深**
他摆西餐刀叉练"她回来那顿饭"，热花茶冒着汽；对面的空椅子刚好在雨柱边界之外，干燥完好。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, sets a dinner table for two practicing knife and fork placement, a cup of flower tea steams; heavy rain falls ONLY on him inside a vertical column with a sharp visible boundary; the empty chair opposite stands just outside the column boundary, perfectly dry. CAMERA: wide symmetrical shot straight down the table. LIGHT: warm lamp glow outside the column, cool rain shadow inside. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S11｜1:17–1:25｜8s｜大全景·缓推**
空荡的公寓，一人一椅淋在雨里；电话响起，他起得太急，椅子翻倒。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Wide shot of a sparse empty apartment at night: the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, sits alone at the dinner table, heavy rain falls ONLY on him inside a vertical column with a sharp visible boundary, the opposite chair empty and dry; a phone rings, he stands up too fast and the chair topples; his rain intensifies. CAMERA: static wide with a very slow zoom. LIGHT: dim evening, single warm lamp. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S12｜1:25–1:33｜8s｜中景→屏幕特写→拉回**
电话贴耳，只有雨声；屏幕上"无信号"；雨柱在他四周涨成倾盆。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, holds a phone to his ear hearing only rain static, then slowly lowers it; heavy rain falls ONLY on him inside a vertical column that swells into a downpour with a sharp visible boundary. CAMERA: slow push-in to the phone screen showing no signal bars, then pull back. LIGHT: cold blue interior. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S13｜1:33–1:41｜8s｜微距**
明信片落在湿地面上，雨滴砸开，她的字迹晕成一团蓝，唯独卡上画的小人干燥微笑。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Extreme close-up: a handwritten postcard lies on a wet floor, raindrops burst on it; the blue ink handwriting blooms and bleeds, but the small drawn figure of a smiling girl on the card stays perfectly dry. heavy rain falls ONLY around with a sharp visible boundary. CAMERA: macro 100mm, very shallow depth. LIGHT: soft cool key. no text readable, no watermark, no logo, no cartoon or anime style
```

**S14｜1:41–1:49｜8s｜单框双时区**
同一画面被光切开：左半他淋着夜雨，右半墙上她的照片亮着"异地晨光"——伤心没有时差。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. One frame split by light: on the left, the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, drenched in night rain that falls ONLY on him with a sharp visible boundary; on the right, the wall with a photo of a smiling girl glowing in warm morning-sun tones, as if a different time zone lives on the wall. CAMERA: locked-off wide. LIGHT: split cold night blue / warm morning gold. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

### 段落 4｜间奏 1:49–1:56（全片唯一的"淋到她的雨"）

**S15｜1:49–1:56｜7s｜升格慢镜·低角度**
（记忆·慢动作）雨后初晴的街，她把透明伞塞进他手里，转身跑进雨里大笑——金色逆光里，雨在她发梢像火星一样亮。这是全片唯一一场淋到她的雨。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. flashback memory: golden backlight. Slow motion, 120fps: on a street after light rain, the girl: early-20s East Asian, long black hair, warm smile, light summer dress, pushes her transparent umbrella into the hands of the young man: mid-20s East Asian, short black hair, oversized oatmeal knit sweater, then turns and runs into the falling rain laughing; raindrops glow like sparks on her hair in strong golden backlight — the only moment rain ever touches her. CAMERA: slow motion, low angle, lens flare. LIGHT: strong golden backlight. no text, no watermark, no logo, no cartoon or anime style
```

### 段落 5｜主歌二 1:56–2:46（接雨浇花·花还是枯了）

**S16｜1:56–2:04｜8s｜窗侧大全景·固定**
他在雨柱里做饭，蒸汽和雨混在一起；对面楼的窗子里，别人家的晚饭干燥温暖。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, cooks in a small kitchen, steam rising and mixing with the rain that falls ONLY on him inside a vertical column with a sharp visible boundary; through his window, the neighbor's windows across the street glow with dry warm dinner scenes. CAMERA: static wide from the window side. LIGHT: warm stove glow vs cool rain. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S17｜2:04–2:12｜8s｜横移**
窗台上排满贴着日期的玻璃罐，罐里盛着微微发蓝的"心里的雨"；他把新罐伸进雨柱接满。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, holds a new glass jar under the stream of his indoor rain column, filling it; on the windowsill a row of labeled glass jars filled with faintly glowing blue rainwater; heavy rain falls ONLY on him with a sharp visible boundary. CAMERA: lateral tracking across the jars. LIGHT: cool glow from the jars. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S18｜2:12–2:20｜8s｜中近景**
黄昏阳台，他捧着玻璃罐，小心翼翼地用"心里的雨"浇她留下的那盆花。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. At dusk on a small balcony, the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, gently waters a potted flower with a jar of collected rainwater, careful and tender; heavy rain falls ONLY on him inside a vertical column with a sharp visible boundary, the rest of the city dry in violet dusk. CAMERA: medium close shot. LIGHT: violet dusk with warm street lamps. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S19｜2:20–2:28｜8s｜延时摄影**
花在雨里还是枯了；一片花瓣脱落，短暂上浮后坠落。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Time-lapse: a potted flower wilts inside the rain that falls ONLY on it in a vertical column with a sharp visible boundary; one petal detaches, floats briefly upward in the updraft, then falls. CAMERA: fixed time-lapse wide shot. LIGHT: daylight shifting from warm to gray. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S20｜2:28–2:37｜9s｜高角度俯降**
他抱着枯花盆坐在阳台雨柱里，脚下城市华灯初上，干燥温暖。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. High angle: the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, sits on a balcony floor hugging a wilted potted flower, heavy rain falls ONLY on him inside a vertical column with a sharp visible boundary; around the dry evening city lights warm up one by one. CAMERA: high angle slowly descending. LIGHT: city dusk, amber windows. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S21｜2:37–2:46｜9s｜微距**
地板上翻开她的相册，湿手指伸向她的脸——雨水像碰到玻璃一样绕开她的影像。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. On the floor, the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, opens a photo album inside his indoor rain column; when his wet fingers reach toward the smiling girl's face in a photo, rainwater bends around her image as if glass repels water, keeping her perfectly dry. CAMERA: macro on the approaching fingers and photo. LIGHT: warm lamp vs cool rain. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

### 段落 6｜副歌二 2:46–3:26（倒雨蒸发·寒风·冻住的鲜花）

**S22｜2:46–2:55｜9s｜墙面横移**
夜：整面墙钉满她的照片和明信片，像一幅画；他站在室内倾盆大雨里，墙上每一张图像都干燥。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Night: a wall covered with postcards and photos of a smiling girl arranged like a gallery; the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, stands before it in his indoor downpour, heavy rain falls ONLY on him with a sharp visible boundary; every image on the wall stays perfectly dry. CAMERA: slow lateral dolly along the wall. LIGHT: the images glow warm against cold rain blue. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S23｜2:55–3:03｜8s｜侧面微距**
他举起一罐雨，缓缓倒向她的照片——水流在触到照片前化作蒸汽。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, lifts a jar of glowing blue rainwater and pours it slowly toward a photo of a smiling girl pinned on the wall; the stream evaporates into steam just before touching her image. heavy rain falls ONLY on him with a sharp visible boundary. CAMERA: side macro of the stream and the photo. LIGHT: steam catching warm light. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S24｜3:03–3:11｜8s｜俯拍→落地**
他把整罐倒尽——依然碰不到她；膝盖一软，跪进自己的倾盆大雨里。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, empties the whole jar desperately toward the photo, but nothing touches her; his knees give and he kneels in his own downpour, head bowed, jar empty. heavy rain falls ONLY on him inside a vertical column with a sharp visible boundary. CAMERA: slow overhead shot descending to ground level. LIGHT: cold blue with a single warm glow from the photo. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S25｜3:11–3:19｜8s｜窗外远景·固定**
从窗外夜色看进去：黑暗公寓里一小柱雨；院里的树枝在寒风中摇晃（寒风经过院子里的枝桠）。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Exterior night view from across the street: inside a dark apartment window, a small vertical rain column around a kneeling man with a sharp visible boundary; bare tree branches in the courtyard shake in cold wind, amber streetlights. CAMERA: static distant exterior wide shot. LIGHT: amber streetlight against blue window glow. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S26｜3:19–3:26｜7s｜微距**
他手里那束旧花在冷雨里结了薄霜，花瓣僵硬（也冷却了我手中的鲜花）。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Extreme close-up: the hands of a young man holding an old bouquet of flowers covered in thin frost, petals rigid with ice, inside cold rain that falls ONLY on him with a sharp visible boundary. CAMERA: macro on frosted petals, shallow depth. LIGHT: cold blue key light. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

### 段落 7｜终章副歌 3:26–4:15（撑开伞——雨停）

**S27｜3:26–3:35｜9s｜低角度**
黎明的空街，雨柱比任何时候都重；他把伞举到头顶，停住，犹豫。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Dawn on an empty city street: the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, stands in his rain column heavier than ever, and slowly raises the closed transparent umbrella above his head, hesitating. heavy rain falls ONLY on him inside a vertical column about 2 meters wide with a sharp visible boundary; the surrounding world is completely dry. CAMERA: low angle hero shot. LIGHT: pale dawn light. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S28｜3:35–3:44｜9s｜升格·推脸（全片转折点）**
慢动作：伞撑开——雨瞬间停了。雨滴在半空凝滞一拍，然后消失。他人生第一次是干的。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Slow motion, 120fps: the young man: mid-20s East Asian, short black wet hair, oversized oatmeal knit sweater, opens a transparent umbrella above his head — the heavy rain that fell ONLY on him STOPS instantly, remaining raindrops freeze mid-air for one beat then vanish; he stands dry for the first time, inside a small dry circle with a sharp boundary against the dry world. CAMERA: 120fps slow push-in on his stunned face. LIGHT: dawn light breaking golden on him. no text, no watermark, no logo, no cartoon or anime style, no other person inside the rain column
```

**S29｜3:44–3:53｜9s｜伞内仰视 POV**
透过透明伞面仰望：金色天空里，她在阳光下大笑的脸像一道柔软的投影。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. POV from under a transparent umbrella looking up: through the canopy, the golden dawn sky holds the soft projected image of a smiling girl's face: early-20s East Asian, long black hair, warm smile, in dry golden sunlight, like a memory floating in light. CAMERA: static POV with subtle breathing motion. LIGHT: golden dawn. no text, no watermark, no logo, no cartoon or anime style
```

**S30｜3:53–4:02｜9s｜高角度揭示（规则反转）**
反打全景：此刻全城倾盆大雨——唯独他伞下那一小圈干燥金黄；楼、街、人群全在淋雨。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. INVERTED WORLD: a high wide shot revealing the entire city pouring with heavy rain — towers, streets, fleeing crowds all drenched — EXCEPT the small dry golden circle under one transparent umbrella held by the young man: mid-20s East Asian, short dry black hair, oversized oatmeal knit sweater, standing calmly at the center. CAMERA: high wide reveal shot. LIGHT: dark stormy blue city vs warm dry circle. no text, no watermark, no logo, no cartoon or anime style
```

**S31｜4:02–4:11｜9s｜正面跟拍**
他撑着伞穿过落雨的城市，人群四散避雨；伞下的他哭着笑了——终于有眼泪落下，是自己的泪，不是雨。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. INVERTED WORLD: the young man: mid-20s East Asian, short dry black hair, oversized oatmeal knit sweater, walks forward under a transparent umbrella through a city pouring with heavy rain; crowds dash for cover around him; under his umbrella he cries and smiles at once, his own tears finally falling — his tears, not rain. CAMERA: steady frontal tracking. LIGHT: cool storm tones with a warm glow under the umbrella. no text, no watermark, no logo, no cartoon or anime style
```

**S32｜4:11–4:15｜4s｜极限微距**
一滴泪从下颌坠落，落在伞圈内干燥的地面上，绽开。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Extreme macro at ground level inside a small dry circle under an umbrella: a single tear falls from above and lands on the dry pavement, blooming tiny. CAMERA: extreme macro, ground level. LIGHT: soft diffused. no text, no watermark, no logo, no cartoon or anime style
```

### 段落 8｜尾奏 4:15–4:29（雨停之后）

**S33｜4:15–4:22｜7s｜升镜**
清晨空街，雨停了；透明伞收拢着，独自斜靠在篱笆柱上；地面留着一圈环形干印——雨柱曾经站过的地方。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. An empty morning street after rain: the transparent umbrella stands closed, leaning alone against a white fence post; on the wet ground a perfect ring-shaped dry circle where the rain column used to stand; morning sun rises. CAMERA: slow crane up. LIGHT: clean golden sunrise. no text, no watermark, no logo, no cartoon or anime style
```

**S34｜4:22–4:29｜7s｜航拍拉远·淡出**
航拍拉远：湿地面上那圈干印，正中央放着一朵新鲜的花；阳光破云。黑场。
```
Cinematic magical-realist music video, 35mm film look, fine film grain, photorealistic textures, high dynamic range, 16:9. Aerial pull-back rising over an empty street after rain: on the wet ground a ring-shaped dry circle, a single fresh flower laid in its center, sunlight breaking through clouds over the waking city. CAMERA: drone pull-back, slow. LIGHT: sunrise gold. no text, no watermark, no logo, no cartoon or anime style
```

---

## 四、剪辑与音乐对位

- **情绪曲线**：前奏压抑（S01–S03）→ 主歌「日常里装傻」→ 副歌一「接不到的电话」爆发 → 间奏 S15 是全片唯一的暖点（淋到她的雨），必须放在节拍最空的那一拍 → 主歌二「徒劳的努力」→ 副歌二「跪地」最低点 → 终章 S28 撑伞是全片唯一一次"规则反转"，切换点对准"心里的雨倾盆而下"第一句。
- **对位锚点**：S10 起画对准副歌一进歌；S28 撑开伞的瞬间对准 3:35 左右最后一段副歌进歌（以你手上的音源实测微调）。
- **剪辑纪律**：雨柱在每镜必须完整入画或明确出画，禁止雨柱"半截消失"的镜头，否则世界观会露馅。

## 五、风险与备选

| 镜号 | 风险 | 备选 |
|---|---|---|
| S07 镜中雨 | 反射+雨双层效果易崩 | 改为：镜面起雾，他用手指在雾上画出她的轮廓 |
| S21 水绕开照片 | 物理效果 AI 难做 | 改为：她的照片永远反光发光，雨滴靠近即蒸发 |
| S13 墨迹晕开但小人干燥 | 文字渲染易出错 | 提示词里已加 no text readable；再崩则改为纯晕开水彩 |
| S28 雨滴半空凝滞 | 复杂特效 | 降级为：雨柱"啪"地截断消失，干净利落 |
| 全片 | 男主换脸/换衣 | 所有提示词锁定同一男主句；图生视频用同一参考图 |

## 六、建议优先试产的 6 镜（验证风格）

S01（世界观建立）→ S09（人群互动+雨柱边界）→ S15（唯一暖点）→ S22（照片墙+室内雨）→ S28（撑伞转折）→ S30（反转全景）。

这 6 镜成立，全片风格就成立了；任何一镜连崩 3 次就启用备选方案。
