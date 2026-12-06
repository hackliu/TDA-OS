# 05 安全设计与技术说明

## 1. 启动链

```
固件 (BIOS/CSM 或 UEFI)
  └─ GRUB 2.14（混合 ISO：BIOS El Torito / UEFI BOOTX64.EFI）
      └─ Linux 内核 vmlinuz（initramfs 内建根文件系统）
          └─ /init（静态 C 程序，PID 1）
              └─ /app/tda-ui（静态 C 程序，帧缓冲 UI）
```

- GRUB 配置内嵌，`timeout=0`、菜单隐藏，正常启动无交互界面；
- 内核命令行（交付版）：
  `quiet loglevel=0 consoleblank=0 panic=10 oops=panic vt.global_cursor_default=0`
- initramfs 中只有：`/init`、`/app/tda-ui`、`/app/tda-install`、字体、拼音表、
  三个内置 LOGO（`Logo.png`、`GB.png`、`Login.png`）、安装负载（内核、GRUB、
  EFI 引导文件）与启动所需内核模块；
  **没有 shell、busybox、coreutils、文件管理器或设置程序**；
- 无 systemd、无登录管理器、无网络配置、无包管理器。

## 2. PID 1（/init）的安全行为

`src/init.c` 负责：

1. 挂载 `proc`、`sysfs`、`devtmpfs`、`tmpfs`（`/tmp`、`/run`、`/dev/shm`，
   均带 `nosuid,nodev,noexec`）；
2. 通过 `finit_module` 加载 USB 键盘/存储、AHCI、NLS 等模块；
3. 通过 sysctl 收紧控制台：
   - `kernel.printk = 1 1 1 1`（抑制内核日志上屏）
   - `kernel.sysrq = 0`（禁用 SysRq）
   - `kernel.panic_on_oops = 1`
4. 将虚拟终端切到 `KD_GRAPHICS` 并 `VT_LOCKSWITCH`，阻止切换到其他 VT；
5. 关闭 fbcon 光标闪烁；
6. 以子进程运行 `/app/tda-ui`：
   - UI 正常退出或崩溃 → 1 秒后自动重新拉起；
   - UI 以退出码 42 退出（管理界面选择重启）→ `sync()` 后
     `reboot(RB_AUTOBOOT)`；
   - 任何情况下都不会落入 shell。

## 2.1 硬盘安装程序

- 仅管理员登录后可进入（关于 → 安装到硬盘），UI 以退出码 43 通知 PID 1；
- PID 1 启动 `/app/tda-install`，安装程序独占键盘与帧缓冲；
- 目标磁盘列表包含 SATA/SAS/SCSI/NVMe/USB/eMMC/virtio/PVSCSI 等接口，
  但不包含已挂载磁盘、当前运行系统盘和当前启动 ISO/U 盘（通过 ISO 卷标
  `TDAOS` 识别），避免覆盖正在使用的介质；
- 列表显示设备名、型号、容量、接口、分区表与分区信息，`R` 可重新扫描；
- 写入前必须人工选择磁盘并输入 `YES` 确认；
- 写入 GPT（含备份表）、MBR 引导代码、BIOS boot 分区、EFI 分区与
  `TDA-DATA` 数据分区；安装负载完整性在擦除前预检；
- 安装日志记录启动、扫描、选择、每一步写入、失败原因和完成状态；无持久化
  介质时写入 `/run/tda/install.log`，完成后复制到目标
  `TDA-DATA:/tda/install.log`；
- 安装程序不修改 UEFI NVRAM 启动变量，依赖固件扫描 ESP 或由管理员在
  固件启动菜单中选择硬盘；
- 安装完成后按 Enter 重启，PID 1 以退出码 42 执行同步与重启。

## 3. 图形与输入

- 直接打开 `/dev/fb0`，`FBIOGET_VSCREENINFO/FSCREENINFO` 获取分辨率、位深、
  RGB 偏移；支持 16/24/32 bpp；
- 后备双缓冲绘制后整帧写回，`msync(MS_SYNC)` 保证 deferred-I/O 帧缓冲可见；
- 打开帧缓冲后执行 `FBIOBLANK(FB_BLANK_UNBLANK)` 并写
  `/sys/class/graphics/fb0/blank = 0`，解决 UEFI `simpledrm` 初始消隐问题；
