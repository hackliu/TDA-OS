# 03 配置文件与 LOGO 替换

## 1. 数据位置

系统优先使用卷标为 `TDA-DATA` 的 FAT32 分区，挂载到 `/data`：

| 路径 | 内容 |
| --- | --- |
| `/data/tda/config.ini` | 全部配置（设备信息、显示开关、安全策略、密码哈希） |
| `/data/tda/admin.log` | 操作日志（超过 512 KB 轮转为 `admin.log.1`） |
| `/data/tda/logo.png` | 当前生效的自定义警示 LOGO |
| `/data/tda/logo/` | 自定义 LOGO 候选目录；管理界面从此处选择 |
| `/data/tda/install.log` | 最近一次“安装到硬盘”的详细日志（安装时复制到目标盘） |

未检测到 `TDA-DATA` 时使用内存目录 `/run/tda/`，内容在重启/断电后丢失，
警示页会显示红色提示。

> FAT32 卷标必须**完全等于** `TDA-DATA`（大写，连字符）。分区可位于启动 U
> 盘、内置硬盘或任意移动硬盘；系统启动时扫描所有块设备并挂载第一个匹配项。

## 2. config.ini 格式

UTF-8、LF 换行、INI 风格。示例：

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
pw_salt=51f670b9038a8898f01d48ad6d1cbc14
pw_hash=d12d56643e975d20716487f2a9ad9d41b9dd2a4b416de432fd29257b09084aa3
pw_iter=120000

