# 06 安装到硬盘（脱离启动介质运行）

TDA-OS 的 ISO 内置安装程序，可将系统完整安装到目标计算机的硬盘、SSD
或虚拟磁盘。安装完成后可移除 ISO/U 盘，直接从硬盘启动，警示页、管理界面和
持久化配置均与光盘/U 盘运行一致。

安装程序位于镜像 initramfs 中，入口在**管理界面 → 关于 → 安装到硬盘**。
安装目标选择和“清除磁盘”确认均在安装程序的独立界面完成。

安装程序内置 SATA/AHCI、SAS/SCSI（mptspi、mptsas、mpt3sas、sym53c8xx、
isci、pm80xx、mvsas）、NVMe、USB（usb-storage/uas）、eMMC、
virtio-blk/scsi、VMware PVSCSI、MegaRAID、HP Smart Array 等驱动/内核模块，
因此 VMware 的 LSI Logic Parallel、LSI Logic SAS、PVSCSI 以及 SATA/NVMe
虚拟磁盘均可枚举。

## 1. 目标磁盘要求

| 项目 | 要求 |
| --- | --- |
| 类型 | SATA / SAS / SCSI / NVMe / USB / eMMC / virtio / VMware PVSCSI / LSI Logic / MegaRAID 等 |
| 容量 | 最低 512 MiB（建议 ≥ 8 GiB；数据分区最多 2 GiB） |
| 模式 | SATA 控制器建议 AHCI；RAID/IRST 模式下可能看不到磁盘 |
| 状态 | 未被挂载、可写；不能是当前正在运行的系统盘或启动 ISO/U 盘（自动排除） |
| 扇区 | 逻辑扇区 512 字节（512e 硬盘正常；4Kn 原生 4K 盘不会列出） |
| 固件 | Legacy BIOS/CSM 或 UEFI 均可；Secure Boot 必须关闭 |

启动介质本身（写入 ISO 的 U 盘）通过 ISO 9660 卷标 `TDAOS` 自动识别并
排除；当前运行系统所在的 `/data` 分区所属磁盘同样排除。其他 USB 移动硬盘
或 U 盘可以作为安装目标，但速度较慢，且必须在确认页输入 `YES`。

> 安装会清除所选磁盘上的**所有**分区、操作系统和数据。若目标盘上还有需要
> 保留的数据，请先备份。

## 2. 安装产生的分区结构（GPT）

| 分区 | 大小 | 类型 | 内容 / 作用 |
| --- | --- | --- | --- |
| p1 | 1 MiB | BIOS boot（EF02） | GRUB `core.img`（BIOS 引导） |
| p2 | 128 MiB | EFI System（EF00，FAT32，卷标 `TDA-EFI`） | `EFI/BOOT/BOOTX64.EFI`、`/boot/vmlinuz`、`/boot/initrd.img`、`/boot/grub/grub.cfg`、GRUB 字体 |
| p3 | 最多 2 GiB | Basic Data（FAT32，卷标 `TDA-DATA`） | 设备信息、密码哈希、操作日志、LOGO（`/tda/`） |

- 磁盘剩余空间保持未分配，不用于存放系统数据；
- p3 的 `TDA-DATA` 分区与 U 盘部署使用的数据分区格式完全一致；
- 分区表为 GPT，主/备份 GPT 头均写入，磁盘末尾保留备份分区表。

## 3. BIOS / UEFI 引导兼容性

安装程序一次性写入两种引导方式，同一块硬盘可在 BIOS 和 UEFI 下启动：

- **Legacy BIOS / CSM**
  - MBR 扇区写入 GRUB `boot.img`，并打补丁指向 p1 的 `core.img`；
  - `core.img` 写入 BIOS boot 分区（p1），其块列表（blocklist）修正为
    从 p1 起始扇区读取剩余部分；
  - GRUB 从 `(hd0,gpt2)/boot/grub` 加载配置，读取 ESP 上的内核与 initramfs。
- **UEFI**
  - p2 为 FAT32 EFI System Partition，含 `\EFI\BOOT\BOOTX64.EFI`；
  - 固件通过标准可移动介质回退路径或自动生成的启动项加载 GRUB；
  - GRUB 读取 ESP 中的 `/boot/grub/grub.cfg`、内核与 initramfs。

> 部分 UEFI 固件不会自动把新硬盘加入启动顺序。安装完成后如未直接启动，
> 请在开机时进入固件启动菜单（通常 F12/F11/Esc），选择该硬盘；也可在
> 固件设置中把 `UEFI OS` / `TDA-OS` 启动项调到首位。
> Secure Boot 开启时镜像无法启动，请先关闭。

## 4. 安装步骤

1. 将 ISO 写入 U 盘或刻录光盘，插入目标计算机并从该介质启动；
2. 在警示页按管理快捷键（默认 `F2`），输入管理密码（默认 `cesi@1234`）；
3. `Tab` 切换到“关于”页；
4. `↓` 选择“安装到硬盘 / Install to disk”，按 `Enter`；
5. 安装程序列出可安装磁盘，每行显示设备名、型号、容量、接口类型、分区表
   类型和现有分区；`R` 刷新磁盘列表；
   - `↑`/`↓` 选择目标磁盘，`Enter` 进入确认；
   - 确认页显示接口、容量、现有分区和将创建的分区；输入 `YES` 后按 `Enter`；
   - `Esc` 可取消并返回；
