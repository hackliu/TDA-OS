# 08 USB 识别与故障排查

从 v1.3.1 起，系统对 USB 2.0（EHCI/OHCI/UHCI）和 USB 3.0/3.1/3.2
（xHCI）主机控制器、USB 大容量存储（usb-storage/UAS）以及 FAT12/16/32、
exFAT、NTFS 文件系统做了完整的内核模块收集和运行期诊断。管理界面“从 USB
导入 LOGO”在未识别到设备时会显示主机控制器、USB 设备、存储驱动和文件系统
四层诊断结果，不再只显示“未检测到设备”。

> TDA-OS 是静态 init 设备，不包含 shell、udev、网络和包管理器。本文中的
> `dmesg`、`lsusb` 等命令用于在普通 Linux 主机（或 `DEV=1` 调试构建的串口
> 日志）上做对照排查；在正式镜像中请使用管理界面的诊断信息和
> `TDA-DATA:/tda/admin.log`。

## 1. 内核驱动与配置

### 1.1 实际启用的配置项

v1.3.1 构建使用的主机内核为 `7.0.0-44-generic`，实际配置如下（可用
`grep CONFIG_USB /boot/config-$(uname -r)` 复核）：

| 配置项 | 值 | 作用 |
| --- | --- | --- |
| `CONFIG_USB` | `y` | USB 核心 |
| `CONFIG_USB_COMMON` | `y` | USB 公共库 |
| `CONFIG_USB_ARCH_HAS_HCD` | `y` | 体系结构支持 USB 主机控制器 |
| `CONFIG_USB_XHCI_HCD` | `y` | USB 3.0/3.1/3.2 xHCI 主机控制器 |
| `CONFIG_USB_XHCI_PCI` | `y` | PCI/PCIe 上的 xHCI |
| `CONFIG_USB_EHCI_HCD` | `y` | USB 2.0 EHCI 主机控制器 |
| `CONFIG_USB_EHCI_PCI` | `y` | PCI 上的 EHCI |
| `CONFIG_USB_OHCI_HCD` | `y` | USB 1.1/2.0 OHCI |
| `CONFIG_USB_UHCI_HCD` | `y` | USB 1.1 UHCI |
| `CONFIG_USB_STORAGE` | `m` | U 盘、移动硬盘（usb-storage） |
| `CONFIG_USB_UAS` | `m` | USB Attached SCSI（USB 3.0 硬盘盒） |
| `CONFIG_SCSI` / `CONFIG_SCSI_MOD` | `y` | SCSI 核心 |
| `CONFIG_BLK_DEV_SD` | `y` | SCSI 磁盘 `/dev/sdX` |
| `CONFIG_FAT_FS` / `CONFIG_VFAT_FS` | `y` | FAT12/16/32 |
| `CONFIG_MSDOS_FS` | `m` | FAT 兼容层 |
| `CONFIG_EXFAT_FS` | `m` | exFAT |
| `CONFIG_NTFS3_FS` / `CONFIG_NTFS_FS` | `m` | NTFS（优先 ntfs3） |
| `CONFIG_NLS_UTF8` | `m` | 中文/英文文件名 |
| `CONFIG_NLS_ISO8859_1` / `CONFIG_NLS_CODEPAGE_437` | `m` / `y` | FAT 文件名回退 |
| `CONFIG_DEVTMPFS` / `CONFIG_DEVTMPFS_MOUNT` | `y` | 自动创建 `/dev` 块设备节点 |
| `CONFIG_USB_DEFAULT_AUTHORIZATION_MODE` | `1` | 新 USB 设备默认授权 |

说明：

- 现代内核没有 `CONFIG_USB_SUPPORT`、`CONFIG_HOTPLUG`、`CONFIG_USB_ARCH_HAS_XHCI`
  这几个独立选项：USB 支持由 `CONFIG_USB` 表示，热插拔（uevent）始终启用，
  `CONFIG_USB_ARCH_HAS_HCD` 是体系结构能力开关。构建检查脚本按实际存在的
  选项名验证。
- 主机控制器和 `sd_mod` 在本构建中是内建（`y`）；`usb-storage`、`uas`、
  exFAT、NTFS、NLS 是模块（`m`），会被收集进 initramfs 并由静态 init 在
  启动时按依赖顺序加载。
