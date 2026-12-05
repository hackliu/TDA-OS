# 01 部署指南

本文说明 TDA-OS 的启动介质制作、持久化分区、固件设置和部署检查。

## 1. 交付物

| 文件 | 说明 |
| --- | --- |
| `dist/tda-os-1.0.0-x86_64.iso` | 混合 ISO，可写入 U 盘、刻录光盘或挂载为虚拟光驱；BIOS 与 UEFI 双启动 |
| `dist/tda-os-1.0.0-x86_64.iso.sha256` | ISO 校验值 |
| `deploy/deploy-usb.sh` | Linux 下写 U 盘并自动创建 `TDA-DATA` 持久化分区 |
| `docs/` | 部署、管理、配置、安装、验证、安全文档 |

除从 U 盘/光盘直接运行外，管理界面还提供“安装到硬盘”功能，可将系统完整
安装到 SATA/SAS/SCSI/NVMe/USB/eMMC/virtio/VMware PVSCSI 等磁盘，安装后
无需启动介质即可从硬盘启动（BIOS/UEFI 双模式）。详见文档 06。
详见 [06-install-to-disk.md](06-install-to-disk.md)。

## 2. 硬件要求

- CPU：x86_64（Intel/AMD 64 位），支持 Legacy BIOS 或 UEFI
- 内存：最低 512 MB，建议 1 GB
- 显示：固件提供线性帧缓冲（VGA/HDMI/DP 均可），建议 1024×768 及以上
- 输入：USB 或 PS/2 键盘
- 启动介质：U 盘（≥ 128 MB，建议 ≥ 1 GB）或 CD/DVD；也可使用虚拟光驱
- 持久化：U 盘剩余空间、内置硬盘上的 FAT32 分区，或独立 U 盘/移动硬盘

系统不使用 GPU 驱动、不加载网卡驱动、不联网；显示通过内核 `simpledrm` /
`efifb` / `vesafb` 完成。

## 3. 制作启动 U 盘（推荐：自动创建持久化分区）

> 以下操作会**完全清空**目标设备，请确认设备名（如 `/dev/sdb`，不要选成系统盘）。

```bash
sudo deploy/deploy-usb.sh /dev/sdX
```

脚本执行内容：

1. 检查目标未被挂载、容量足够；
2. 将 ISO 原样写入设备开头（保留 GRUB 混合 MBR 引导代码）；
3. 把 GPT 备份头移动到设备末尾，在剩余空间创建第 4 个分区，
   类型 `0700`、名称与 FAT 卷标均为 `TDA-DATA`（默认 512 MB，可用
   `--size 1G` 调整）；
4. 将该分区格式化为 FAT32；
5. 预建 `/tda/logo` 目录，便于首次启动前放入 LOGO。

完成后 U 盘同时具备：

- BIOS/CSM 启动能力（混合 MBR + El Torito）
- UEFI 启动能力（GPT 中的 EFI System Partition，含 `\EFI\BOOT\BOOTX64.EFI`）
- `TDA-DATA` 持久化分区（设备信息、密码哈希、日志、LOGO）

### 3.1 手工制作（Linux）

```bash
# 1) 写入 ISO（notrunc：设备比 ISO 大时不要截断设备）
sudo dd if=dist/tda-os-1.0.0-x86_64.iso of=/dev/sdX bs=4M conv=fsync,notrunc status=progress
# 保存 440 字节引导代码
dd if=dist/tda-os-1.0.0-x86_64.iso of=/tmp/mbr.bin bs=440 count=1

# 2) 扩展 GPT 到设备末尾并新增持久化分区
sudo sgdisk -e /dev/sdX
sudo sgdisk -n 4:0:+512M -t 4:0700 -c 4:TDA-DATA /dev/sdX
sudo dd if=/tmp/mbr.bin of=/dev/sdX bs=440 count=1 conv=notrunc
sudo partprobe /dev/sdX

# 3) 格式化
sudo mkfs.vfat -F 32 -n TDA-DATA /dev/sdX4
```

如果 U 盘原本有分区表，`/dev/sdX4` 的编号以 `lsblk` 显示为准。

### 3.2 制作启动 U 盘（Windows）

1. 使用 **Rufus**（选择“DD 映像模式”）或 **balenaEtcher** 将 ISO 写入 U 盘；
   不要使用“ISO 模式”，否则混合引导结构会被改写。
2. 打开“磁盘管理”，在 U 盘未分配空间上新建简单卷：
   - 文件系统：**FAT32**
   - 卷标：**TDA-DATA**（必须完全一致）
   - 大小：≥ 64 MB，建议 512 MB
3. 或用管理员命令提示符：

   ```bat
   diskpart
   list disk
   select disk N
   list partition
   create partition primary
   format fs=fat32 quick label=TDA-DATA
   assign
   exit
   ```

   注意 `select disk N` 必须是 U 盘；不要执行 `clean` 或“初始化磁盘”，
   否则会破坏启动结构。

