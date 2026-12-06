# 03 配置文件与 LOGO 替换

## 1. 数据位置

系统优先使用卷标为 `TDA-DATA` 的 FAT32 分区，挂载到 `/data`：

| 路径 | 内容 |
| --- | --- |
| `/data/tda/config.ini` | 全部配置（设备信息、安全策略、密码哈希、三种显示模式） |
| `/data/tda/admin.log` | 操作日志（超过 512 KB 轮转为 `admin.log.1`） |
| `/data/tda/logo/` | 自定义 LOGO 候选目录；管理界面从此处选择 |
| `/data/tda/mode-disabled.*` | 本机禁用模式复制的自定义 LOGO |
| `/data/tda/mode-compliance.*` | 合规声明模式复制的自定义 LOGO |
| `/data/tda/mode-custom.*` | 用户自定义模式复制的自定义 LOGO |
| `/data/tda/custom-layout.ini` | 自定义布局导入/导出文件 |
| `/data/tda/install.log` | 最近一次“安装到硬盘”的详细日志 |

未检测到 `TDA-DATA` 时使用内存目录 `/run/tda/`，内容在重启/断电后丢失，
警示页会显示黄色持久化提示。

> FAT32 卷标必须**完全等于** `TDA-DATA`（大写，连字符）。分区可位于启动 U
> 盘、内置硬盘或任意移动硬盘；系统启动时扫描所有块设备并挂载第一个匹配项。

## 2. config.ini 格式

UTF-8、LF 换行、INI 风格。示例（省略 `[layout]` 的部分元素）：

```ini
# TDA disabled-device configuration
# UTF-8 text file. Edit through the administration UI.
version=1

[device]
dept=信息管理部
owner=张伟
asset_no=TDA-2024-0001
model=联想 ThinkCentre M90t
classification=内部
serial=SN-8F3A-2024-0917
note=设备已停用，请勿擅自开机或移动。如需恢复使用，请联系信息管理部门。

[display]
dept=1
owner=1
asset_no=1
model=1
classification=1
serial=1
note=1

[security]
shortcut=F2
poweroff_shortcut=F8
reboot_shortcut=F6
timeout=120
max_fails=5
lock_seconds=60
pw_salt=...
pw_hash=...
pw_iter=120000

[warning]
mode=disabled

[appearance]
logo=
logo_builtin=logo

[mode_disabled]
logo=
logo_builtin=logo
title_zh=本机已禁用
title_en=This device is disabled
footer_zh=如需恢复使用，请联系信息管理部门
footer_en=Contact IT asset management to restore this device
hint_zh=关机 %s / 重启 %s
hint_en=Power off %s / Restart %s
sysname=TDA-OS
decl_zh=
decl_en=
empty_zh=未填写
empty_en=Not provided
show_title=1
show_subtitle=1
show_footer=1
show_hint=1
show_sysname=1
label_dept_zh=部门
label_dept_en=Department
...

[mode_compliance]
logo=
logo_builtin=gb
decl_zh=该送检样机通过 GB 46864-2025《数据安全技术 电子产品信息清除技术要求》检测。
...
show_hint=1
...

[mode_custom]
logo=
logo_builtin=logo
...
show_hint=1
...

[layout]
count=10
elem.0.type=logo
elem.0.show=1
elem.0.x=780
elem.0.y=30
elem.0.w=360
elem.0.h=230
elem.0.px=32
elem.0.align=center
elem.0.color=fff2f5fa
elem.0.gap=120
elem.0.wrap=0
elem.0.zh=
elem.0.en=
...
```

### 2.1 通用字段