- 即使主机内核把 xHCI/EHCI/OHCI/UHCI、`usbcore`、`scsi_mod`、`sd_mod` 编译为
  模块，v1.3.1 的 `scripts/gen_modules.sh` 也会显式收集它们和
  `usb-storage` 的依赖链。此前只收集 `usb-storage` 本身，在“控制器为模块”
  的内核上会启动后完全没有 USB 总线。

### 1.2 构建期强制检查

`scripts/build_iso.sh` 在打包 initramfs 前调用
`scripts/check_usb_support.sh`，逐项检查上表中的必需能力：

- 必需：`CONFIG_USB`、`CONFIG_USB_XHCI_HCD`、`CONFIG_USB_STORAGE`、
  `CONFIG_SCSI`、`CONFIG_BLK_DEV_SD`、`CONFIG_VFAT_FS`；
- 建议：EHCI/OHCI/UHCI、UAS、exFAT、NTFS3、NLS_UTF8。

内建（`y`）直接通过；模块（`m`）必须能在 `build/modules/` 中找到对应的
`.ko`。必需项缺失时构建失败并打印缺失项，避免生成“没有 USB”的 ISO。

手工复核：

```sh
KVER=$(uname -r) scripts/check_usb_support.sh build/modules
```

### 1.3 启动与热插拔

- 静态 init 挂载 `devtmpfs` 到 `/dev`，内核创建 `/dev/sdX`、`/dev/sdX1`
  节点；若节点缺失，导入代码会读取
  `/sys/class/block/<name>/uevent` 并用 `mknod` 兜底。
- 系统不运行 udev。管理界面打开导入向导时会监听
  `NETLINK_KOBJECT_UEVENT`（内核 uevent 多播）并每 2 秒轮询 sysfs；
  插入/拔出 U 盘后列表自动更新，不读写任何网络接口。
- `config/99-tda-usb.rules` 是可选文件，仅供运行标准 udev 的 Linux 主机
  联调使用，TDA-OS 自身不需要安装。
- 启动日志会记录一行 USB 清单，例如：
  `tda-init: USB controllers=2 (xhci=1 ehci=1 ...) devices=1 storage=1`。
  `DEV=1` 构建可通过串口查看完整内核日志；正式镜像可在“操作日志”页查看
  导入向导写入的扫描结果。

## 2. 管理界面诊断信息

打开“显示模式 → 本模式 LOGO → U 从 USB 导入”后，若没有可用分区，界面显示：

1. **扫描结果**：未检测到控制器/设备/存储/支持的文件系统；
2. **诊断**：`主机控制器 xHCI N / EHCI N / OHCI N / UHCI N；USB 设备 N；
   USB 存储 N；usb-storage 已绑定/未绑定`；
3. **操作提示**：实体机端口/BIOS 提示和 VMware 仲裁服务/连接设备提示。

对照表：

| 诊断结果 | 含义 | 下一步 |
| --- | --- | --- |
| `主机控制器：未检测到` | 内核没有发现 xHCI/EHCI/OHCI/UHCI | 实体机检查 BIOS 的 XHCI Hand-off、Legacy USB；虚拟机添加 USB 控制器 |
| 控制器 >0，`USB 设备 0` | 控制器正常，但没有任何 USB 设备 | 换端口/线缆；VMware 启动仲裁服务并在“可移除设备”中连接 |
| `USB 设备 >0`，`USB 存储 0` | 设备已枚举，但不是存储类或驱动未绑定 | 确认是 U 盘/移动硬盘；检查 `usb-storage`/`uas` 是否加载 |
| `USB 存储 >0`，无分区 | 块设备已出现但分区尚未扫描或不可读 | 等待 2 秒或按 `R`；重新插拔 |
| `文件系统不受支持：ext4` | 分区存在，但不在支持列表 | 备份后格式化为 FAT32/exFAT/NTFS；BitLocker/LUKS 需先解锁 |
| `挂载失败：设备已移除` | 挂载过程中设备断开 | 重新插入后重试；原 LOGO 不受影响 |
| `挂载失败：文件系统不受内核支持` | 内核缺少对应文件系统模块 | 使用受支持格式或重新构建镜像 |
| `分区未能以只读方式挂载` | 无法保证只读 | 导入被拒绝（安全策略），请检查设备写保护/文件系统状态 |