4. 如需预置 LOGO，在 U 盘 `TDA-DATA` 卷根目录创建 `tda\logo\` 并放入图片。

### 3.3 光盘 / DVD

直接刻录 ISO（任意 ISO 刻录工具，无需解压）。光盘为只读介质，**修改无法持久化**：
每次启动都在内存中使用默认配置，警示页底部会显示持久化不可用提示。

若希望光盘启动 + 持久化，可在设备内置硬盘或另一个 U 盘上创建一个卷标为
`TDA-DATA` 的 FAT32 分区；系统启动时会自动扫描并挂载。

### 3.4 虚拟机 / 虚拟光驱

- VirtualBox：新建 x86_64 虚拟机，系统类型 Linux/Other；在“系统 → 主板”中选择
  EFI（UEFI）或关闭 EFI（BIOS）；光驱挂载 ISO。
- VMware：固件类型选 BIOS 或 UEFI；CD/DVD 使用 ISO 映像。
- QEMU：见 [04-bios-uefi-verification.md](04-bios-uefi-verification.md)。

虚拟机持久化测试：准备一个 FAT32 镜像并作为第二块磁盘挂载：

```bash
truncate -s 128M tda-data.img
mkfs.vfat -F 32 -n TDA-DATA tda-data.img
qemu-system-x86_64 -m 1024 \
  -drive if=none,id=cd,format=raw,file=dist/tda-os-1.0.0-x86_64.iso \
  -device ide-cd,drive=cd \
  -drive if=none,id=data,format=raw,file=tda-data.img \
  -device ide-hd,drive=data
```

## 4. 固件（BIOS/UEFI）设置

### 4.1 Legacy BIOS / CSM

- 开启 `Legacy Boot` / `CSM`；
- 启动顺序将 USB HDD 或 CD/DVD 置于首位；
- 若主板只允许 UEFI，可使用 UEFI 模式。

### 4.2 UEFI

- 关闭 `Secure Boot`（见下）；
- 启动模式选择 UEFI（不要选 Legacy）；
- 从 `UEFI: <U盘名称>` 或 `UEFI: <光驱>` 启动。

### 4.3 Secure Boot 说明

镜像中的 GRUB EFI 程序和 Linux 内核**未使用微软或贵单位密钥签名**。开启 Secure
Boot 时，固件会拒绝执行 `BOOTX64.EFI`，表现为黑屏或直接回到固件菜单。可选方案：

1. **推荐**：在固件中关闭 Secure Boot（`Security → Secure Boot → Disabled`）。
   本系统是离线专用镜像，不使用网络，风险可控。
2. 若单位强制开启 Secure Boot：使用自有 MOK/PK 密钥对 GRUB 与内核签名，并将
   GRUB 的 `shim`/公钥登记到固件。自行签名不在本交付范围内，需要修改构建流程；
   可参考 [05-security-and-design.md](05-security-and-design.md) 的签名章节。

### 4.4 关闭快速启动 / 休眠

Windows 的“快速启动”和休眠会把磁盘置于混合状态；部署前建议彻底关机
（`shutdown /s /t 0`），不要使用休眠。

## 5. 首次启动与验收

1. 插入 U 盘/光盘，开机选择对应启动项；
2. 数秒内出现全屏警示页：LOGO、`本机已禁用 / This device is disabled`、
   设备信息面板、底部提示；
3. 若使用 `deploy-usb.sh`，页面底部**不应**出现“持久化存储未就绪”提示；
4. 按默认快捷键 `F2`，输入 `cesi@1234` 进入管理界面；
5. 修改“部门”等字段，`Ctrl+S` 保存，确认提示“已保存”；
6. 通过“关于 → 重启设备”重启，确认修改仍然显示；
7. 安全设置中修改密码，重启后用新密码登录、旧密码失败。

完整验收步骤见 [04-bios-uefi-verification.md](04-bios-uefi-verification.md)。

## 6. 常见问题

| 现象 | 处理 |
| --- | --- |
| UEFI 启动黑屏或回到固件菜单 | 关闭 Secure Boot；确认从 `UEFI:` 项启动；确认 GPT 中有 EFI 分区（`sgdisk -p /dev/sdX` 应显示 `EF00 EFI boot partition`） |
| BIOS 启动提示 no bootable device | 确认使用 Rufus 的 DD 模式或 `deploy-usb.sh`；确认未用分区软件重建分区表 |
| 页面底部提示“持久化存储未就绪” | 未找到卷标为 `TDA-DATA` 的 FAT32 分区；检查卷标拼写、分区是否被格式化、是否被其他系统占用 |
| 修改重启后丢失 | 同上；光盘/只读介质无法持久化属正常现象 |
| 键盘无响应 | 使用 USB 键盘并确认固件开启 USB Legacy/UEFI USB 支持；换一个 USB 口；PS/2 键盘通常可用 |
| 显示内容偏小/黑边 | 系统按 1920×1080 设计空间等比缩放并留黑边，属于预期行为；可在固件中提高分辨率 |
| 忘记管理密码 | 见 [03-config-and-logo.md](03-config-and-logo.md) 的“恢复出厂设置”；无任何后门密码 |