| 键 | 含义 | 约束 |
| --- | --- | --- |
| `[device] dept/owner/asset_no/model/classification` | 五个必填设备信息 | UTF-8，≤ 64 字符 |
| `[device] serial` | 设备序列号（可选） | ≤ 64 字符 |
| `[device] note` | 备注（可选） | ≤ 512 字符 |
| `[display] *` | 本机禁用模式字段是否显示，`1`/`0` | 与 `[device]` 同名 |
| `[security] shortcut` | 管理快捷键 | `F1`–`F12` |
| `[security] poweroff_shortcut` | 警示页关机快捷键 | `F1`–`F12`，默认 `F8` |
| `[security] reboot_shortcut` | 警示页重启快捷键 | `F1`–`F12`，默认 `F6` |
| `[security] timeout` | 自动锁定秒数 | 30–3600 |
| `[security] max_fails` | 登录失败次数上限 | 3–10 |
| `[security] lock_seconds` | 失败锁定时长（秒） | 10–600 |
| `[security] pw_salt/pw_hash/pw_iter` | PBKDF2 参数 | **不要手工修改** |

### 2.2 显示模式字段

| 键 | 含义 |
| --- | --- |
| `[warning] mode` | `disabled` / `compliance` / `custom`，默认 `disabled` |
| `[appearance] logo` / `logo_builtin` | 旧版兼容别名，映射到本机禁用模式；新配置请使用 `[mode_disabled]` |
| `[mode_disabled]` | 本机禁用模式全部文字、LOGO、字段标签和显示开关 |
| `[mode_compliance]` | 合规声明模式全部文字、LOGO、字段标签和显示开关 |
| `[mode_custom]` | 用户自定义模式文字、LOGO、字段标签和显示开关 |
| `[layout]` | 用户自定义模式的元素布局 |

每个 `[mode_*]` 支持：

| 键 | 说明 |
| --- | --- |
| `logo` | 数据目录中的自定义 LOGO 文件名（USB 导入统一为 `mode-<模式>.png`）；空表示使用内置 LOGO |
| `logo_builtin` | `logo` / `gb` / `login`，仅在 `logo` 为空时使用 |
| `title_zh` / `title_en` | 警示标题（本机禁用模式显示） |
| `decl_zh` / `decl_en` | 声明文案（合规声明模式和自定义声明元素使用） |
| `footer_zh` / `footer_en` | 底部说明（本机禁用模式） |
| `hint_zh` / `hint_en` | 快捷键提示模板，`%s` 依次替换为关机/重启快捷键 |
| `sysname` | 系统名称 |
| `empty_zh` / `empty_en` | 空字段占位 |
| `show_title` / `show_subtitle` / `show_footer` / `show_hint` / `show_sysname` | 本机禁用模式元素显示开关 |
| `label_<字段>_zh` / `label_<字段>_en` | 七个字段的中英文标签 |

`label_<字段>` 的字段名为 `dept`、`owner`、`asset_no`、`model`、
`classification`、`serial`、`note`。

### 2.3 自定义布局字段

| 键 | 说明 |
| --- | --- |
| `[layout] count` | 元素数量，0–16 |
| `elem.N.type` | `logo` / `title` / `text` / `declaration` / `field` / `shortcut` / `sysname` |
| `elem.N.field` | 字段元素的字段名；非字段元素忽略 |
| `elem.N.show` | 是否显示，`1`/`0` |
| `elem.N.x` / `y` | 左上角位置，0–1919 / 0–1079 |
| `elem.N.w` / `h` | 元素框宽高，最小 50×30，不超出 1920×1080 |
| `elem.N.px` | 字号，8–160 |
| `elem.N.align` | `left` / `center` / `right` |
| `elem.N.color` | ARGB 或 RRGGBB 十六进制，如 `fff2f5fa` / `f2f5fa` |
| `elem.N.gap` | 行距百分比，80–250 |
| `elem.N.wrap` | 是否自动换行，`1`/`0` |
| `elem.N.zh` / `en` | 元素的中英文文本；`title`/`declaration` 为空时回退到本模式默认文字 |

文本中的字面 `\n` 表示显式换行。位置、尺寸在加载和编辑时自动限制在
1920×1080 设计区域内。

