# 04 BIOS / UEFI 验证指南

本镜像为混合启动 ISO：同一文件既可从 Legacy BIOS/CSM 启动，也可从 UEFI 启动；
可写入 U 盘、刻录光盘或挂载为虚拟光驱。以下步骤覆盖四种组合：
BIOS + 光盘、UEFI + 光盘、BIOS + U 盘、UEFI + U 盘。

## 1. 校验镜像

```bash
sha256sum -c dist/tda-os-1.1.2-x86_64.iso.sha256
```

应输出 `OK`。同时记录校验值用于交付验收。

## 2. 检查介质结构

```bash
# GPT 应包含 EFI System Partition（类型 EF00）和（可选）TDA-DATA
sudo sgdisk -p /dev/sdX
```

正常输出示例（写入 U 盘并创建持久化分区后）：

```
Number  Start (sector)  End (sector)  Size       Code  Name
   1             64            147   42.0 KiB    0700  Gap0
   2            148          32915   16.0 MiB    EF00  EFI boot partition
   3          32916          85259   25.6 MiB    0700  Gap1
   4          85260         347403   128.0 MiB   0700  TDA-DATA
```

- `EF00 EFI boot partition` 是 UEFI 启动分区（FAT16，内含
  `\EFI\BOOT\BOOTX64.EFI`）；
- 前三个分区属于 ISO 9660/Rock Ridge 文件系统布局，不要删除或修改；
- `TDA-DATA` 是持久化分区（deploy-usb.sh 创建，大小可调）。

光盘介质无需检查分区，ISO 内含 El Torito BIOS 与 EFI 两套引导记录。

## 3. Legacy BIOS 验证

### 3.1 物理机

1. 进入固件设置，开启 `CSM` / `Legacy Boot`，关闭 `Secure Boot`；
2. 启动顺序选择 USB HDD 或 CD/DVD；
3. 保存重启。

预期：

- 短暂黑屏后出现全屏警示页（约 3–8 秒）；
- 中文“本机已禁用”和英文 “This device is disabled” 均清晰显示；
- 设备信息为默认示例值（或已配置值）；
- 若使用 deploy-usb.sh 制作的 U 盘，底部**没有**“持久化存储未就绪”提示。

### 3.2 QEMU（SeaBIOS）

```bash
qemu-system-x86_64 -m 1024 \
  -cdrom dist/tda-os-1.1.2-x86_64.iso -boot d
```

U 盘模式：

```bash
qemu-system-x86_64 -m 1024 \
  -drive if=none,id=stick,format=raw,file=/dev/sdX \
  -device qemu-xhci -device usb-storage,drive=stick,bootindex=1
```

（测试时可用 `deploy-usb.sh` 写好的 U 盘，或用 `dd` 生成的镜像文件替代
`/dev/sdX`。）

## 4. UEFI 验证

### 4.1 物理机

1. 固件中关闭 `Secure Boot`（镜像未签名，见下文）；
2. 启动模式选择 `UEFI`（非 Legacy/CSM）；
3. 从 `UEFI: <U盘>` 或 `UEFI: <光驱>` 启动。

预期：与 BIOS 模式相同的警示页；`/sys/class/graphics/fb0` 由 `simpledrm` 提供，
系统会自动解除固件的屏幕消隐（必要时写 `fb0/blank=0` 与 `FBIOBLANK`），
不会出现“系统已启动但黑屏”。

### 4.2 QEMU（OVMF）

```bash
cp /usr/share/OVMF/OVMF_VARS_4M.fd /tmp/vars.fd
qemu-system-x86_64 -m 1024 \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
  -drive if=pflash,format=raw,file=/tmp/vars.fd \
  -cdrom dist/tda-os-1.1.2-x86_64.iso -boot order=d
```

U 盘模式（GPT + ESP）：

```bash
qemu-system-x86_64 -m 1024 \
  -drive if=pflash,format=raw,readonly=on,file=/usr/share/OVMF/OVMF_CODE_4M.fd \
  -drive if=pflash,format=raw,file=/tmp/vars.fd \
  -drive if=none,id=stick,format=raw,file=/dev/sdX \
  -device qemu-xhci -device usb-storage,drive=stick,bootindex=1
```