- 设计空间 1920×1080，按窗口等比缩放并留黑边，所有坐标/字号按比例换算；
- 键盘通过 evdev 读取（`/dev/input/event*`），使用 `EVIOCGRAB` 独占键盘，
  防止输入泄漏到其他终端；支持键盘热插拔重扫；按设备路径去重，避免重复事件；
- 无鼠标/触摸支持（警示页无需交互）。

字体为 Noto Sans CJK SC 子集（SIL OFL 1.1），FreeType 渲染，带字形缓存；
中英文、标点、常用汉字均可显示。

## 4. 密码与认证

- 默认密码：`cesi@1234`（仅用于首次部署，登录后提示修改）；
- 存储：`PBKDF2-HMAC-SHA256`，120000 次迭代，16 字节随机盐，32 字节派生密钥；
- 盐在首次构建（`scripts/gen_defaults.py`）和每次修改密码时重新随机生成；
- 比较使用常量时间比较，避免时序侧信道；
- `config.ini` 中只有 `pw_salt`、`pw_hash`、`pw_iter`，**没有明文密码**；
- 修改密码要求：当前密码正确、8–64 位可见 ASCII、至少两类字符、两次一致、
  不同于旧密码；
- 登录失败计数达到上限后锁定（默认 5 次 / 60 秒），锁定状态仅在内存中，
  重启后清除；失败与锁定均写入日志。

> FAT32 不提供文件权限保护，能物理接触介质的人可以读取盐和哈希。PBKDF2
> 迭代提高了离线爆破成本，但不能替代物理安全措施。

## 5. 配置与数据完整性

- 配置文件写入流程：
  `open(tmp) → write → fsync → rename → fsync(dir) → sync() → 回读校验`；
  断电或强制关机不会留下半写入的 `config.ini`；回读不一致视为保存失败；
- 启动时若 `config.ini` 解析失败，重命名为 `config.ini.bad`，恢复默认配置并
  记录日志；
- 日志追加写入，超过 512 KB 轮转，避免占满小分区；
- 校验规则在保存前执行：必填字段、长度上限（普通字段 64 字符、备注 512 字符）、
  三种显示模式的文字长度、自定义布局元素数量和 1920×1080 边界；
- 模式单独损坏时只回退该模式的默认文字/LOGO/布局，不影响其他模式；
- 所有管理操作（登录、失败、锁定、保存、密码修改、模式切换、LOGO、文字、
  布局、导入导出、USB 导入、显示设置、重启）写入 `/data/tda/admin.log`；
- 从 USB 导入 LOGO 时：
  - 仅在密码保护的管理界面内操作；
  - USB 以 `MS_RDONLY | MS_NOSUID | MS_NODEV | MS_NOEXEC | MS_NOATIME`
    挂载，并通过 `statvfs` 确认 `ST_RDONLY`，不向 U 盘写入；
  - 目录和文件逐级使用 `openat(..., O_NOFOLLOW)`，拒绝符号链接、特殊文件、
    `..` 和绝对路径，避免路径遍历和逃逸；
  - 只接受普通文件，校验扩展名与文件签名一致，限制 10 MB、4096×4096 和
    1600 万像素，防止损坏文件和解压炸弹；
  - 图像统一重新编码为标准 PNG，不接受 USB 上的原始文件直接作为运行资源；
  - 采用临时文件、fsync、回读解码校验和原子替换；旧自定义 LOGO 备份为
    `mode-<模式>.bak`，失败时回滚；
  - 配置只保存本机 `/tda/mode-<模式>.png` 文件名，不保存 USB 路径或临时挂载点；
  - 解码使用 stb_image 与 libpng，构建时应随发行版更新安全补丁；
  - 热插拔通过内核 `NETLINK_KOBJECT_UEVENT` 套接字和 sysfs 轮询实现，
    只读接收 `add/remove` 事件，不打开网络接口、不发送报文；镜像不包含
    udev；`config/99-tda-usb.rules` 仅供标准 Linux 主机联调；
  - 启动和导入时记录 USB 控制器、设备、存储驱动与文件系统诊断到
    `/data/tda/admin.log`，便于区分控制器、端口、虚拟化和文件系统问题。

## 6. 运行环境与资源

- 交付版 `DEV=0`：不输出串口日志、不包含探测代码；`DEV=1` 仅用于开发调试，
  会向 `ttyS0` 输出内核与界面日志，**不得用于交付**；