### 2.4 保存与回退

- 保存流程：写临时文件 → fsync → 原子重命名 → 目录 fsync → sync → 回读校验；
- 回读内容与写入不一致视为保存失败，界面保留“未保存”状态并提示；
- 整个 `config.ini` 解析失败时重命名为 `config.ini.bad` 并恢复默认配置；
- 单个模式缺少文字或标签时，加载时只回填该模式的默认值，不影响其他模式；
- 自定义 LOGO 缺失/损坏时回退到该模式默认内置 LOGO；USB 导入前的旧文件
  备份为 `mode-<模式>.bak`，不参与自动加载；
- 旧版 `[appearance] logo` / `logo_builtin=gb` 自动迁移：`gb` 映射为合规声明
  模式，自定义 LOGO 映射到本机禁用模式；
- 推荐全部通过管理界面修改；手工编辑时保持 UTF-8 编码，不要添加 BOM；
- 手工修改 `pw_*` 会使密码失效；修改密码请使用“安全设置 → 管理密码”。

## 3. LOGO 资源与替换

### 3.1 三个内置 LOGO

系统在 initramfs 的 `/app/` 下内置三个 LOGO 文件：

| 文件 | 用途 | 导出尺寸 | 构建时替换 |
| --- | --- | --- | --- |
| `Logo.png` | 本机禁用/自定义模式默认 LOGO | 1724×2048 RGBA | `assets/Logo.png`（矢量源 `assets/source/Logo.svg`） |
| `GB.png` | 合规声明模式默认 LOGO | 1997×2048 RGBA | `assets/GB.png`（高分辨率源 `assets/source/GB-master.png`） |
| `Login.png` | 登录页固定 LOGO；也可用于警示页 | 2048×1689 RGBA | `assets/Login.png`（矢量源 `assets/source/Login.svg`） |

三张导出图统一为 sRGB、8 位 RGBA、透明背景、2048 像素长边、四周 4% 透明安全边距。
三张图长边一致但保留各自构图比例，页面只做等比缩放，不裁切、不拉伸。
透明像素的颜色已按最近不透明像素做扩散处理，缩放时不会出现白边；画布内没有
白色斑点、压缩噪点或半透明白色杂边。每张图另在 `assets/source/` 保留 4096 像素
工作母版（`*-master.png`）；`Logo` 与 `Login` 还保留 SVG 矢量源，`GB` 使用官方
徽标栅格源 `GB-original.png`。

显示规则：

- 各模式的 LOGO 独立保存；切换模式不会改变其他模式的 LOGO；
- 本机禁用模式默认 `Logo.png`，显示完整警示内容；
- 合规声明模式默认 `GB.png`，只显示 LOGO、声明和右下角快捷键提示；
- 用户自定义模式默认 `Logo.png`，由布局元素决定显示位置和尺寸；
- 登录页**始终**使用 `Login.png`，与警示页模式无关；
- 所有 LOGO 保持原始宽高比，按目标区域最大宽高等比缩放，不拉伸、不变形；
- 自定义 LOGO 缺失或解码失败时回退到该模式默认内置 LOGO；
- 内置图也缺失时按 `Logo.png` → `GB.png` → `Login.png` 顺序回退。

### 3.2 通过管理界面选择（推荐）

1. 按管理快捷键登录 → `Tab` 到“显示模式”；
2. `↓` 到“本模式 LOGO”行，`Enter` 打开选择器；
3. 选择：
   - 第 1 项 `内置 Logo.png`；
   - 第 2 项 `内置 GB.png`；
   - 第 3 项 `内置 Login.png`；
   - 第 4 项起：`TDA-DATA` 分区 `/tda/logo/` 中的 PNG/JPG/ICO/BMP 文件；
4. `↑`/`↓` 在右侧实时预览选中项；当前内置项标有 `● 当前 / Active`；
   自定义 LOGO 生效时选择器底部显示当前文件名；