若使用系统自带的 QEMU 且缺少 OVMF 路径，可安装 `ovmf` 包，或使用
`/usr/share/OVMF/OVMF_CODE.fd` 与对应 VARS 文件。

### 4.3 Secure Boot 负向验证（可选）

使用 OVMF 的 Secure Boot 固件（`OVMF_CODE_4M.secboot.fd`）启动时，由于 GRUB
与内核未签名，预期**无法启动到警示页**，固件返回启动菜单或报安全违规。
这属于预期行为，处理方式见 [01-deployment.md](01-deployment.md) 第 4.3 节。

## 5. 持久化验证（U 盘）

1. 用 `deploy/deploy-usb.sh` 制作 U 盘（或手工创建 `TDA-DATA` 分区）；
2. 启动进入警示页，确认底部无红色持久化警告；
3. 按 `F2`（默认）输入 `cesi@1234`；
4. 修改“部门”为可识别文本（例如 `QA-LAB-01`）；
5. `Ctrl+S` → `Enter` 确认保存，右上角显示“已保存”；
6. “关于 → 重启设备” → 确认；
7. 重启后警示页应显示修改后的部门；
8. 在电脑上挂载 TDA-DATA 分区，检查 `/tda/config.ini` 已更新；
9. 安全设置中修改密码，重启后用新密码登录成功、旧密码失败；
10. 显示与LOGO 中隐藏“设备序列号”，返回警示页确认该行消失；
11. 将一张 PNG 放入 `/tda/logo/`，通过 LOGO 选择器应用，确认警示页立即更新。

## 5.1 安装到硬盘验证（新增）

1. 在目标机插入 ISO/U 盘，另接一块硬盘或 SSD（≥ 512 MiB；可使用
   SATA/SAS/SCSI/NVMe/USB/eMMC/virtio/VMware PVSCSI）；
2. 从 ISO/U 盘启动，登录管理界面 → 关于 → 安装到硬盘；
3. 安装程序应列出可安装磁盘，显示设备名、型号、容量、接口类型、分区表类型
   和现有分区；正在运行的 ISO/U 盘本身不得列出；`R` 可刷新磁盘列表；
4. 选择目标磁盘，确认页需输入 `YES` 才能继续；
5. 等待安装完成（界面显示步骤与日志路径），按 Enter 重启；
6. **拔掉 ISO/U 盘**，仅保留目标硬盘；
7. BIOS 模式启动：进入警示页，底部无持久化警告；
8. UEFI 模式启动：同样进入警示页；
9. 登录管理界面修改“部门”，保存后重启，修改仍然存在；
10. 直接断电再上电，配置不丢失；

## 5.2 快捷键、Caps Lock 与关机验证（v1.1.2）

1. 警示页右下角应显示 `关机 F8 / 重启 F6` 和 `TDA-OS`，且不遮挡标题、
   设备字段和备注；
2. 按 `F8`：出现关机确认框，显示操作类型、30 秒倒计时、`Enter/Y` 确认与
   `Esc/N` 取消；按 `Esc` 返回警示页，不关机；再次按 `F8` 后等待 30 秒，
   应自动取消；
3. 按 `F6`：出现重启确认框，按 `Enter` 后系统重启并回到警示页；
4. 登录 → 安全设置，确认三个快捷键显示为 `F2 / F8 / F6`；修改关机快捷键
   为 `F9`，返回警示页应立即显示 `关机 F9 / 重启 F6`；按 `R` 恢复默认；
   重启后配置保持；
5. 登录页打开 Caps Lock：字母输入应为大写，密码框下方显示黄色 Caps Lock
   提示；用大写 `CESI@1234` 登录应失败，关闭 Caps Lock 后 `cesi@1234` 成功；