- 静态链接（glibc、FreeType、libpng、zlib、brotli），不依赖外部库；
- 只加载启动、安装枚举和 USB LOGO 导入所需的模块：
  `usbcore usb_common xhci_hcd xhci_pci ehci_hcd ehci_pci ohci_hcd ohci_pci
  uhci_hcd usbhid hid hid_generic usb-storage uas scsi_mod sd_mod
  vfat fat msdos exfat ntfs3 ntfs
  nls_utf8 nls_iso8859_1 nls_cp437 nls_ascii nls_base ahci ata_piix`、
  `nvme nvme-core vmd mmc_block sdhci sdhci_pci`、`virtio_blk virtio_scsi
  virtio_pci`、`vmw_pvscsi mptspi mptsas mpt3sas megaraid_sas hpsa aacraid
  sym53c8xx isci pm80xx mvsas`；
- 不加载网络驱动，镜像中无网络工具；
- 内存占用主要为帧缓冲后备缓冲（1920×1080×4 ≈ 8 MB）与字体/图片缓存。

## 7. 威胁模型与边界

本系统的目标是**展示与威慑**，并让普通使用者无法从警示页进入操作系统功能，
而不是抵御拥有物理访问权的专业攻击者。

| 威胁 | 现状 | 建议 |
| --- | --- | --- |
| 普通用户尝试退出到桌面/终端 | 无 shell、无 VT 切换、UI 崩溃自动重启 | 满足 |
| 安装程序误擦除启动盘 | 排除已挂载/运行盘，并按 ISO 卷标排除启动 U 盘；仍需输入 YES | 满足 |
| 用户按快捷键尝试进入系统 | 仅有密码保护的管理界面 | 修改默认密码，使用强密码 |
| 用户按 `F8`/`F6` 关机或重启 | 30 秒倒计时二次确认，取消/超时不执行；确认后先保存配置 | 与物理电源键能力相当，不构成额外数据风险 |
| 物理接触者修改 U 盘上的配置 | FAT32 无权限保护，配置可被读取/替换 | 机箱锁、BIOS 密码、受控介质 |
| 恶意图片/解压炸弹/符号链接 | 只读挂载、`O_NOFOLLOW`、签名与大小/像素校验、重新编码 PNG | 及时更新 stb_image/libpng；不接受不可信 U 盘 |
| 物理接触者用其他启动介质启动 | 固件层面无法阻止 | 设置 BIOS 启动密码/顺序、禁用外部启动、Secure Boot + 自签名 |
| 物理接触者读取设备信息 | 信息本就公开展示 | 备注中不要填写敏感信息 |
| 离线爆破密码哈希 | PBKDF2 120000 次，盐随机 | 使用长且复杂的密码 |
| 供应链/镜像替换 | ISO 无签名 | 校验 SHA-256；需要时对 ISO/内核/GRUB 签名 |

### 7.1 Secure Boot 与签名

当前 GRUB EFI 与内核未签名，Secure Boot 开启时无法启动。若必须开启：

1. 生成/使用单位自有代码签名密钥（PK/KEK/db 或 MOK）；
2. 对 `BOOTX64.EFI`（GRUB）和 `vmlinuz` 签名（`sbsign`）；
3. 将公钥登记到固件，或通过 shim + MOK 机制；
4. 重新构建 EFI 分区镜像并更新 ISO。

签名流程依赖单位 PKI，未包含在本交付物中。

## 8. 可维护性与升级

- 重新构建：`make clean && make iso DEV=0`；替换 `dist/` 下 ISO 即可；
- 升级不会影响 `TDA-DATA` 分区中的配置、日志和 LOGO；
- 设备信息批量部署：复制 `config.ini` 与 `logo.png` 到各 U 盘的
  `TDA-DATA:/tda/` 目录（见文档 03）；
- 构建可复现性：内核版本、GRUB 模块目录、字体与拼音数据均随项目固定；
  `scripts/gen_defaults.py` 每次构建生成新的随机盐（同一 ISO 内固定）。

## 9. 许可与合规

- Linux 内核：GPL-2.0（Ubuntu 内核包，源码可从 Ubuntu 获取）；
- GRUB：GPL-3.0；
- FreeType：FreeType License / GPL-2.0 双许可；
- libpng、zlib、brotli：各自开源许可证；
- Noto Sans CJK：SIL Open Font License 1.1；
- stb_image：Public Domain / MIT；
- 拼音数据：mozillazg/pinyin-data（MIT）；汉字频度来自 Unicode Unihan
  （Unicode License）。

详见项目根目录 `LICENSE-NOTICE.md`。再分发镜像时请保留相应许可证与版权声明。