5. `Enter` 应用，`Esc` 取消；应用后立即释放并重载图片缓存；
   选择结果只写入当前模式，重启、断电后保持；
6. 按 `U` 从 USB 导入（见 3.3），按 `D` 恢复当前模式默认 LOGO。

选择 `/tda/logo/` 中的自定义图片时，系统会校验图像格式，并复制为
`/tda/mode-<模式>.<扩展名>`，配置只记录该文件名。原文件可继续保留在
`/tda/logo/` 供其他模式选择。

### 3.3 从 USB 导入 LOGO

三种显示模式的 LOGO 选择器均可按 `U` 进入 USB 导入：

1. 选择 USB 分区；支持 USB 2.0（EHCI/OHCI/UHCI）和 USB 3.0/3.1/3.2
   （xHCI）设备、FAT12/16/32、exFAT、NTFS 和多分区 U 盘；列表显示设备
   节点、型号、链路速度、容量、卷标和挂载状态；
2. `Enter` 以只读方式挂载（`MS_RDONLY,nosuid,nodev,noexec`），不会写入 U 盘；
3. 浏览目录，选择 PNG/JPG/JPEG/ICO/BMP 文件；仅显示支持的图像，支持中英文
   文件名；符号链接和特殊文件会被忽略；
4. 校验扩展名与实际内容、大小（≤ 10 MB）、尺寸（16×16 至 4096×4096）并
   显示预览；PNG/ICO 透明区域以棋盘格显示；JPEG 按不透明原图显示；
5. 确认后文件转换为标准 PNG，写入 `TDA-DATA:/tda/mode-<模式>.png`；
   原自定义 LOGO 备份为 `mode-<模式>.bak`；
6. 当前模式立即刷新，其他模式不变；USB 只读卸载后可安全拔出；
7. 按 `D` 可恢复当前模式默认 LOGO。

导入实现采用“临时文件写入 → 回读解码校验 → 原子 rename”，配置保存失败时会
恢复旧 LOGO；存储空间不足、文件损坏、扩展名与内容不一致、USB 拔出等情况均
保留原 LOGO，并在界面和 `admin.log` 中记录原因。配置不保存 USB 路径、外链或
临时挂载路径，只保存本机 `/tda/mode-<模式>.png` 文件名。

未识别到设备时，向导会显示主机控制器、USB 设备、USB 存储和 usb-storage
绑定状态；设备存在但文件系统为 ext4/BitLocker/LUKS/XFS/APFS 时，会明确
提示“文件系统不受支持”并列出识别到的类型。实体机与 VMware 的检查步骤见
[08-usb-troubleshooting.md](08-usb-troubleshooting.md)。

### 3.4 自定义 LOGO 格式与尺寸

- 支持 PNG（推荐，支持透明背景）、JPEG、ICO、BMP；
- USB 导入单文件 ≤ 10 MB；`/tda/logo/` 候选单文件 ≤ 4 MB；
- 解码后最大边长 ≤ 4096 像素，总像素不超过 1600 万，最低 16×16；
- PNG 保留透明通道；JPG/JPEG 无透明通道，按原图背景显示，导入时应用 EXIF
  方向；ICO 解析多尺寸并选择适合显示的最大图层（优先 ≤ 512）；
- 推荐导出规格：sRGB、8 位 RGBA、长边 1024–2048 像素、透明背景、四周留 4% 安全边距；
- 竖版或方形构图更适合；页面按元素框或最大区域等比缩放，不拉伸、不裁切；
- 自定义文件放入 `TDA-DATA:/tda/logo/` 后重新打开选择器即可看到。

### 3.5 离线直接替换

在电脑上挂载 `TDA-DATA` 分区，把图片放入 `/tda/logo/`，并在 `config.ini`
对应模式中设置：

```ini
[mode_disabled]
logo=mode-disabled.png
logo_builtin=logo
```

若要恢复该模式默认内置 LOGO：