分区列表显示设备节点、型号与链路速度（USB 2.0 高速 / USB 3.0 5Gbps 等）、
文件系统、容量、卷标和挂载状态；挂载后浏览页显示“只读挂载”。导入日志写入
`TDA-DATA:/tda/admin.log`，包含时间、模式、分区、文件系统、文件名和结果。

## 3. 实体机排查清单

按顺序检查，每步都可回到导入向导按 `R` 刷新：

1. **端口**：优先使用主板后置 I/O 的 USB 端口，避开前面板延长线、无源
   Hub、Type-C 扩展坞和显示器 Hub；USB 2.0 设备可先插 USB 2.0 端口验证，
   USB 3.0 设备换一个 3.x 端口。
2. **供电**：2.5 英寸移动硬盘需要足够电流，使用带电源 Hub 或 Y 型线；
   换一个小容量 U 盘交叉验证。
3. **BIOS/UEFI**：
   - `XHCI Hand-off` → `Enabled`（部分固件在 OS 启动前不交接 xHCI，
     会导致 3.x 端口上的设备不可见）；
   - `Legacy USB Support` → `Enabled`/`Auto`；
   - `Fast Boot`/`Ultra Fast` → 关闭后再试；
   - 确认 USB 端口没有被 BIOS 禁用，`ErP`/深度休眠不影响本次启动。
4. **启动介质**：若 TDA-OS 本身从 U 盘启动，`TDA-DATA` 所在分区会被排除，
   但同一 U 盘的其他分区仍可用；从光盘/内置盘启动时插入独立 U 盘最直接。
5. **文件系统**：仅支持 FAT12/16/32、exFAT、NTFS。Windows 的 BitLocker、
   Linux 的 ext4/XFS/btrfs、macOS 的 APFS、LUKS 加密分区会显示
   “文件系统不受支持”，需要先解密或重新格式化。大于 32 GB 的 FAT32 分区
   建议用 exFAT/NTFS。
6. **对照验证**：在同一台机器上用标准 Linux Live 环境执行 `lsusb` 和
   `dmesg | grep -i usb`，确认硬件层面能看到设备；TDA-OS 正式镜像没有
   shell，可使用 `DEV=1` 调试构建的串口日志对照。
7. **设备本身**：换一台电脑确认 U 盘可读；部分 USB 3.0 旧设备在 3.x 端口
   兼容性差，插到 USB 2.0 端口会由 EHCI/OHCI 以 2.0 模式枚举。

## 4. VMware 排查清单

USB 设备能否进入客户机，取决于宿主机仲裁服务、虚拟机控制器和“连接”动作
三者同时满足。

### 4.1 宿主机 VMware USB Arbitration Service

- **Linux 宿主机**：

  ```sh
  systemctl status vmware-usbarbitrator
  sudo systemctl start vmware-usbarbitrator
  sudo systemctl enable vmware-usbarbitrator
  journalctl -u vmware-usbarbitrator -n 50
  ```

  服务未运行时，虚拟机设置里看不到设备，或设备始终灰色。

- **Windows 宿主机**：`services.msc` → `VMware USB Arbitration Service`
  （服务名 `VMUSBArbService`），启动类型设为“自动”并启动；或以管理员
  身份运行：

  ```bat
  sc query VMUSBArbService
  net start VMUSBArbService
  ```

### 4.2 虚拟机 USB 控制器

1. 关闭虚拟机 → `编辑虚拟机设置` → 确认存在 **USB 控制器**；没有则添加。
2. `USB 兼容性` 优先选择 **USB 3.1**（xHCI）；若设备在 3.x 下异常，临时
   改为 **USB 2.0** 做兼容性排查（设备会以 2.0 模式枚举）。
3. 硬件兼容性版本不宜过低：USB 3.x 需要较新的虚拟硬件，USB 3.1 建议
   Workstation 15.5 或更高版本；过低的硬件版本可能只暴露 USB 1.1，现代
   U 盘将不可见。可通过 `虚拟机 → 升级硬件兼容性` 升级后重试。