6. 按 `Shift` 可在 Caps Lock 开启时输入小写、关闭时输入大写；
7. 物理键盘 Caps Lock 指示灯应与状态同步；拔插 USB 键盘后指示灯继承当前状态；
8. 设备信息编辑中按 `Ctrl+Space` 开启中文输入法，Caps Lock 开启时输入大写
   字母应直接插入 ASCII，不影响小写拼音和候选词选择；
9. 显示与LOGO 选择 `GB.png`，返回警示页：只显示 GB LOGO、声明和右下角
   `关机 F8 / 重启 F6` 提示，`TDA-OS` 系统名称与其他文字均隐藏；此时按 `F8`
   仍能弹出关机确认框，按 `Esc` 取消后页面仍只显示 GB 内容；
10. 关于 → 关机：出现二次确认；取消后不执行；确认后应先保存配置再安全关机。
    若固件不支持 ACPI 关机，界面应提示失败原因并写入 `/tda/admin.log`。

真实键盘 LED 和 USB 热插拔需要在物理机上补做，QEMU 无法呈现键盘指示灯。
11. 在维护系统上执行 `sgdisk -p /dev/sdX`，应看到：
    - p1 `EF02 BIOS boot`
    - p2 `EF00 TDA-EFI`
    - p3 `0700 TDA-DATA`

完整步骤、重装/升级/数据清除策略见 [06-install-to-disk.md](06-install-to-disk.md)。
安装日志位于 `/run/tda/install.log`（无持久化时）或 `/data/tda/install.log`，
并在安装完成时复制到目标 `TDA-DATA:/tda/install.log`。

## 5.2 LOGO / GB 声明 / 佐证信息验证

1. 默认启动：警示页显示内置 `Logo.png`，并显示完整内容（标题、设备字段、
   底部提示）；登录页显示内置 `Login.png`；
2. 登录后进入“显示与LOGO”，打开警示 LOGO 选择器：确认列出 `Logo.png`、
   `GB.png`、`Login.png` 三项，当前项标有 `● 当前 / Active`，右侧有预览；
3. 选择内置 `GB.png`，返回警示页：只显示 GB LOGO、
   `该送检样机通过 GB 46864-2025《数据安全技术 电子产品信息清除技术要求》检测。`
   以及右下角 `关机 F8 / 重启 F6` 提示；确认**不显示**“本机已禁用 /
   This device is disabled”、部门、责任人、固定资产编号、设备型号、序列号、
   设备密级、备注、底部提示、系统名称 `TDA-OS` 或其他文字；
   按 `F2` 仍能进入密码登录页，按 `F8`/`F6` 仍弹出二次确认；
4. 选择 `Login.png`：警示页 LOGO 变为 `Login.png`，并恢复完整警示内容；
5. 重启或断电重启：三种选择均保持；切换后返回警示页立即生效；
6. 再次登录，确认登录页始终为 `Login.png`，不受警示页选择影响；
7. 选择回 `Logo.png`：GB 声明消失，完整警示内容恢复；
8. 回退验证：在 `TDA-DATA` 写入无法解码的 `/tda/logo.png`，或将
   `logo_builtin` 改为未知值，确认回到 `Logo.png` 完整警示模式；
9. 图片质量：在深色/浅色背景下查看三张 LOGO（1024×768、1280×800、
   1920×1080），确认无白色斑点、白边、杂色或压缩噪点，透明边缘干净，
   文字与图形清晰，比例不变；
10. 进入“关于”，确认“佐证信息 / Evidence”显示 `刘大硕 BI1IHA`，
    标注“只读 / Read-only”，中英文标签完整、无截断。

## 6. 验收记录表