6. 安装程序依次写入 GPT/引导记录、EFI 分区、数据分区，并复制内核、
   initramfs 和 GRUB 文件，界面显示步骤进度和安装日志路径；
7. 显示“安装完成”后，按 `Enter` 重启；安装日志同时写入
   `TDA-DATA:/tda/install.log`；
8. **移除 ISO/U 盘启动介质**；
9. 从目标硬盘启动（BIOS 或 UEFI 均可），应直接进入警示页；
10. 首次从硬盘启动会自动在 `TDA-DATA` 分区创建默认配置；此后的管理修改
    均持久化保存在硬盘上。

## 5. 安装后验证（必须纳入验收）

在目标机上执行：

1. 移除 ISO/U 盘，仅保留目标硬盘；
2. BIOS 模式启动：应进入警示页，左上角**无**“持久化存储未就绪”提示；
3. UEFI 模式启动：同上；
4. 按管理快捷键登录，修改“部门”为可识别值，`Ctrl+S` 保存；
5. 通过“关于 → 重启设备”重启，再次进入警示页，确认修改仍在；
6. 修改管理密码，重启后新密码可登录、旧密码失败；
7. 断电重启（直接断电再上电），确认已保存配置不丢失；
8. `sgdisk -p /dev/sdX`（在维护系统上）应看到 p1 EF02、p2 EF00、p3 0700
   `TDA-DATA`。

## 6. 重装、升级与数据清除策略

### 6.1 重装

- 重新从 ISO/U 盘启动，按相同步骤对同一硬盘执行安装；
- 安装会重新创建 GPT 和全部分区，**原 `TDA-DATA` 中的设备信息、密码、
  日志和 LOGO 会全部丢失**；
- 重装前如需保留配置：在电脑上挂载原 `TDA-DATA` 分区，备份
  `/tda/config.ini`、`/tda/custom-layout.ini`、`/tda/logo/`、`/tda/mode-*`，安装完成并首次启动后
  再复制回新数据分区。

### 6.2 升级（保留数据）

- 升级系统文件（内核、initramfs、GUI、GRUB）时，建议通过替换 ISO 后**在
  维护环境**中更新 ESP 内容，而不重新分区；
- 也可重新安装到另一块磁盘，确认新系统正常后再迁移数据；
- `TDA-DATA` 分区独立于系统分区，只要不重新分区/格式化，升级不会影响
  设备信息与密码。

### 6.3 数据清除

- 安装程序对目标磁盘重新分区并格式化 p2/p3，旧分区表与文件系统索引被覆盖；
- 这**不是**安全擦除：磁盘上未被覆盖的旧数据块可能仍可通过取证工具恢复；
- 对涉密设备，交付/报废前应使用硬盘厂商工具执行 ATA Secure Erase、NVMe
  Format/Sanitize，或按单位规定进行消磁/物理销毁；
- 仅清除 TDA 数据：在电脑上删除 `TDA-DATA` 分区中的 `/tda/` 目录即可
  （下次启动恢复默认配置与默认密码）。

## 7. 故障处理

| 现象 | 处理 |
| --- | --- |
| 安装程序未列出 VMware 磁盘 | 确认虚拟磁盘控制器为 LSI Logic Parallel、LSI Logic SAS、PVSCSI、SATA 或 NVMe；LSI Logic SAS/PVSCSI 已内置 mptspi/mptsas/mpt3sas/vmw_pvscsi；检查是否使用了不受支持的准虚拟控制器 |
| 安装程序未列出其他磁盘 | 确认接口为 SATA/SAS/SCSI/NVMe/USB/eMMC/virtio；检查 BIOS 中 SATA 模式是否为 AHCI；确认磁盘未被挂载或未处于 RAID/IRST 模式；按 `R` 刷新 |
| 启动 U 盘未列出 | 按设计排除启动介质本身；请选择另一块磁盘，或先将 ISO 复制到其他介质再从硬盘安装 |
| 提示“安装负载不完整” | 安装程序必须从 ISO/U 盘启动；已安装到硬盘的系统不携带完整安装负载，请用 ISO 重新安装 |
| 安装失败、EFI 分区写入错误 | 查看安装日志 `/run/tda/install.log` 或 `/data/tda/install.log`；检查磁盘是否只读/有坏道；重新运行安装或更换磁盘 |
| 安装完成但 BIOS 无法启动硬盘 | 确认启动顺序选择该硬盘；确认未用分区工具改动过 MBR/GPT；可重新安装 |
| 安装完成但 UEFI 无法启动 | 关闭 Secure Boot；在固件启动菜单选择该硬盘；确认 p2 为 EF00 且含 `EFI/BOOT/BOOTX64.EFI`；若固件缺少 PVSCSI/RAID 的 UEFI 驱动，改用 SATA/NVMe 控制器或加载厂商 UEFI 驱动 |
| 从硬盘启动后提示持久化不可用 | 检查 p3 卷标是否为 `TDA-DATA`；不要删除或重新格式化 p3 |
| 忘记密码 | 删除 p3 中 `/tda/config.ini` 后重启（恢复默认密码与默认信息） |