```ini
logo=
logo_builtin=logo
```

合规声明模式默认使用 GB：

```ini
[mode_compliance]
logo=
logo_builtin=gb
```

### 3.6 更换构建时的内置 LOGO

直接替换导出图后重新构建：

```bash
cp your-warning-logo.png assets/Logo.png
cp your-gb-logo.png      assets/GB.png
cp your-login-logo.png   assets/Login.png
make clean && make iso DEV=0
```

若要修改矢量源并重新导出（需要 Pillow、numpy、scipy、fontTools 和
cairosvg；后者可用 `pip install --target /tmp/logo_tools cairosvg` 安装）：

```bash
# 修改 assets/source/Logo.svg 或 Login.svg，或替换 GB-original.png
TDA_LOGO_TOOLS=/tmp/logo_tools python3 -I scripts/gen_logo_assets.py
make clean && make iso DEV=0
```

构建脚本将三个文件打包到 initramfs 的 `/app/`。默认设备信息、默认快捷键、
默认模式文字和布局硬编码在 `src/config.c` 的 `config_defaults()` /
`config_warnmode_defaults()` 中；修改后需重新构建 ISO。注意：已经存在
`config.ini` 的设备不会使用新的默认值，需删除 `config.ini` 或恢复出厂设置。

默认管理密码的盐与哈希由 `scripts/gen_defaults.py` 在构建时随机生成；
如需修改默认密码，编辑该脚本中的 `DEFAULT_PASSWORD` 常量后重新构建。

## 4. 备份与恢复

**备份**（在电脑上挂载 TDA-DATA 分区）：

```bash
cp -a /media/user/TDA-DATA/tda/config.ini          backup/
cp -a /media/user/TDA-DATA/tda/custom-layout.ini   backup/ 2>/dev/null || true
cp -a /media/user/TDA-DATA/tda/logo/               backup/
cp -a /media/user/TDA-DATA/tda/mode-*              backup/ 2>/dev/null || true
cp -a /media/user/TDA-DATA/tda/install.log         backup/ 2>/dev/null || true
```

**恢复**：将上述文件放回 `TDA-DATA` 分区 `/tda/` 对应位置，重启设备。

**批量部署建议**：在实验室制作一台样机，配置好模式、文字和布局；将
`config.ini`、`mode-*`、`logo/` 复制到其他 U 盘的 `TDA-DATA/tda/` 目录，
实现显示模式的批量预置（每台设备再单独修改资产编号/序列号）。

## 5. 恢复出厂设置 / 忘记密码

系统没有后门密码。忘记密码时：

1. 在电脑上挂载 `TDA-DATA` 分区；
2. 删除（或改名备份）`/tda/config.ini`、`/tda/custom-layout.ini` 和
   `/tda/mode-*`（如有）；
3. 重新启动设备。系统会写入默认配置，管理密码恢复为 `cesi@1234`，
   显示模式恢复默认“本机禁用模式”，登录页仍为 `Login.png`。

注意：该操作会丢失全部设备信息、显示模式、文字、自定义 LOGO、布局、显示
设置和安全策略。如只是需要重置密码，也应先备份 `config.ini`（其中设备信息
仍可参考，但 `pw_*` 字段必须由系统重新生成）。

## 6. 持久化介质说明

| 启动介质 | 能否持久化 | 说明 |
| --- | --- | --- |
| U 盘（deploy-usb.sh / DD 写入） | 是 | 剩余空间创建 `TDA-DATA` FAT32 分区 |
| U 盘（仅 DD 写入 ISO） | 否 | 无 TDA-DATA，进入内存模式 |
| CD/DVD | 否 | 只读；可在内置硬盘/另一 U 盘创建 TDA-DATA 实现持久化 |
| 虚拟光驱 | 否 | 同上；可附加一个 FAT32 虚拟磁盘 |
| PXE/网络 | 不支持 | 镜像不包含网络驱动与网络启动逻辑 |