[appearance]
logo=
logo_builtin=logo
```

字段说明：

| 键 | 含义 | 约束 |
| --- | --- | --- |
| `[device] dept/owner/asset_no/model/classification` | 五个必填设备信息 | UTF-8，≤ 64 字符 |
| `[device] serial` | 设备序列号（可选） | ≤ 64 字符 |
| `[device] note` | 备注（可选） | ≤ 512 字符 |
| `[display] *` | 对应字段是否显示，`1`/`0` | 与 `[device]` 同名 |
| `[security] shortcut` | 管理快捷键 | `F1`–`F12` |
| `[security] poweroff_shortcut` | 警示页关机快捷键 | `F1`–`F12`，默认 `F8` |
| `[security] reboot_shortcut` | 警示页重启快捷键 | `F1`–`F12`，默认 `F6` |
| `[security] timeout` | 自动锁定秒数 | 30–1800 |
| `[security] max_fails` | 登录失败次数上限 | 3–10 |
| `[security] lock_seconds` | 失败锁定时长（秒） | 10–600 |
| `[security] pw_salt/pw_hash/pw_iter` | PBKDF2 参数 | **不要手工修改** |
| `[appearance] logo` | 自定义警示 LOGO 文件名；空表示使用内置 LOGO | 通常为 `logo.png` |
| `[appearance] logo_builtin` | 内置警示 LOGO：`logo`=`Logo.png`，`gb`=`GB.png`（合规声明模式），`login`=`Login.png` | 仅在内置 LOGO 时生效 |

注意事项：

- `shortcut`、`poweroff_shortcut`、`reboot_shortcut` 三个键必须互不相同；
  从 v1.0.0 升级的旧配置缺少后两项时会自动使用 `F8` / `F6`，若与管理快捷键
  冲突则自动顺延到下一个空闲的 F 键；
- 警示页关机/重启均需 30 秒倒计时二次确认，确认后关机前会保存管理界面配置；
- 推荐全部通过管理界面修改；手工编辑时保持 UTF-8 编码，不要添加 BOM；
- 手工修改 `pw_*` 会使密码失效；修改密码请使用“安全设置 → 管理密码”；
- 若文件损坏，系统会将其重命名为 `config.ini.bad` 并恢复默认配置（日志记录）；
- 保存过程为“写临时文件 → fsync → 原子重命名 → 目录 fsync → sync”，
  断电不会留下半写入的配置。

## 3. LOGO 资源与替换

### 3.1 三个内置 LOGO

系统在 initramfs 的 `/app/` 下内置三个 LOGO 文件：

| 文件 | 用途 | 导出尺寸 | 构建时替换 |
| --- | --- | --- | --- |
| `Logo.png` | 警示页默认 LOGO；完整警示内容 | 1724×2048 RGBA | `assets/Logo.png`（矢量源 `assets/source/Logo.svg`） |
| `GB.png` | GB 46864 检测声明专用 LOGO | 1997×2048 RGBA | `assets/GB.png`（高分辨率源 `assets/source/GB-master.png`） |
| `Login.png` | 登录页固定 LOGO；也可作为警示页 LOGO | 2048×1689 RGBA | `assets/Login.png`（矢量源 `assets/source/Login.svg`） |

三张导出图统一为 sRGB、8 位 RGBA、透明背景、2048 像素长边、四周 4% 透明安全边距。
三张图长边一致但保留各自构图比例，页面只做等比缩放，不裁切、不拉伸。
透明像素的颜色已按最近不透明像素做扩散处理，缩放时不会出现白边；画布内没有
白色斑点、压缩噪点或半透明白色杂边。每张图另在 `assets/source/` 保留 4096 像素
工作母版（`*-master.png`）；`Logo` 与 `Login` 还保留 SVG 矢量源，`GB` 使用官方
徽标栅格源 `GB-original.png`。

显示规则：

- `logo_builtin=logo`（默认）：警示页显示 `Logo.png` 和完整警示内容，包括
  “本机已禁用 / This device is disabled”、部门、责任人、固定资产编号、设备型号、
  序列号、设备密级、备注（受“显示与LOGO”字段开关控制）、底部提示与持久化提示；
- `logo_builtin=gb`：警示页进入**合规声明模式**，只显示 `GB.png`、其下方一行
  `该送检样机通过 GB 46864-2025《数据安全技术 电子产品信息清除技术要求》检测。`
  以及右下角 `关机 F8 / 重启 F6` 提示（随自定义快捷键变化）；不显示中英文
  “本机已禁用”、任何设备归属字段、序列号、备注、底部说明、系统名称或状态
  提示。管理快捷键与警示页关机/重启快捷键仍然全局有效，确认对话框只在用户
  主动触发时临时出现；
- 只有**内置** `GB.png`（`logo_builtin=gb` 且 `logo` 为空）触发声明模式；
  `/tda/logo/` 中的自定义图片即使文件名为 `GB.png`，也按完整警示页显示；
- `logo_builtin=login`：警示页使用 `Login.png` 作为 LOGO，并恢复完整警示内容；
- 登录页**始终**使用 `Login.png`，与警示页选择无关；
- 所有 LOGO 均保持原始宽高比，按目标区域最大宽高等比缩放，不拉伸、不变形：
  完整警示页最大 280×220 设计像素；GB 声明模式最大 520×470；登录页最大 300×180；
- 回退规则：选中的内置图缺失或解码失败时回到 `Logo.png` 完整警示模式；
  `Logo.png` 也不可用时再回退到 `GB.png` / `Login.png` / 旧版 `/app/logo.png`；
  登录页的 `Login.png` 不可用时回退到 `Logo.png`。

### 3.2 通过管理界面选择（推荐）

1. 按管理快捷键登录 → `Tab` 到“显示与LOGO”；
2. `↓` 到“警示 LOGO”行，`Enter` 打开选择器；
3. 选择：
   - 第 1 项 `内置 Logo.png · 完整警示`：默认模式；
   - 第 2 项 `内置 GB.png · 合规声明`：只显示 GB LOGO、检测声明和右下角快捷键提示；
   - 第 3 项 `内置 Login.png · 完整警示`：警示页 LOGO 换成 `Login.png`；
   - 第 4 项起：`TDA-DATA` 分区 `/tda/logo/` 中的 PNG/JPG/BMP 文件；即使文件名
     为 `GB.png`，自定义图片也按完整警示页显示；
4. `↑`/`↓` 在右侧实时预览选中项；当前生效项标有 `● 当前 / Active`；
5. `Enter` 应用，`Esc` 取消；应用后立即释放并重载图片缓存，返回警示页马上生效；
   选择结果写入 `config.ini`，重启、断电后保持。

选择内置 LOGO 时写入 `logo_builtin=logo|gb|login` 并清空 `logo`。只有内置
`GB.png`（`logo` 为空且 `logo_builtin=gb`）触发合规声明模式；选择自定义图片时
将其复制为 `/tda/logo.png`，写入 `logo=logo.png`，自定义 LOGO 优先于内置项，
并且始终使用完整警示页。

### 3.3 自定义 LOGO 格式与尺寸

- 支持 PNG（推荐，支持透明背景）、JPEG、BMP；
- 单文件 ≤ 4 MB，解码后最大边长 ≤ 4096 像素；
- 推荐导出规格：sRGB、8 位 RGBA、长边 1024–2048 像素、透明背景、四周留 4% 安全边距；
- 建议使用透明背景、竖版或方形构图；警示页会把图片等比缩放到
  最大 280×220 设计像素内，不拉伸、不裁切；
- 自定义文件放入 `TDA-DATA:/tda/logo/` 后重新打开选择器即可看到；
- 当前 `logo.png` 缺失或无法解码时，自动回退到内置 `Logo.png` 完整警示模式。

### 3.4 离线直接替换

在电脑上挂载 `TDA-DATA` 分区，把准备好的图片命名为 `logo.png` 放入
`/tda/`（覆盖原文件），并在 `config.ini` 中设置：

```ini
[appearance]
logo=logo.png
logo_builtin=logo
```

若要恢复内置 GB 声明模式：

```ini
logo=
logo_builtin=gb
```

若要使用内置 `Login.png` 作为警示页 LOGO（登录页仍固定 `Login.png`）：

```ini
logo=
logo_builtin=login
```

若要使内置默认 LOGO 生效：

```ini
logo=
logo_builtin=logo
```

### 3.5 更换构建时的内置 LOGO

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

`scripts/gen_logo_assets.py` 会重新生成 `assets/source/*-master.png`
（4096 像素工作母版）和 `assets/Logo.png`、`assets/GB.png`、`assets/Login.png`
（2048 像素长边导出），并统一透明边距、Alpha 和颜色扩散。

构建脚本将三个文件打包到 initramfs 的 `/app/`。默认设备信息、默认快捷键、
超时等硬编码在 `src/config.c` 的 `config_defaults()` 中；修改后需重新构建
ISO。注意：已经存在 `config.ini` 的设备不会使用新的默认值，需删除
`config.ini` 或恢复出厂设置。

默认管理密码的盐与哈希由 `scripts/gen_defaults.py` 在构建时随机生成；
如需修改默认密码，编辑该脚本中的 `DEFAULT_PASSWORD` 常量后重新构建。

## 4. 备份与恢复

**备份**（在电脑上挂载 TDA-DATA 分区）：

```bash
cp -a /media/user/TDA-DATA/tda/config.ini    backup/
cp -a /media/user/TDA-DATA/tda/logo.png      backup/
cp -a /media/user/TDA-DATA/tda/logo/         backup/
cp -a /media/user/TDA-DATA/tda/install.log   backup/ 2>/dev/null || true
```

**恢复**：将上述文件放回 `TDA-DATA` 分区 `/tda/` 对应位置，重启设备。

**批量部署建议**：在实验室制作一台样机，配置好信息并保存；将
`config.ini`、`logo.png` 复制到其他 U 盘的 `TDA-DATA/tda/` 目录，
实现设备信息的批量预置（每台设备再单独修改资产编号/序列号）。

## 5. 恢复出厂设置 / 忘记密码

系统没有后门密码。忘记密码时：

1. 在电脑上挂载 `TDA-DATA` 分区；
2. 删除（或改名备份）`/tda/config.ini` 和 `/tda/logo.png`（如有）；
3. 重新启动设备。系统会写入默认配置，管理密码恢复为 `cesi@1234`，
   警示 LOGO 恢复内置 `Logo.png`，登录页仍为 `Login.png`。

注意：该操作会丢失全部设备信息、显示设置、安全策略、自定义 LOGO 和
`logo_builtin` 选择。
如只是需要重置密码，也应先备份 `config.ini`（其中设备信息仍可参考，
但 `pw_*` 字段必须由系统重新生成）。

## 6. 持久化介质说明

| 启动介质 | 能否持久化 | 说明 |
| --- | --- | --- |
| U 盘（deploy-usb.sh / DD 写入） | 是 | 剩余空间创建 `TDA-DATA` FAT32 分区 |
| U 盘（仅 DD 写入 ISO） | 否 | 无 TDA-DATA，进入内存模式 |
| CD/DVD | 否 | 只读；可在内置硬盘/另一 U 盘创建 TDA-DATA 实现持久化 |
| 虚拟光驱 | 否 | 同上；可附加一个 FAT32 虚拟磁盘 |
| PXE/网络 | 不支持 | 镜像不包含网络驱动与网络启动逻辑 |