4. 修改控制器或硬件版本前先关机；连接/断开设备可在开机后进行。

### 4.3 把设备连接到客户机

VMware 不会自动把所有 USB 设备交给客户机：

1. 启动 TDA-OS 客户机；
2. 菜单 `虚拟机 → 可移除设备 → <你的 U 盘>`；
3. 选择 `连接（断开与主机连接） / Connect (Disconnect from Host)`；
4. 客户机导入向导应在 2 秒内自动出现该分区，或按 `R` 刷新。

设备灰色/无法连接时：

- 宿主机的文件管理器、备份软件或另一个虚拟机正在占用设备 → 先关闭/断开；
- `vmware-usbarbitrator` 未运行或异常 → 按 4.1 启动并查看日志；
- 宿主机的“自动连接新 USB 设备”规则把它分给了别的虚拟机 → 在
  `编辑 → 首选项 → USB` 中检查；
- 极少数设备需要重新插拔后再连接；USB 3.0 设备可先切到 USB 2.0 控制器。

### 4.4 客户机侧确认

TDA-OS 客户机不需要安装 VMware Tools 即可使用 USB 存储。若向导仍无设备：

1. 查看诊断行是否显示 `USB 设备 0`（说明设备没有进入客户机，回到 4.1–4.3）；
2. 显示 `USB 设备 >0` 但 `USB 存储 0` 时，确认连接的是存储设备而不是
   键盘/加密狗；
3. 文件系统必须为 FAT/exFAT/NTFS；
4. 虚拟机内不需要额外安装驱动：`usbcore`、`xhci_hcd`、`usb-storage`、
   `sd_mod` 已由镜像提供。

## 5. 安全与权限

- USB 始终以
  `MS_RDONLY|MS_NOSUID|MS_NODEV|MS_NOEXEC|MS_NOATIME` 只读挂载，并在挂载后
  用 `statvfs` 复核 `ST_RDONLY`；不会向 U 盘写入任何数据。
- 管理进程以 root 运行，读取 0600 的 `/dev/sdX` 节点不存在权限问题；即使
  节点由 `mknod` 兜底创建也保持 0600。
- 浏览只接受 UTF-8 文件名、普通文件和目录；符号链接、特殊文件、路径穿越
  和挂载点逃逸均被拒绝。
- 导入前重新读取文件并逐字节比较，设备拔出或文件变化会中止导入；旧 LOGO
  保留，配置保存失败会回滚。
- 内核 uevent 监听只创建 `AF_NETLINK/NETLINK_KOBJECT_UEVENT` 套接字，
  不打开网络接口、不发送任何报文。

## 6. 验收矩阵

| 场景 | 预期结果 |
| --- | --- |
| QEMU `qemu-xhci` + FAT32 U 盘 | 识别为 USB 3.0，显示型号/速度，完成导入 |
| QEMU EHCI/UHCI + FAT32 U 盘 | 识别为 USB 2.0，完成导入 |
| exFAT 分区 | 显示 exFAT，可浏览和导入 |
| NTFS 分区 | 显示 NTFS，可浏览和导入 |
| 多分区 U 盘 | 逐分区列出，可选任一受支持分区 |
| ext4/BitLocker/LUKS | 明确提示“文件系统不受支持”，不崩溃、不写入 |
| 打开向导后插入 U 盘 | 2 秒内自动出现，无需重开向导 |
| 浏览/确认阶段拔出 U 盘 | 中止导入并提示，原 LOGO 不变 |
| 导入后拔出 U 盘、重启、断电 | 导入的 LOGO 仍显示 |
| VMware 宿主仲裁服务停止 | 诊断提示 USB 设备为 0，并给出服务/连接提示 |
| VMware USB 3.1 控制器 + 已连接 U 盘 | 正常识别并导入 |
| VMware 切到 USB 2.0 控制器 | 设备以 2.0 模式识别 |

物理机和 VMware 的最终验收仍需在真实硬件/虚拟化环境执行；QEMU 覆盖了
xHCI、EHCI/UHCI、三种文件系统和热插拔代码路径。