| 编号 | 测试项 | 预期 | 结果 |
| --- | --- | --- | --- |
| 1 | BIOS + 光盘启动 | 出现警示页 | ☐ |
| 2 | UEFI + 光盘启动 | 出现警示页 | ☐ |
| 3 | BIOS + U 盘启动 | 出现警示页 | ☐ |
| 4 | UEFI + U 盘启动 | 出现警示页 | ☐ |
| 5 | 中英文标题与字段渲染 | 无乱码、无缺字、无重叠 | ☐ |
| 6 | 常见分辨率（1024×768 及以上） | 等比缩放、内容完整 | ☐ |
| 7 | 默认快捷键 F2 + 默认密码 | 进入管理界面 | ☐ |
| 8 | 修改设备信息并保存 | 提示已保存 | ☐ |
| 9 | 重启后信息保持 | 显示修改值 | ☐ |
| 10 | 修改密码后登录 | 新密码成功、旧密码失败 | ☐ |
| 11 | 隐藏/显示字段 | 警示页立即变化 | ☐ |
| 12 | 替换 LOGO | 警示页立即变化，重启后保持 | ☐ |
| 13 | 修改快捷键 | 新快捷键生效、旧快捷键无效 | ☐ |
| 14 | 自动锁定 | 到时返回警示页 | ☐ |
| 15 | 错误密码/锁定 | 达到次数后锁定 | ☐ |
| 16 | 断电恢复 | 已保存配置不损坏 | ☐ |
| 17 | 操作日志 | 记录登录/保存/修改 | ☐ |
| 18 | 无持久化介质 | 显示红色提示，修改仅在内存 | ☐ |
| 19 | Secure Boot 开启 | 拒绝启动（预期），文档说明处置 | ☐ |
| 20 | 镜像 SHA-256 | 与 `.sha256` 一致 | ☐ |
| 21 | 安装程序列出可安装磁盘并确认 | 显示设备/型号/容量/接口/分区，输入 YES 才能开始 | ☐ |
| 22 | 安装目标磁盘分区 | p1 EF02、p2 EF00 `TDA-EFI`、p3 `TDA-DATA` | ☐ |
| 23 | 安装后移除 ISO/U 盘，BIOS 从硬盘启动 | 进入警示页，无持久化警告 | ☐ |
| 24 | 安装后移除 ISO/U 盘，UEFI 从硬盘启动 | 进入警示页，无持久化警告 | ☐ |
| 25 | 硬盘安装后修改配置并重启 | 修改持久保存在硬盘 `TDA-DATA` | ☐ |
| 26 | 安装后断电重启 | 已保存配置不丢失 | ☐ |
| 27 | 默认警示 LOGO | 显示内置 `Logo.png` 和完整警示内容，比例正确不拉伸 | ☐ |
| 28 | 选择内置 `GB.png` | 仅显示 GB LOGO、GB 46864-2025 声明和右下角快捷键提示；其他警示/设备信息、系统名称均不显示；F2/F8/F6 仍可用 | ☐ |
| 29 | 选择 `Login.png` | 警示页 LOGO 为 `Login.png` 并恢复完整警示内容 | ☐ |
| 30 | 登录页 LOGO | 始终显示 `Login.png`，不随警示选择变化 | ☐ |
| 31 | LOGO 持久化/即时刷新/回退 | 切换立即生效，重启保持；图片损坏或配置异常回退 `Logo.png` 完整模式 | ☐ |
| 32 | LOGO 图片质量 | 深/浅背景下无白斑、白边、杂色；1024×768/1280×800/1920×1080 清晰不变形 | ☐ |
| 33 | 安装器接口覆盖 | 枚举 SATA/SAS/SCSI/NVMe/USB/virtio/PVSCSI 目标 | ☐ |
| 34 | 安装器磁盘信息与刷新 | 显示型号、容量、接口、分区；R 刷新有效 | ☐ |
| 35 | 安装日志与失败提示 | 生成安装日志，失败显示具体原因 | ☐ |
| 36 | 关于页佐证信息 | 只读显示 `刘大硕 BI1IHA`，无截断 | ☐ |
| 37 | Rufus DD 写入后 BIOS/Legacy 启动 | 出现警示页 | ☐ |
| 38 | Rufus DD 写入后 UEFI 启动 | 出现警示页 | ☐ |

## 7. 本次构建验证记录

在 QEMU 10.2.1 + SeaBIOS / OVMF（OVMF_CODE_4M）环境下，使用 1920×1080 显示，
已验证：

