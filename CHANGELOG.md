# Changelog

本项目遵循 [Semantic Versioning](https://semver.org/)。

## v1.1.1 — 2026-12-06

### 修复

- ISO 改为 Rufus DD 兼容布局：UEFI FAT 镜像在 ISO9660 树中命名为
  `boot/grub/uefi.img`，ISO 根目录不再暴露 `efi*.img`、`/EFI/BOOT/*.efi`
  或 `i386-pc` 等 Rufus ISO 模式标记。Rufus 4.x 会将镜像识别为纯 DD 镜像，
  逐字节写入，保留 BIOS 混合 MBR、GPT ESP 和 UEFI El Torito，避免其用
  版本不匹配的 GRUB 核心重建引导导致 BIOS 启动失败。
- `deploy/deploy-usb.sh` 不再硬编码 v1.0.0 ISO 路径；默认自动选择 `dist/`
  中最新的 `tda-os-*-x86_64.iso`，也可通过 `TDA_ISO` 环境变量或第二个参数
  指定。
- `README.md`、部署指南和验收文档补充 Rufus 4.x DD 模式操作步骤、BIOS/UEFI
  启动设置、持久化分区创建方法及 `no bootable device` 排查说明。

### 验证

- QEMU 10.2.1 + SeaBIOS：光盘、Rufus DD 等价 1 GiB U 盘镜像均启动；
- QEMU 10.2.1 + OVMF：光盘、Rufus DD 等价 1 GiB U 盘镜像均启动；
- 按 Rufus 4.x 源码的 ISOHybrid 扫描逻辑检查镜像标记，确认不会进入
  ISO Image 模式。

## v1.1.0 — 2026-12-06

### 新增

- 警示页关机/重启快捷键：默认 `F8` 关机、`F6` 重启，均弹出 30 秒倒计时
  二次确认框；`Enter`/`Y` 确认，`Esc`/`N` 或倒计时结束取消。
- 警示页右下角固定显示 `关机 F8 / 重启 F6` 与系统名称 `TDA-OS`；GB 声明模式
  下自动隐藏这两项提示，但快捷键仍然有效。
- “关于”页新增“关机 / Power off”操作，带高风险样式、二次确认、30 秒超时
  自动取消、配置先保存再关机，关机失败显示原因并写入日志。
- 安全设置新增“警示页关机快捷键”“警示页重启快捷键”，可与管理快捷键分别
  配置；`R` 一键恢复默认 `F2 / F8 / F6`，三个快捷键强制互不冲突。
- 登录页和管理密码修改框显示 Caps Lock 状态提示。
- 配置文件新增 `[security] poweroff_shortcut`、`reboot_shortcut`；旧配置加载时
  自动补齐默认值并消除快捷键冲突。

### 修复

- 修复 Caps Lock 大小写切换在部分键盘/多 evdev 节点下不生效的问题：
  按物理键盘去重、按键去抖、每个键盘独立跟踪 Shift/Ctrl/Alt；
- 同步 Caps Lock 指示灯：切换时向所有键盘发送 `EV_LED`，USB 键盘热插拔后
  自动继承当前 Caps Lock 状态；
- 中文输入法激活时，Caps Lock/Shift 产生的大写字母直接作为 ASCII 输入，
  不再被吞进拼音组合，同时不影响小写拼音和候选词选择；
- 密码输入保持大小写敏感，登录页和密码修改框明确提示 Caps Lock 状态。

## v1.0.0 — 2026-12-06

首个公开版本。

### 新增

- 正式命名 **TDA-OS**（Terminal Disable Alert OS，终端禁用警示操作系统）。
- 开机直接进入全屏中英文警示页：`本机已禁用 / This device is disabled`。
- 设备归属信息：部门、责任人、固定资产编号、设备型号、设备密级、序列号、备注，
  支持字段显示/隐藏与中英文标签。
- 密码保护的键盘管理界面：默认快捷键 `F2`，默认密码 `cesi@1234`；
  PBKDF2-HMAC-SHA256（120000 次迭代、随机盐）保存，不保存明文。
- 三个内置 LOGO：`Logo.png`、`GB.png`、`Login.png`。
  - 默认完整警示模式；
  - GB 46864-2025 合规声明模式（仅显示 GB 图与声明）；
  - 登录 Logo 可用于警示页完整模式，登录页始终使用 `Login.png`。
- LOGO 选择即时生效、重启保持；选择器显示当前生效项和预览。
- “关于”页只读佐证信息 `刘大硕 BI1IHA`。
- 安装到硬盘：GPT + BIOS boot + ESP + TDA-DATA；支持 SATA/SAS/SCSI/NVMe/
  USB/eMMC/virtio/VMware PVSCSI/LSI/MegaRAID 等控制器。
- 安装器显示磁盘型号、容量、接口、分区；支持 `R` 刷新、二次确认、安装日志
  和失败原因。
- 移除 ISO/U 盘后可从目标硬盘独立启动（BIOS 与 UEFI）。
- 操作日志、自动锁定、登录失败锁定、出厂恢复。
- 完整中文文档：部署、管理、配置与 LOGO、BIOS/UEFI 验收、安全设计、
  安装到硬盘。

### 修复

- 修复 LOGO 透明边缘白色斑点、白边和压缩噪点；重绘默认警示 LOGO 与登录
  LOGO，清理 GB 徽标并统一 2048 像素长边导出。
- 修复帧缓冲缩放时透明像素导致的白边（改用 Alpha 加权插值）。
- 修复 GB 声明模式仍显示标题、设备字段、底部提示和临时 toast 的问题。
- 修复自定义 LOGO 损坏时错误沿用旧内置 LOGO 的回退逻辑。

### 已知问题

- 未在真实 VMware Workstation/ESXi 中完成验收；已用 QEMU 的 `pvscsi`、
  `lsi53c895a`、SATA、NVMe、USB、virtio 做等价验证。
- QEMU OVMF 不带 PVSCSI 的 UEFI 驱动，UEFI + PVSCSI 无法在该环境验证；
  SATA UEFI 已通过。真实 VMware 固件通常带相应驱动，仍需现场复核。
- 镜像未签名，Secure Boot 开启时需关闭或自行签名。
- 未在物理机上完成最终验收；QEMU BIOS/UEFI 已通过。
- 从旧版 CESI 命名迁移时，TDA-DATA 卷标与 `/tda` 目录与旧版不兼容；
  需要按新版本重新部署或手工迁移配置。
