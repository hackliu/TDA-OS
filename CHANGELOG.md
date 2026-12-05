# Changelog

本项目遵循 [Semantic Versioning](https://semver.org/)。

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