- BIOS 光盘启动、UEFI 光盘启动；
- BIOS U 盘启动（qemu-xhci + usb-storage）、UEFI U 盘启动（GPT ESP）；
- Rufus DD 等价布局：将 ISO 写入 1 GiB 原始镜像偏移 0 后，BIOS 与 UEFI
  均可从该镜像启动进入警示页；ISO 不含 `efi*.img`、`/EFI/BOOT/*.efi` 或
  `i386-pc` 等 Rufus ISO 模式标记，Rufus 将按 DD 模式原样写入；
- 警示页中英文渲染、管理登录、默认密码、中文拼音输入；
- 修改设备信息并保存到 `TDA-DATA` FAT32 分区；
- 重启后配置保持（部门字段回读为修改值）；
- 修改管理密码后新密码登录成功（哈希写入 `config.ini`）；
- 显示字段隐藏/恢复、LOGO 选择与即时应用；
- 快捷键从 F2 改为 F3 后 F3 生效、F2 无效；
- 自动锁定倒计时到点返回警示页；
- 无持久化介质时警示页显示持久化不可用提示；
- 管理界面“安装到硬盘”启动安装程序，列出 4 GiB 内置磁盘，输入 YES 后完成
  GPT/BIOS 引导/EFI 分区/数据分区写入；
- 安装后移除 ISO，同一磁盘在 BIOS 与 UEFI 下分别启动进入警示页；
- 硬盘安装后修改“部门”并重启，修改值持久保留（`/dev/sda3` 上的 TDA-DATA）；
- 在 BIOS 与 UEFI 两种固件模式下分别运行安装程序，均可完成安装；
- 安装程序可识别 NVMe 磁盘（QEMU NVMe 控制器），并成功安装到 NVMe；
  安装后的 NVMe 系统在 UEFI 下启动进入警示页，持久化正常；
- 警示页默认显示 `Logo.png` 和完整警示内容；管理界面切换内置 `GB.png` 后仅显示
  GB LOGO、GB 46864-2025 声明与右下角快捷键提示，标题、设备字段、底部提示和
  系统名称均消失，但 F2/F8/F6 仍有效；切换 `Login.png` 后使用该图并恢复完整
  警示内容；登录页固定显示 `Login.png`；三种选择在 TDA-DATA 重启后保持；
- v1.1.2 复验：GB 声明模式在 BIOS/UEFI 光盘与 DD 等价 1 GiB U 盘镜像下截图
  逐像素一致；`F8`/`F6` 均弹出 30 秒确认框，`Esc` 取消后返回 GB 页面且不执行；
  `F2` 正常进入登录页；
- 警示页 LOGO 选择器列出三个内置项，显示 `● 当前 / Active` 与实时预览，
  切换后立即生效；损坏的自定义图片和非法 `logo_builtin` 均回退到
  `Logo.png` 完整模式；
- LOGO 图片已重新导出为透明背景 2048 像素长边（Logo 1724×2048、
  GB 1997×2048、Login 2048×1689），深/浅背景下无白边或白色斑点；
  在 1920×1080 和 1280×1023 下比例正确、内容完整；
- 关于页只读佐证信息 `刘大硕 BI1IHA` 显示完整；
- 安装程序在同一 QEMU 中同时枚举 NVMe、SATA、VMware PVSCSI、LSI SCSI、
  USB、virtio 六类磁盘，并显示型号、容量、接口与分区信息；
- 安装到 QEMU 的 VMware PVSCSI 控制器虚拟磁盘后，移除 ISO 可从该盘以 BIOS 启动；
  安装到 SATA 后可在 UEFI 下从硬盘启动；配置持久化正常；
- 从写入 ISO 的 USB 启动时，安装器仅列出另一块 SATA 磁盘，启动 U 盘本身
  不会被列为目标；`R` 刷新后列表保持正确；
- 安装日志在安装完成后出现于目标 `TDA-DATA:/tda/install.log`，记录
  磁盘信息、五个步骤和完成状态；
- 最终交付版以 `DEV=0` 构建（无串口调试输出/探测代码），BIOS 光盘启动、
  安装程序入口与取消返回均正常；交付 ISO 校验以 `dist/*.iso.sha256` 为准。
