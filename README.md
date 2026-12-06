# TDA-OS

**Terminal Disable Alert OS / 终端禁用警示操作系统**

[![License: MIT](https://img.shields.io/badge/License-MIT-blue.svg)](LICENSE)
[![Release](https://img.shields.io/github/v/release/hackliu/TDA-OS)](https://github.com/hackliu/TDA-OS/releases)
[![Platform](https://img.shields.io/badge/platform-x86__64%20%7C%20BIOS%20%2B%20UEFI-informational)](docs/01-deployment.md)

TDA-OS 是一个面向 **x86_64 禁用/封存终端** 的离线警示操作系统。设备上电后直接进入
全屏中英文警示页，不提供桌面、终端、文件管理器或网络入口；管理员通过可配置快捷键
和密码进入管理界面，维护设备归属信息、显示模式、显示字段、警示 LOGO、快捷键和安全策略。
配置保存在独立的 FAT32 分区 `TDA-DATA`，重启或断电后保持。

系统还内置“安装到硬盘”功能：可从 ISO/U 盘安装到 SATA、SAS、SCSI、NVMe、USB、
eMMC、virtio、VMware PVSCSI/LSI 等磁盘，安装完成后移除启动介质即可独立启动
（BIOS 与 UEFI 双模式）。

> **默认管理密码：`cesi@1234`。首次登录后请立即在“安全设置 → 管理密码”中修改。**
> 这是公开的初始凭据，不应直接用于生产环境。

---

## 目录

- [1. 项目简介与命名](#1-项目简介与命名)
- [2. 核心功能](#2-核心功能)
- [3. 界面预览](#3-界面预览)
- [4. 系统架构与技术选型](#4-系统架构与技术选型)
- [5. 目录结构](#5-目录结构)
- [6. 构建环境与依赖](#6-构建环境与依赖)
- [7. ISO 构建步骤](#7-iso-构建步骤)
- [8. 启动与固件兼容](#8-启动与固件兼容)
- [9. 安装到硬盘](#9-安装到硬盘)
- [10. 管理界面](#10-管理界面)
- [11. LOGO 规范与替换](#11-logo-规范与替换)
- [12. 配置与持久化](#12-配置与持久化)
- [13. VMware 与虚拟化测试](#13-vmware-与虚拟化测试)
- [14. 下载与校验](#14-下载与校验)
- [15. 常见问题 FAQ](#15-常见问题-faq)
- [16. 验收测试清单](#16-验收测试清单)
- [17. 版本记录](#17-版本记录)
- [18. 贡献与反馈](#18-贡献与反馈)
- [19. 许可证与第三方组件](#19-许可证与第三方组件)
- [20. English Summary](#20-english-summary)

---

## 1. 项目简介与命名

**TDA** = **Terminal Disable Alert**。TDA-OS 的目标不是做通用 Linux 发行版，而是把
一台“已经停用、待报废、待送检或涉及数据清除”的终端，变成一个无法被普通使用者
当作工作机使用的受控设备：

- 开机不进入 Windows/Linux 桌面，直接显示“本机已禁用”；
- 不提供 shell、busybox、包管理器、浏览器或网络协议栈；
- 设备归属信息（部门、责任人、资产编号、型号、密级、序列号、备注）直接展示；
- 只有知道管理快捷键和密码的人才能进入管理界面；
- 支持三种可配置警示页模式：**本机禁用模式**、**合规声明模式**、**用户自定义模式**；
- 支持 GB 46864-2025 数据清除检测场景的**合规声明模式**；
- 支持安装到内置硬盘并从硬盘独立启动，便于批量部署和退役设备留用。

适用场景：单位资产封存、送检样机、数据清除待检设备、报废前隔离、实验室/机房
禁用终端。**不适用于**需要日常办公、远程管理、上网或安装第三方软件的场景。

---

## 2. 核心功能

### 2.1 开机警示页

- 上电后数秒内直接进入全屏警示页，无桌面、无终端、无文件管理器；
- 默认**本机禁用模式**显示中英文标题、设备信息、底部说明、快捷键提示和
  系统名称 `TDA-OS`；
- 设备信息面板：部门、责任人、固定资产编号、设备型号、设备密级、设备序列号、
  备注；字段可在后台逐项显示/隐藏；
- 空字段显示可配置占位（默认 `未填写 / Not provided`）；
- 警示页关机/重启快捷键（默认 `F8` / `F6`）全局生效，按下后弹出 30 秒倒计时
  二次确认框；`Enter` / `Y` 确认，`Esc` / `N` 或倒计时结束取消；
- 右下角显示当前快捷键提示（如 `关机 F8 / 重启 F6`）和系统名称；
- 三种模式的 LOGO、文字、字段标签和自定义布局均可独立配置；
- 未连接 `TDA-DATA` 持久化分区时，左上角醒目提示修改将在重启后丢失；
- 1920×1080 设计空间按分辨率等比缩放并留边，适配 1024×768 及以上常见分辨率。

### 2.2 密码保护的管理界面

- 警示页按管理快捷键（默认 **F2**，可在 F1–F12 中修改）进入登录页；
- 默认密码 **`cesi@1234`**，首次登录后必须修改；
- 密码使用随机盐 + PBKDF2-HMAC-SHA256（120000 次迭代）保存，不保存明文；
- 完整支持 `Caps Lock`：登录密码、设备信息编辑、密码修改、安装确认等输入框
  均按实际大小写输入，`Shift` 可临时反向；键盘指示灯同步，USB 键盘热插拔后
  自动继承当前状态；登录页和密码框显示 Caps Lock 提示；
- 登录失败次数、临时锁定、自动锁定时间均可配置；
- 管理界面包含：设备信息、安全设置、显示模式、字段显示、操作日志、关于；
- 键盘操作：`↑↓` 选择、`Enter` 编辑/确认、`Tab` 切换页面、`Esc` 返回；
- 内置拼音输入法，支持中英文混排与多音节候选；中文输入法激活时，Caps Lock
  产生的大写字母直接作为 ASCII 输入，不影响拼音与候选词选择。

### 2.3 三种显示模式

管理界面“显示模式”页可配置三种模式；默认**本机禁用模式**：

| 模式 | 默认内容 | 配置能力 |
| --- | --- | --- |
| 本机禁用模式 | `Logo.png`、中英文标题、设备字段、底部说明、快捷键提示、`TDA-OS` | LOGO、全部文字、字段标签、显示开关、字段可见性 |
| 合规声明模式 | `GB.png`、GB 46864-2025 声明、右下角快捷键提示 | LOGO、声明文案、快捷键提示；声明可一键恢复默认 |
| 用户自定义模式 | 10 个内置示例布局元素 | 增删元素、显示/隐藏、位置、尺寸、字号、对齐、颜色、行距、换行、中英文文本、预览、导入/导出 |

- 三种模式分别保存自己的 LOGO、文字、字段标签和布局；切换立即刷新，重启后保持；
- 三种模式的 LOGO 均可从 USB 存储设备导入：支持 USB 2.0/3.0/3.1/3.2
  主机控制器和 FAT12/16/32、exFAT、NTFS、多分区 U 盘；USB 以只读方式挂载，
  支持 PNG/JPG/JPEG/ICO/BMP，导入前校验扩展名与内容、文件大小、像素尺寸并
  显示预览；导入文件转换为标准 PNG 后写入 `TDA-DATA`，采用临时文件、回读
  校验、原子替换并备份旧 LOGO；未识别到设备时显示主机控制器、USB 设备、
  存储驱动和文件系统诊断，并区分实体机与 VMware 排查提示；
  详见 [docs/08-usb-troubleshooting.md](docs/08-usb-troubleshooting.md)；
- 模式切换需要二次确认并显示影响说明；
- 合规声明模式默认仅显示：
  `该送检样机通过 GB 46864-2025《数据安全技术 电子产品信息清除技术要求》检测。`
  和右下角 `关机 F8 / 重启 F6`，不显示“本机已禁用”、设备字段、系统名称等；
- 编辑合规声明文案前会弹出合规风险提示；按 `R` 可一键恢复默认声明；
- 自定义模式提供可视化布局编辑器和 1920×1080 实时预览，支持导入/导出
  `TDA-DATA:/tda/custom-layout.ini`；
- 登录页 Logo **始终**使用 `Login.png`，不受警示页模式影响；
- 模式 LOGO 缺失或损坏时回退到该模式的默认内置 LOGO；配置异常回退默认配置；
- 管理快捷键、密码验证、关机/重启二次确认在任何模式下都不可关闭。

详细操作见 [docs/07-display-modes.md](docs/07-display-modes.md)。

### 2.4 “关于”页佐证信息

“关于”页提供只读佐证信息：

- 标签：`佐证信息 / Evidence`
- 内容：`刘大硕 BI1IHA`
- 标识：`只读 / Read-only`，不可编辑、不参与保存和校验。

### 2.5 安装到硬盘

- 从 ISO/U 盘启动 → F2 登录 → “关于 → 安装到硬盘”；
- 自动枚举可安装磁盘，显示设备名、型号、容量、接口类型、分区表、现有分区；
- 支持 `R` 刷新；启动 ISO/U 盘、当前运行盘、已挂载盘默认排除；
- 目标磁盘需二次确认并输入 `YES` 才开始；
- 写入 GPT、BIOS boot 分区、EFI System Partition、`TDA-DATA` 数据分区；
- 安装日志显示在界面，并保存到 `TDA-DATA:/tda/install.log`；
- 失败时给出具体原因（打开失败、写入失败、分区节点未出现、EFI 写入失败等）；
- 安装完成后可移除 ISO/U 盘，从目标硬盘独立启动（BIOS/UEFI 均可）；
- 管理界面修改的配置在硬盘安装后继续持久化。

### 2.6 其他

- “关于”页提供“关机 / Power off”：二次确认（30 秒超时自动取消）后先保存
  配置，再通过 ACPI 安全关机；失败时显示原因并写入日志；
- 操作日志：登录、失败、锁定、保存、密码修改、模式切换、文字/LOGO/布局修改、导入导出、重启、关机、安装；
- 自动锁定：管理界面无操作到时返回警示页；
- 恢复出厂设置：删除 `TDA-DATA:/tda/config.ini` 后重启；
- 无网络、无 shell、无包管理器、无远程管理接口。

---

## 3. 界面预览

### 默认警示页

![默认警示页](docs/images/warning-default.png)

### GB 46864-2025 合规声明模式

![GB 声明模式](docs/images/warning-gb.png)

### 用户自定义模式

![用户自定义模式](docs/images/warning-custom.png)

### 管理登录页（固定 Login.png）

![管理登录页](docs/images/login.png)

### 设备信息管理

![设备信息管理](docs/images/admin-device.png)

### 显示模式与自定义布局编辑器

![自定义布局编辑器](docs/images/admin-layout.png)

### 关于页与只读佐证信息

![关于页](docs/images/admin-about.png)

---

## 4. 系统架构与技术选型

TDA-OS 不使用通用发行版的用户空间，而是把“启动 → 警示页”压缩到最小链路：

```text
UEFI 固件 / Legacy BIOS
        │
        ▼
GRUB 2（BIOS core / BOOTX64.EFI；菜单隐藏，timeout=0）
        │
        ▼
Linux 内核（vmlinuz，initramfs）
        │
        ▼
/init（静态 C 程序，PID 1）
        ├── 加载存储/输入/显示必需内核模块
        ├── 查找并挂载 FAT32 卷标 TDA-DATA 到 /data
        ├── 启动 /app/tda-ui（静态 C 帧缓冲 UI）
        └── 需要时启动 /app/tda-install（硬盘安装器）
```

| 层 | 选型 | 说明 |
| --- | --- | --- |
| 引导 | GRUB 2 | 同一 ISO 同时提供 BIOS El Torito 与 UEFI EFI 镜像 |
| 内核 | Ubuntu x86_64 内核 | 仅打包启动所需模块，无外部根文件系统 |
| PID 1 | 静态 C | 负责挂载、模块加载、UI/安装器生命周期、重启 |
| UI | 静态 C + 帧缓冲 | 无 X/Wayland、无 GTK/Qt、无浏览器 |
| 字体 | FreeType + Noto Sans CJK 子集 | 中英文混排；内置拼音输入 |
| 图片 | stb_image + libpng | PNG/JPEG/ICO/BMP 解码、EXIF 方向、PNG 编码 |
| 持久化 | FAT32，卷标 `TDA-DATA` | 配置、密码哈希、日志、LOGO |
| 安装器 | 静态 C | sysfs 磁盘枚举、GPT、FAT32、GRUB core、ESP 写入 |
| 构建 | Make + shell + Python | ISO 混合引导、initramfs、模块收集、资产生成 |

设计取舍：

- **不引入 shell/busybox**：减少可被普通使用者利用的入口，也减小镜像；
- **不加载网卡驱动、不配置网络**：避免远程攻击面和数据外传；
- **直接使用固件帧缓冲**：兼容 BIOS `vesafb`/`simpledrm` 与 UEFI `efifb`，
  不依赖 GPU 驱动；
- **配置放在独立 FAT32 分区**：Windows/Linux 均可读写，便于备份和批量部署；
- **安装器写双引导**：同一块硬盘在 BIOS 与 UEFI 下都能启动。

---

## 5. 目录结构

```text
.
├── Makefile                    # 构建入口：UI、安装器、init、模块、ISO
├── README.md
├── LICENSE                     # MIT
├── LICENSE-NOTICE.md           # 第三方组件与许可证
├── CHANGELOG.md
├── CONTRIBUTING.md
├── SECURITY.md
├── config/
│   ├── config.ini.example      # 配置模板（不含 pw_*）
│   ├── 99-tda-usb.rules        # 可选 udev 规则（标准 Linux 主机联调）
│   └── README.md
├── src/
│   ├── init.c                  # PID 1：挂载、模块、UI/安装器生命周期
│   ├── config.c/.h             # 配置解析、校验、PBKDF2
│   ├── storage.c/.h            # TDA-DATA 查找/挂载、日志、原子写
│   ├── gfx.c/.h                # 帧缓冲、缩放、Alpha 混合
│   ├── font.c/.h               # FreeType、字体子集、排版
│   ├── image.c/.h              # PNG/JPEG/ICO/BMP 解码、EXIF、PNG 编码
│   ├── usb.c/.h                # USB 分区枚举、只读挂载、安全文件浏览
│   ├── input.c/.h              # 键盘/PS2/USB HID
│   ├── ime.c/.h                # 拼音输入
│   ├── ui.c/.h                 # 警示页、登录、管理界面
│   ├── install.c               # 硬盘安装器（磁盘枚举/GPT/FAT32/ESP）
│   ├── util.c/.h               # 文件、字符串、进程辅助
│   └── sha256.c/.h
├── assets/
│   ├── Logo.png                # 默认警示 LOGO
│   ├── GB.png                  # GB 46864 声明 LOGO
│   ├── Login.png               # 登录页固定 LOGO
│   ├── TdaSans.otf             # Noto Sans CJK SC 子集
│   ├── pinyin.bin              # 拼音候选表
│   └── source/                 # SVG / 4096px 母版 / 导出规范
├── scripts/
│   ├── build_iso.sh            # 混合 BIOS+UEFI ISO
│   ├── gen_modules.sh          # 收集内核模块
│   ├── gen_defaults.py         # 构建时生成默认密码哈希
│   ├── gen_assets.py           # 字体子集/拼音/旧版资源
│   ├── gen_logo_assets.py      # LOGO 矢量源 → PNG 导出
│   ├── check_usb_support.sh    # 构建期 USB 驱动能力检查
│   └── check_build_deps.sh
├── deploy/
│   └── deploy-usb.sh           # 写 U 盘 + 创建 TDA-DATA 分区
├── docs/
│   ├── 01-deployment.md
│   ├── 02-admin-guide.md
│   ├── 03-config-and-logo.md
│   ├── 04-bios-uefi-verification.md
│   ├── 05-security-and-design.md
│   ├── 06-install-to-disk.md
│   ├── 07-display-modes.md
│   ├── 08-usb-troubleshooting.md # USB 识别与 VMware/实体机排查
│   └── images/                 # README 截图
└── third_party/                # stb_image、拼音数据、字体许可证
```

> `build/`、`dist/`、`tools/root/` 是构建产物或本地工具链，已在 `.gitignore`
> 中排除；发布 ISO 作为 GitHub Release 资产单独提供。

---

## 6. 构建环境与依赖

### 6.1 硬件/系统

- x86_64 Linux 构建机（Ubuntu 22.04/24.04 推荐）；
- 至少 2 GB 内存、5 GB 空闲磁盘；
- 构建机内核版本建议与目标内核一致，以便 `modprobe --show-depends` 收集模块。

### 6.2 软件依赖

```bash
sudo apt update
sudo apt install build-essential pkg-config libfreetype6-dev libpng-dev \
  zlib1g-dev libbrotli-dev python3 python3-pil grub-pc-bin \
  grub-efi-amd64-bin xorriso mtools dosfstools gdisk cpio gzip zstd kmod \
  linux-image-$(uname -r)
```

可选（仅重新生成 LOGO/字体/拼音资产时需要）：

```bash
# LOGO 矢量渲染
pip install --target /tmp/logo_tools cairosvg
# 其余：numpy、scipy、fontTools、Pillow
```

运行依赖检查：

```bash
scripts/check_build_deps.sh
```

构建脚本默认使用 `$(uname -r)` 对应的 `/boot/vmlinuz-*`，也可以：

```bash
make iso KVER=7.0.0-44-generic
```

如果本机没有对应内核镜像，可把 `vmlinuz-<KVER>` 放到
`tools/root/boot/`（该目录被 `.gitignore` 排除，不进入仓库）。

### 6.3 说明

- 构建脚本会收集 `usbhid hid_generic usb-storage uas vfat fat msdos exfat
  ntfs3 ntfs nls_utf8 nls_iso8859-1 nls_cp437 nls_ascii ahci ata_piix nvme vmd
  mmc_block sdhci sdhci_pci virtio_blk virtio_scsi virtio_pci vmw_pvscsi
  mptspi mptsas mpt3sas mpt2sas megaraid_sas hpsa aacraid sym53c8xx isci
  pm80xx mvsas` 及其依赖模块；
- 默认密码的盐/哈希在构建时由 `scripts/gen_defaults.py` 随机生成；
- `DEV=1` 会增加串口内核日志和调试分支；发布 ISO 必须使用 `DEV=0`。

---

## 7. ISO 构建步骤

```bash
git clone https://github.com/hackliu/TDA-OS.git
cd TDA-OS

# 1. 检查依赖
scripts/check_build_deps.sh

# 2. 构建（默认自动 clean，DEV=0）
make iso DEV=0

# 3. 产物
ls -lh dist/tda-os-1.3.1-x86_64.iso
sha256sum -c dist/tda-os-1.3.1-x86_64.iso.sha256
```

构建过程：

1. 生成 `build/gen/defaults.h`（默认密码哈希）；
2. 编译 `tda-ui`、`tda-install`、`init`；
3. 收集内核模块并解压到 `build/modules/`；
4. 生成 initramfs（含 `/app`、`/install`、`/modules`）；
5. 生成 GRUB BIOS core、UEFI `BOOTX64.EFI`、ESP 镜像；
6. 用 `xorriso` 生成 BIOS El Torito + UEFI 混合 ISO，卷标 `TDAOS`；
   UEFI FAT 镜像在 ISO 内命名为 `boot/grub/uefi.img`，ISO9660 目录不放置
   `efi*.img` 或 `/EFI/BOOT/*.efi` 标记，使 Rufus 按 DD 模式原样写入。

只编译不生成 ISO：

```bash
make app install init modules
```

---

## 8. 启动与固件兼容

### 8.1 BIOS / Legacy

- ISO 带 BIOS El Torito 引导记录，可直接刻录 CD/DVD、写入 U 盘或挂载虚拟光驱；
- GRUB 菜单隐藏（`timeout=0`），正常情况下直接进入警示页；
- 安装到硬盘后，p1（BIOS boot，EF02）保存 GRUB core，支持 Legacy/CSM 启动。

### 8.2 UEFI

- ISO 带 FAT16 EFI 系统分区（GPT ESP）和 El Torito UEFI 镜像，二者内部均含
  `EFI/BOOT/BOOTX64.EFI`；ISO9660 目录中的 `EFI/BOOT/README.TXT` 仅作说明，
  不放置第二个 `BOOTX64.EFI`，以避免 Rufus 误判为 ISO Image 模式；
- 安装到硬盘后，p2（EF00，FAT32，卷标 `TDA-EFI`）保存 `BOOTX64.EFI`、
  内核、initramfs 和 GRUB 配置；
- 同一块硬盘同时保留 BIOS 与 UEFI 引导，可在固件中切换。

### 8.3 Secure Boot

镜像中的 GRUB 与内核**未签名**。Secure Boot 开启时，固件会拒绝启动。两种处置：

1. **推荐**：在固件中关闭 Secure Boot / 启用 CSM（如设备允许）；
2. 使用组织自己的 UEFI 密钥对 GRUB 与内核重新签名，并按单位安全策略注册。

详见 [docs/01-deployment.md](docs/01-deployment.md)。

### 8.4 启动介质

| 介质 | 持久化 | 说明 |
| --- | --- | --- |
| U 盘（`deploy-usb.sh`） | 是 | 自动创建 `TDA-DATA` FAT32 分区 |
| U 盘（仅 DD 写入 ISO） | 否 | 无 `TDA-DATA`，进入内存模式 |
| CD/DVD | 否 | 只读；可在硬盘/另一 U 盘创建 `TDA-DATA` |
| 虚拟光驱 | 否 | 可用额外虚拟磁盘提供 `TDA-DATA` |
| 安装到硬盘 | 是 | 目标盘 p3 自动创建 `TDA-DATA` |

### 8.5 使用 Rufus 制作 U 盘（Windows）

本 ISO 是 **ISOHybrid** 镜像：同时带 BIOS 混合 MBR、GPT ESP 和 UEFI El Torito。
Rufus 写入本镜像时会使用 **DD 映像模式（DD Image mode）**，逐字节保留上述
引导结构，因此同一支 U 盘可同时在 BIOS/Legacy 与 UEFI 下启动。

1. 从 <https://rufus.ie> 下载 Rufus 4.x（便携版即可），插入 U 盘；
2. `设备 / Device` 选择目标 U 盘（**整盘数据会被清除**）；
3. `引导类型选择 / Boot selection` 选择 `tda-os-1.3.1-x86_64.iso`；
4. Rufus 识别为 ISOHybrid 后会自动使用 **DD 映像模式**。若界面仍显示
   `ISO 映像模式 / ISO Image mode`，请手动改为 **DD 映像模式**；
5. `分区类型 / Partition scheme` 与 `目标系统 / Target system` 在 DD 模式下
   不参与写入；如可调整，选择 `MBR` + `BIOS 或 UEFI`；
6. 点击 `开始 / Start`，确认清除 U 盘数据，等待“准备就绪 / READY”；
7. **不要**在 Windows 提示“需要格式化”时格式化 U 盘，否则会破坏引导记录。

启动：

- **BIOS/Legacy**：固件中启用 CSM/Legacy（或关闭纯 UEFI），关闭 Secure Boot，
  启动项选择 USB HDD / Removable Device；
- **UEFI**：关闭 Secure Boot，启动项选择 `UEFI: <U 盘名称>`；
- 两种模式都应直接进入警示页。若 BIOS 提示 `no bootable device`，确认第 4 步
  使用的是 **DD 模式**，而不是 ISO 模式。

DD 写入后 U 盘剩余空间不会自动创建持久化分区。推荐在 Linux 下使用
`deploy/deploy-usb.sh` 重新制作（自动创建 `TDA-DATA`），或先把系统安装到
硬盘（安装器自动创建分区）。Windows“磁盘管理”对 ISOHybrid GPT 的支持因
版本而异；若无法新建卷或提示初始化磁盘，**不要初始化/转换为 MBR**，否则
会破坏 UEFI 启动结构。详见 [docs/01-deployment.md](docs/01-deployment.md)
第 3 节。

---

## 9. 安装到硬盘

### 9.1 前置条件

- 目标磁盘至少 512 MB；建议 ≥ 8 GB；
- 目标磁盘上的所有分区和数据会被**彻底擦除**；
- 支持 SATA/AHCI、SAS/SCSI、NVMe、USB、eMMC、virtio、VMware PVSCSI、
  LSI Logic、MegaRAID、HP Smart Array 等常见控制器；
- 启动 ISO/U 盘和当前运行盘不会出现在可安装列表中。

### 9.2 操作步骤

1. 从 ISO/U 盘启动，按 `F2`，输入默认密码 `cesi@1234`；
2. `Tab` 到“关于”，选择“安装到硬盘 / Install to disk”；
3. 在磁盘列表中选择目标盘（`↑↓`），必要时按 `R` 刷新；
4. 核对型号、容量、接口、分区信息；按 `Enter` 进入确认页；
5. 阅读数据清除警告，输入 `YES` 开始；
6. 等待分区、格式化、GRUB/ESP 写入完成；界面显示日志路径；
7. 关机/重启，移除 ISO/U 盘；
8. 在固件启动项中选择硬盘（BIOS 或 UEFI），应直接进入警示页；
9. 首次硬盘启动会在 p3 创建默认配置；后续管理修改持久保存在 p3。

### 9.3 分区结构

| 分区 | 大小 | 类型 | 内容 |
| --- | --- | --- | --- |
| p1 | 1 MiB | BIOS boot（EF02） | GRUB `core.img` |
| p2 | 128 MiB | EFI System（EF00，FAT32，`TDA-EFI`） | `BOOTX64.EFI`、内核、initramfs、GRUB 配置 |
| p3 | 最多 2 GiB | Basic Data（FAT32，`TDA-DATA`） | `/tda/config.ini`、日志、LOGO |

安装日志：

- 无持久化介质：`/run/tda/install.log`
- 有 `TDA-DATA`：`/data/tda/install.log`
- 安装成功：`TDA-DATA:/tda/install.log`

### 9.4 重装、升级与数据清除

- 安装会重新创建 GPT 和全部分区，**原 p3 中的设备信息、密码、日志、LOGO
  会丢失**；
- 仅升级引导/内核时，保留 p3 不动即可保留配置；
- 仅清除 TDA 数据：删除 p3 中的 `/tda/` 目录，不要删除整个分区；
- 详细策略见 [docs/06-install-to-disk.md](docs/06-install-to-disk.md)。

---

## 10. 管理界面

| 页面 | 内容 |
| --- | --- |
| 设备信息 | 部门、责任人、固定资产编号、设备型号、设备密级、序列号、备注 |
| 安全设置 | 修改密码、管理快捷键、自动锁定、失败次数、锁定时长 |
| 显示模式 | 三种警示页模式切换；按模式配置 LOGO、全部文字、字段标签、显示开关和自定义布局 |
| 字段显示 | 本机禁用模式的七个设备字段显示/隐藏 |
| 操作日志 | `/data/tda/admin.log`，支持滚动/翻页 |
| 关于 | 版本、构建日期、分辨率、存储状态、键盘、运行时长、快捷键、只读佐证信息、重启/关机/安装/返回 |

默认值：

| 项目 | 默认值 |
| --- | --- |
| 管理快捷键 | `F2`（F1–F12 可改） |
| 警示页关机快捷键 | `F8`（F1–F12 可改，与管理/重启快捷键互斥） |
| 警示页重启快捷键 | `F6`（F1–F12 可改，与管理/关机快捷键互斥） |
| 关机/重启确认倒计时 | 30 秒，可取消 |
| 管理密码 | `cesi@1234`（至少 8 位） |
| 自动锁定 | 120 秒 |
| 登录失败上限 / 锁定时长 | 5 次 / 60 秒 |
| 持久化卷标 | `TDA-DATA`（FAT32） |

> **安全提示**：`cesi@1234` 是公开的初始密码。首次登录后立即修改；忘记密码时
> 只能删除 `TDA-DATA:/tda/config.ini` 恢复出厂设置，系统没有后门密码。

---

## 11. LOGO 规范与替换

### 11.1 内置 LOGO

| 文件 | 用途 | 导出尺寸 |
| --- | --- | --- |
| `Logo.png` | 默认警示页 | 1724×2048 RGBA |
| `GB.png` | GB 46864 声明模式 | 1997×2048 RGBA |
| `Login.png` | 登录页固定；也可用于警示页 | 2048×1689 RGBA |

统一规格：

- sRGB、8 位 RGBA、透明背景；
- 长边 2048 像素，四周 4% 透明安全边距；
- 透明像素按最近不透明像素扩散，避免缩放白边；
- 页面等比缩放，不拉伸：完整警示页最大 280×220，GB 模式最大 520×470，
  登录页最大 300×180；
- 深色/浅色背景下均无白色斑点、白边或压缩噪点。

高分辨率源文件在 [`assets/source/`](assets/source/)：

- `Logo.svg`、`Login.svg`（文字已转曲）；
- `GB-original.png`、`GB-master.png`；
- `Logo-master.png`、`Login-master.png`（4096 像素母版）。

### 11.2 管理界面替换

#### 从 USB 导入（推荐，三种模式通用）

1. 登录 → `Tab` 到“显示模式” → `↓` 到“本模式 LOGO” → `Enter`；
2. 在选择器中按 `U` 打开“从 USB 导入 LOGO”；
3. 插入 U 盘，选择 USB 分区（支持多分区），`Enter` 以**只读**方式挂载；
4. 浏览目录，选择 PNG/JPG/JPEG/ICO/BMP 文件；列表只显示支持的图像类型，
   支持中文和英文文件名；
5. 系统校验扩展名与实际内容、文件大小（≤ 10 MB）、像素尺寸（≤ 4096×4096）
   并显示预览；PNG/ICO 透明区域以棋盘格展示；JPEG 按原图不透明背景显示；
6. `Enter`/`Y` 确认替换，`Esc`/`N` 返回，`U` 安全卸载；
7. 导入成功后当前模式立即刷新，其他模式不受影响；USB 已只读卸载，可以安全拔出；
8. 按 `D` 可将当前模式 LOGO 恢复为默认内置 LOGO。

导入流程：

- 文件先复制到 `TDA-DATA` 的临时文件，回读解码校验后原子替换；
- 旧自定义 LOGO 备份为 `/tda/mode-<模式>.bak`，失败时自动回滚；
- 统一转换为标准 PNG 保存为 `/tda/mode-<模式>.png`，配置只记录本机文件名，
  不保存 USB 路径、外链或临时挂载路径；
- 存储空间不足、写入失败、配置保存失败或 USB 被拔出时保留原 LOGO，并在界面
  和 `admin.log` 中给出原因；
- 操作日志记录时间、模式、分区/文件系统、文件名、类型、尺寸和成功/失败结果。

USB 与安全约束：

- 支持 FAT12/16/32、exFAT、NTFS；内核模块随镜像提供；
- USB 以 `MS_RDONLY`、`nosuid`、`nodev`、`noexec` 挂载，不向 U 盘写入数据；
- 仅接受普通文件，拒绝符号链接、特殊文件和路径遍历；
- 未检测到 `TDA-DATA` 持久化分区时拒绝导入，避免重启后丢失；
- 插入/拔出 U 盘后在分区列表自动重新扫描，也可按 `R` 手动刷新；
- 导入前请确认 USB 设备，导入完成后按 `U` 或 `Esc` 安全卸载再拔出。

#### 内置或本机图片

1. 选择 `Logo.png`、`GB.png`、`Login.png`，或 `/tda/logo/` 中的自定义图片；
2. `↑↓` 预览，`Enter` 应用，`Esc` 取消；
3. 选择结果只影响当前显示模式，写入 `config.ini`，重启后保持；
4. 登录页始终固定 `Login.png`。

自定义图片要求：

- PNG（推荐，支持透明）/ JPEG / ICO / BMP；
- ≤ 4 MB（`/tda/logo/` 候选）或 ≤ 10 MB（USB 导入），解码后最大边长 ≤ 4096；
- 建议长边 1024–2048、透明背景、四周留白；
- 放入 `TDA-DATA:/tda/logo/` 后重新打开选择器。

> JPG/JPEG 无透明通道，按原图背景显示；需要透明背景请使用 PNG。JPEG 的
> EXIF 方向会在导入时应用；ICO 会自动选择适合显示的多尺寸图层。

### 11.3 构建时替换

```bash
# 直接替换导出图
cp your-logo.png assets/Logo.png
make clean && make iso DEV=0

# 或修改 assets/source/ 后重新生成
pip install --target /tmp/logo_tools cairosvg
TDA_LOGO_TOOLS=/tmp/logo_tools python3 -I scripts/gen_logo_assets.py
make clean && make iso DEV=0
```

---

## 12. 配置与持久化

`TDA-DATA` 是 FAT32 分区，卷标必须完全等于 `TDA-DATA`（大写、连字符）。系统
启动时扫描并挂载到 `/data`，配置目录为 `/data/tda/`。

| 文件 | 内容 |
| --- | --- |
| `/data/tda/config.ini` | 设备信息、安全策略、密码哈希、三种显示模式的 LOGO/文字/布局 |
| `/data/tda/admin.log` | 操作日志（超过 512 KB 轮转为 `admin.log.1`） |
| `/data/tda/logo/` | 自定义 LOGO 候选目录 |
| `/data/tda/mode-*.png` | 各模式导入/选择的 LOGO（统一标准 PNG） |
| `/data/tda/mode-*.bak` | 通过 USB 导入前备份的上一份自定义 LOGO |
| `/data/tda/custom-layout.ini` | 自定义布局导入/导出文件（按 E/I 生成/读取） |
| `/data/tda/install.log` | 最近一次硬盘安装日志 |

未检测到 `TDA-DATA` 时使用 `/run/tda/` 内存目录，修改在重启/断电后丢失，警示页
左上角会显示持久化不可用提示。

配置模板见 [`config/config.ini.example`](config/config.ini.example)；完整字段说明
见 [docs/03-config-and-logo.md](docs/03-config-and-logo.md)。`[security]` 中的
`shortcut`、`poweroff_shortcut`、`reboot_shortcut` 分别对应管理、警示页关机和
警示页重启快捷键，默认 `F2` / `F8` / `F6`，三者必须互不相同。`[warning] mode`
选择 `disabled` / `compliance` / `custom`，`[mode_disabled]`、`[mode_compliance]`、
`[mode_custom]` 保存各模式文字和 LOGO，`[layout]` 保存自定义模式的 16 个元素
上限内的布局。

---

## 13. VMware 与虚拟化测试

### 13.1 已完成的等价验证

当前发布在 **QEMU 10.2.1 + SeaBIOS/OVMF** 下完成：

- BIOS 光盘启动、UEFI 光盘启动；
- BIOS U 盘启动（qemu-xhci + usb-storage）、UEFI U 盘启动（GPT ESP）；
- Rufus DD 等价布局（1 GiB 原始镜像，ISO 写在偏移 0）BIOS/UEFI 均启动；
- 安装器枚举并显示：NVMe、SATA、VMware PVSCSI、LSI SCSI、USB、virtio；
- 安装到 PVSCSI / SATA 虚拟磁盘，移除 ISO 后从硬盘启动；
- BIOS + PVSCSI、UEFI + SATA 启动通过；
- 硬盘安装后配置/LOGO 选择持久化；
- 1920×1080 与 1280×1023 分辨率下界面完整；
- USB LOGO 导入：FAT32、exFAT、NTFS、多分区 U 盘识别与只读挂载；
  中文/英文文件名、PNG/JPG/ICO 预览与导入；
- 损坏文件、超过 10 MB 文件、扩展名与内容不一致均被拒绝，原配置不变；
- 导入后移除 USB 并重启，LOGO 保持；三种模式导入互不影响；
- 旧 LOGO 自动备份、恢复默认 LOGO 和操作日志记录正常。

### 13.2 真实 VMware 说明

- 本机没有 VMware Workstation/ESXi，**未在真实 VMware 中完成最终验收**；
- 安装器已包含 `vmw_pvscsi`、`mptspi`、`mptsas`、`mpt3sas`、`megaRAID` 等模块，
  并用 QEMU 的 `pvscsi`、`lsi53c895a` 控制器做等价验证；
- QEMU OVMF **不带 PVSCSI 的 UEFI 驱动**，因此 QEMU 下 UEFI + PVSCSI 无法启动；
  SATA UEFI 已通过。真实 VMware 固件通常带 PVSCSI UEFI 驱动，仍需现场复核；
- 建议 VMware 验收使用：SATA 或 NVMe 虚拟磁盘 + BIOS/UEFI 各一次，另加
  LSI Logic / PVSCSI 的 BIOS 模式各一次。

### 13.3 已知问题

- 物理机 BIOS/UEFI、USB/CD 刻录、Secure Boot 关闭流程尚未在真实硬件验收；
- 本机未运行 Windows 版 Rufus 本体；已按 Rufus 4.x 源码的 ISOHybrid 扫描与
  DD 写入逻辑构造 1 GiB U 盘镜像，并在 QEMU BIOS/OVMF 下验证启动；
- 旧版 CESI 命名的 `CESI-DATA`/`/cesi` 数据不会自动迁移到 `TDA-DATA`/`/tda`；
- 镜像未签名，Secure Boot 开启时拒绝启动；
- ISO 约 93 MiB，包含完整内核与多控制器模块，不适合极小容量介质。

---

## 14. 下载与校验

- Release 页面：<https://github.com/hackliu/TDA-OS/releases/latest>
- 资产：
  - `tda-os-1.3.1-x86_64.iso`
  - `tda-os-1.3.1-x86_64.iso.sha256`

校验：

```bash
sha256sum -c tda-os-1.3.1-x86_64.iso.sha256
```

写入 U 盘（**会清空目标盘**）：

```bash
sudo dd if=tda-os-1.3.1-x86_64.iso of=/dev/sdX bs=4M conv=fsync,notrunc status=progress
```

或使用仓库脚本（自动创建持久化分区）：

```bash
sudo deploy/deploy-usb.sh /dev/sdX
```

---

## 15. 常见问题 FAQ

### Q1：默认密码是什么？怎么改？

默认 `cesi@1234`。登录后进入“安全设置 → 管理密码”，输入当前密码和两次新密码。
密码至少 8 位，使用 PBKDF2 哈希保存。**首次部署后必须修改。**

### Q2：忘记密码怎么办？

系统没有后门密码。挂载 `TDA-DATA` 分区，删除或备份 `tda/config.ini`，重启后
恢复出厂默认密码和默认设备信息。该操作会丢失全部配置、日志和自定义 LOGO。

### Q3：警示页为什么显示“持久化存储未就绪”？

没有找到卷标为 `TDA-DATA` 的 FAT32 分区。检查：

- 分区是否存在并格式化为 FAT32；
- 卷标是否完全等于 `TDA-DATA`；
- 是否被其他系统挂载/占用；
- 安装到硬盘时 p3 是否被删除或重新格式化。

### Q4：合规声明模式下为什么看不到设备信息和标题？

这是该模式的设计行为。合规声明模式只显示 LOGO、GB 46864-2025 声明和右下角
快捷键提示，避免把设备归属信息混入送检页面。按 `F2` 仍可进入管理界面；按
`F8`/`F6` 仍会弹出关机/重启二次确认。需要完整信息时切换到“本机禁用模式”；
需要特殊版式时使用“用户自定义模式”。

### Q5：Secure Boot 开启无法启动？

镜像未签名。关闭 Secure Boot 或使用单位密钥自行签名 GRUB/内核。详见
[docs/01-deployment.md](docs/01-deployment.md)。

### Q6：VMware 中看不到虚拟磁盘？

确认虚拟机磁盘控制器为 SATA、NVMe、LSI Logic 或 PVSCSI；不要把启动 ISO 所在的
虚拟光驱/U 盘当作安装目标。安装器会排除启动介质和当前运行盘。若仍看不到，附
VMware 版本、控制器类型和 `install.log` 提交 Issue。

### Q7：为什么没有 shell / 网络 / SSH？

这是安全设计。TDA-OS 定位为单用途警示终端，不提供通用操作系统入口。需要远程
管理、审计或批量运维时，应配合单位现有终端管控/MDM 体系，而不是在本系统内加入
网络服务。

### Q8：能否在 1024×768 下使用？

可以。界面以 1920×1080 设计空间等比缩放并留边，建议 1024×768 及以上。低于该
分辨率时文字会变小，不建议用于正式部署。

### Q9：如何升级？

保留 p3（`TDA-DATA`）不动，替换 ISO/引导文件并重新安装 p1/p2；或直接启动新
ISO 使用。升级前备份 `tda/config.ini`、`tda/custom-layout.ini`、`tda/logo/` 和 `tda/mode-*`。
重装会重建 GPT，必须先备份 p3。

### Q10：能否修改开机警示文案和布局？

可以。v1.2.0 起，管理员可在“显示模式”页分别修改三种模式的 LOGO、标题、
声明、字段标签、快捷键提示、系统名称、空值占位和底部说明；用户自定义模式还
提供可视化布局编辑器，可增删元素并设置位置、尺寸、字号、对齐、颜色、行距、
换行和中英文文本。三种模式的 LOGO 还可从 USB 导入（PNG/JPG/ICO，支持
FAT32/exFAT/NTFS）。修改需要先通过密码登录，并立即写入
`TDA-DATA:/tda/config.ini`。“关于”页的只读佐证信息仍编译在镜像中，
不提供修改入口。

### Q11：警示页的关机/重启快捷键是什么？如何取消？

默认 `F8` 关机、`F6` 重启。按下后出现 30 秒倒计时确认框：

- `Enter` 或 `Y`：立即执行；
- `Esc` 或 `N`：取消；
- 30 秒内无操作：自动取消，不做任何操作。

快捷键可在“安全设置”中分别修改，按 `R` 恢复默认 `F2` / `F8` / `F6`。三个
快捷键必须互不相同。三种显示模式都保留右下角快捷键提示（可按模式配置），
快捷键功能和二次确认不变。

### Q12：Caps Lock 为什么没有反应？密码区分大小写吗？

系统支持 Caps Lock 大小写切换并同步键盘指示灯；登录页、设备信息编辑、密码
修改和安装确认输入均生效。密码**区分大小写**：默认密码必须按 `cesi@1234`
的小写形式输入。登录页和密码修改框在 Caps Lock 开启时会显示黄色提示。
如果指示灯不亮，可能是键盘固件不响应 LED 输出；大小写输入本身仍然有效。
USB 键盘热插拔后会自动继承当前 Caps Lock 状态。按键映射按美式（US）键盘
布局解释字母和符号；非美式布局的字母与 Caps Lock 不受影响，但部分符号键
可能按 US 键位输入。

### Q13：Rufus 制作后 BIOS/Legacy 无法启动？

请确认 Rufus 使用的是 **DD 映像模式（DD Image mode）**，而不是 ISO 映像模式。
本 ISO 的 BIOS 引导记录、GPT ESP 和 UEFI El Torito 是作为一个整体设计的；
Rufus 的 ISO 模式会用自己的 GRUB 核心重建引导，跨 GRUB 版本时可能导致 BIOS
启动失败。镜像已按 DD 模式设计，Rufus 通常会自动选择 DD；若仍显示 ISO 模式，
请手动切换。DD 写入后 Windows 可能提示格式化 U 盘，**不要格式化**。另外请
在固件中关闭 Secure Boot，BIOS 模式还需启用 CSM/Legacy。

### Q14：管理界面“从 USB 导入 LOGO”提示未检测到 USB 设备？

先看导入向导里的“诊断”行：

- `主机控制器：未检测到`：BIOS 中启用 `XHCI Hand-off`/`Legacy USB Support`，
  或为虚拟机添加 USB 控制器；
- 控制器存在但 `USB 设备 0`：换端口/线缆，避开 Hub 和扩展坞；VMware 需启动
  宿主机 USB 仲裁服务，并在“虚拟机 → 可移除设备”中把 U 盘连接到客户机；
- `USB 存储 0`：确认设备是 U 盘/移动硬盘，而不是键盘或加密狗；
- `文件系统不受支持：ext4/BitLocker/LUKS`：备份后格式化为 FAT32、exFAT 或
  NTFS（系统不写入 U 盘）。

完整检查清单（实体机、BIOS、VMware、文件系统、日志字段）见
[docs/08-usb-troubleshooting.md](docs/08-usb-troubleshooting.md)。

### Q15：VMware 里 U 盘一直是灰色/连接不上？

先确认宿主机服务：Linux 执行 `systemctl start vmware-usbarbitrator` 并
`systemctl enable vmware-usbarbitrator`；Windows 在 `services.msc` 中启动
`VMware USB Arbitration Service`（`VMUSBArbService`）。然后关闭占用设备的
宿主机程序，在 `虚拟机 → 可移除设备` 中选择“连接（断开与主机连接）”。
虚拟机 USB 控制器优先选 USB 3.1；老设备可切到 USB 2.0 排查；硬件版本过低
可能只提供 USB 1.1，建议升级虚拟硬件兼容性。详见
[docs/08-usb-troubleshooting.md](docs/08-usb-troubleshooting.md)。

---

## 16. 验收测试清单

当前 v1.3.1 已完成（QEMU）：

- [x] BIOS 光盘启动进入警示页；
- [x] UEFI 光盘启动进入警示页；
- [x] BIOS U 盘启动、UEFI U 盘启动（1 GiB DD 等价镜像）；
- [x] Rufus DD 等价布局：1 GiB U 盘镜像（ISO 写入偏移 0）BIOS 启动；
- [x] Rufus DD 等价布局：1 GiB U 盘镜像（GPT ESP）UEFI 启动；
- [x] Rufus 扫描逻辑：镜像不含 `efi*.img`/`/EFI/BOOT/*.efi`/`i386-pc` 标记，
      自动按 DD 模式写入，不进入 ISO Image 模式；
- [x] 默认本机禁用模式完整显示标题、字段、底部说明、快捷键提示和 `TDA-OS`；
- [x] 管理界面切换三种模式，切换需二次确认，确认后立即生效；
- [x] 合规声明模式仅显示 LOGO、46864-2025 声明和右下角快捷键提示；
- [x] 用户自定义模式可增删/显示隐藏元素，调整位置、尺寸、字号、对齐、颜色、
      行距、换行和中英文文本，实时预览并保存；
- [x] 三种模式分别保存 LOGO 和文字，重启后保持；
- [x] 合规声明编辑出现风险提示，声明可一键恢复默认；
- [x] 自定义布局可导出、恢复默认并重新导入；
- [x] 配置异常/LOGO 损坏回退到对应模式默认值；
- [x] 登录页固定 `Login.png`；
- [x] 三种模式均可从 USB 导入 LOGO，互不影响，写入 `TDA-DATA` 后重启保持；
- [x] FAT32、exFAT、NTFS 与多分区 U 盘识别、分区选择、只读挂载和安全卸载；
- [x] PNG（透明）、JPG/JPEG（EXIF 方向）、ICO（多尺寸选层）及中英文文件名；
- [x] 损坏文件、超过 10 MB、扩展名/内容不一致明确提示且不破坏原 LOGO；
- [x] 导入采用临时文件、回读校验、原子替换，旧 LOGO 备份为 `mode-*.bak`；
- [x] 恢复默认 LOGO 正常，导入/恢复结果写入 `admin.log`；
- [x] `F2` + `cesi@1234` 进入管理界面；
- [x] Caps Lock 开启时输入大写、关闭时小写，登录密码按大小写校验；
- [x] Shift 临时反向大小写；登录页/密码修改框显示 Caps Lock 状态；
- [x] 中文输入法激活时大写字母直接输入，小写拼音和候选词选择不受影响；
- [x] 警示页 `F8`/`F6` 弹出 30 秒倒计时确认，确认执行、Esc 取消、超时不执行；
- [x] 警示页右下角显示 `关机 F8 / 重启 F6` 与 `TDA-OS`，不遮挡主内容；
- [x] 三种模式下 `F2`/`F8`/`F6` 均有效，关机/重启均弹出二次确认；
- [x] 自定义模式布局改动写入 `config.ini`，重启后保持；
- [x] 安全设置可修改三个快捷键、`R` 恢复默认，重启后保持；
- [x] “关于”页关机二次确认，取消不执行；确认后保存配置并安全关机；
- [x] 修改设备信息/密码/快捷键/自动锁定并持久化；
- [x] “关于”页只读 `刘大硕 BI1IHA`；
- [x] 安装器枚举 NVMe/SATA/PVSCSI/LSI/USB/virtio；
- [x] 安装到 PVSCSI/SATA，移除 ISO 后 BIOS/UEFI 从硬盘启动；
- [x] 安装日志写入 `TDA-DATA:/tda/install.log`；
- [x] 1920×1080 与 1280×1023 界面完整；
- [x] USB 2.0（EHCI/UHCI）与 USB 3.0（xHCI）控制器下均能枚举 FAT32 U 盘；
- [x] exFAT、NTFS 分区识别与只读挂载；
- [x] 打开导入向导后热插入 U 盘，2 秒内自动出现；
- [x] ext4/BitLocker/LUKS 等不支持文件系统给出明确原因；
- [x] 导入向导显示设备型号、USB 链路速度、文件系统、容量、卷标和状态；
- [x] 启动日志记录 USB 控制器/设备/存储清单。

待现场验收：

- [ ] 真实键盘 Caps Lock 指示灯状态（QEMU 不呈现键盘 LED）；
- [ ] USB 键盘热插拔后 Caps Lock 指示灯继承；
- [ ] 真实 VMware Workstation/ESXi（SATA/NVMe/LSI/PVSCSI）；
- [ ] VMware USB 3.1/2.0 控制器与宿主机 USB 仲裁服务实测；
- [ ] 物理机 USB 2.0/3.0 端口与 BIOS `XHCI Hand-off` 实测；
- [ ] 物理机 BIOS/UEFI、USB/CD 刻录；
- [ ] Secure Boot 关闭流程或自定义签名；
- [ ] 目标单位实际磁盘控制器/RAID 卡；
- [ ] 1024×768 实机显示效果。

完整记录表见 [docs/04-bios-uefi-verification.md](docs/04-bios-uefi-verification.md)。

---

## 17. 版本记录

| 版本 | 日期 | 内容 |
| --- | --- | --- |
| v1.3.1 | 2026-12-06 | 修复实体机/VMware 无法识别 USB：显式收集 xHCI/EHCI/OHCI/UHCI、usbcore、sd_mod 和 usb-storage 依赖并在构建期校验；启动日志与导入向导新增 USB 诊断；uevent 热插拔自动刷新；识别 ext4/BitLocker/LUKS 等不支持文件系统并给出原因；分区列表显示型号、链路速度、容量、卷标和挂载状态；新增 USB 排查文档、可选 udev 规则 |
| v1.3.0 | 2026-12-06 | 三种显示模式的 LOGO 支持从 USB 导入：FAT12/16/32、exFAT、NTFS、多分区、只读挂载、热插拔刷新；PNG/JPG/ICO/BMP 校验与预览、中文文件名、EXIF 方向、ICO 多尺寸；临时文件+回读校验+原子替换、旧 LOGO 备份、失败回滚、恢复默认和操作日志 |
| v1.2.0 | 2026-12-06 | 新增三种显示模式（本机禁用/合规声明/用户自定义）；按模式配置 LOGO、文字、字段标签和显示开关；自定义可视化布局编辑器、实时预览、导入导出、恢复默认；合规风险提示和一键恢复声明 |
| v1.1.2 | 2026-12-06 | GB 声明模式明确只显示 GB LOGO、声明和右下角快捷键提示；隐藏系统名称、设备信息和其他文字；快捷键仍全局生效 |
| v1.1.1 | 2026-12-06 | ISO 改为 Rufus DD 兼容布局；U 盘在 BIOS/Legacy 与 UEFI 下均可启动；`deploy-usb.sh` 自动选择最新 ISO |
| v1.1.0 | 2026-12-06 | Caps Lock/指示灯、中文输入法配合；警示页 F8 关机/F6 重启二次确认与右下角提示；关于页安全关机；快捷键可配置与恢复默认 |
| v1.0.0 | 2026-12-06 | 首个公开版本：警示页、管理界面、三 LOGO/GB 声明、关于佐证、硬盘安装、BIOS/UEFI |

详细变更见 [CHANGELOG.md](CHANGELOG.md) 和 GitHub Releases。

---

## 18. 贡献与反馈

- 贡献指南：[CONTRIBUTING.md](CONTRIBUTING.md)
- 安全策略：[SECURITY.md](SECURITY.md)
- Bug/功能建议：<https://github.com/hackliu/TDA-OS/issues>
- 安全漏洞：请使用 GitHub Security Advisories 私下报告。

提交前请确认没有真实单位信息、密码、私钥、资产清单或构建产物。

---

## 19. 许可证与第三方组件

- 本项目源代码采用 **MIT License**，见 [LICENSE](LICENSE)。
- Linux 内核（GPL-2.0）、GRUB 2（GPL-3.0）、FreeType（FTL/GPL-2.0）、
  libpng/zlib/brotli、Noto Sans CJK（OFL-1.1）、stb_image（Public Domain/MIT）、
  拼音数据（MIT）等第三方组件声明见 [LICENSE-NOTICE.md](LICENSE-NOTICE.md)。
- 再分发 ISO 时请保留 `LICENSE-NOTICE.md` 及相应许可证文本，并遵守 GPL 的源码
  提供义务。

---

## 20. English Summary

**TDA-OS (Terminal Disable Alert OS)** is a minimal, offline x86_64 Linux image for
disabled or quarantined terminals. It boots directly into a full-screen bilingual
warning page (`This device is disabled` / `本机已禁用`), shows asset ownership
fields, and hides desktop, shell, package manager, and network access. A
keyboard shortcut (default `F2`) plus password (`cesi@1234`, change on first
login) opens a password-protected administration UI.

Key features:

- Three independently configurable warning-page modes: **device disabled**
  (full title, fields, footer, shortcut hint and system name), **compliance
  declaration** (logo, GB 46864-2025 declaration and bottom-right shortcut hint
  only), and **custom layout** (add/remove/reorder-free elements with position,
  size, font, alignment, colour, spacing, wrapping, Chinese/English text and
  live preview). Each mode stores its own logo and text; mode switching requires
  confirmation and survives reboot.
- Built-in logos `Logo.png`, `GB.png` and `Login.png`; the login page always uses
  `Login.png`. Custom layout import/export uses `TDA-DATA:/tda/custom-layout.ini`.
- Compliance declaration edits show a risk warning and can be reset to the
  built-in wording with one key.
- Full Caps Lock support with keyboard LED synchronisation, Shift inversion,
  case-sensitive passwords, and on-screen Caps Lock hints.
- Warning-page power-off (`F8`) and restart (`F6`) hotkeys with a 30-second
  confirmation countdown; the bottom-right corner shows the configured
  shortcuts and system name in the disabled mode (in compliance mode only the
  shortcut hint is shown; the hotkeys remain active in every mode).
- About-page “Power off” action with confirmation, configuration save, safe
  ACPI shutdown, and explicit failure reporting.
- Persistent FAT32 `TDA-DATA` partition for device info, PBKDF2 password hash,
  logs, and logos.
- Install-to-disk with GPT, BIOS boot, EFI System Partition, and `TDA-DATA`;
  supports SATA/SAS/SCSI/NVMe/USB/eMMC/virtio/VMware PVSCSI/LSI/MegaRAID.
- BIOS/UEFI hybrid ISO; Secure Boot must be disabled or the boot chain signed
  with organizational keys. On Windows, write it with Rufus 4.x in **DD Image
  mode** (Rufus selects DD automatically for this image); the resulting USB
  boots in both BIOS/Legacy and UEFI modes.
- MIT-licensed source; third-party notices in `LICENSE-NOTICE.md`.

Tested with QEMU 10.2.1 (SeaBIOS/OVMF). Real VMware and physical-hardware
acceptance are still recommended; see [docs/06-install-to-disk.md](docs/06-install-to-disk.md)
and [docs/04-bios-uefi-verification.md](docs/04-bios-uefi-verification.md).

---

**TDA-OS — keep disabled terminals visibly disabled.**
