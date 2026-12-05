# 贡献指南 / Contributing

感谢关注 TDA-OS。项目面向离线、受控的 x86_64 终端，修改请优先保证：

1. **不引入 shell / 网络 / 桌面依赖**：运行时仍应是 PID 1 + 静态 UI 的最小镜像。
2. **不降低默认安全性**：不得加入后门密码、明文凭据、远程管理或默认开放接口。
3. **不破坏 BIOS/UEFI 双启动**：涉及安装器、GRUB、分区或 initramfs 的改动必须
   在两种固件模式下回归。
4. **不提交构建产物**：`build/`、`dist/`、`tools/root/`、`job*.md` 和根目录的
   重复 LOGO 由 `.gitignore` 排除。

## 开发流程

```bash
# 1. 安装依赖（Ubuntu 22.04/24.04 示例）
sudo apt install build-essential pkg-config libfreetype6-dev libpng-dev \
  zlib1g-dev libbrotli-dev python3 python3-pil grub-pc-bin grub-efi-amd64-bin \
  xorriso mtools dosfstools gdisk cpio gzip zstd kmod linux-image-$(uname -r)

# 2. 构建
make -s clean
make -s app install init modules DEV=1
make iso DEV=0

# 3. 在 QEMU 中回归 BIOS 与 UEFI 启动
#    参考 docs/04-bios-uefi-verification.md
```

## 提交规范

- 提交信息使用英文或中文均可，建议采用 `type: summary` 形式，例如
  `fix: keep GB declaration mode free of footer text`；
- 一个 PR 只做一件事；UI、安装器、文档变更尽量分开；
- 涉及界面变化时附 1920×1080 截图；
- 涉及安装器/分区/GRUB 变化时附 BIOS 和 UEFI 的 QEMU 启动结果；
- 不要提交真实单位信息、真实资产编号、密码哈希、私钥或个人信息。

## 许可

提交的代码默认按 MIT License 授权。第三方组件保持其原许可证；新增第三方代码前
请先确认许可证兼容性并更新 `LICENSE-NOTICE.md`。

## 问题反馈

- 功能缺陷：GitHub Issues 的 Bug 模板；
- 安全漏洞：请使用 GitHub Security Advisories，不要公开提交细节
  （见 [SECURITY.md](SECURITY.md)）；
- 功能建议：GitHub Issues 的 Feature 模板。
