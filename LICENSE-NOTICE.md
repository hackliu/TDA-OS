# 第三方组件与许可证声明

TDA-OS 项目源代码采用 MIT License（见 `LICENSE`）。TDA-OS 镜像还包含以下
第三方软件/数据；再分发本镜像时请一并保留本声明及相应许可证文本。

## Linux 内核

- 组件：`vmlinuz-7.0.0-44-generic`（Ubuntu 内核包）
- 许可证：GNU General Public License v2.0（GPL-2.0）
- 说明：内核以二进制形式打包进 ISO。按 GPL 要求，对应源码可从 Ubuntu 官方
  软件源或 `https://kernel.ubuntu.com/` 获取；分发者应随附源码获取方式。
  完整许可证文本：`third_party/GPL-2.0.txt`。

## GRUB 2

- 组件：GRUB 2.14（`grub-mkimage` 生成的 BIOS core 与 x86_64-efi 镜像）
- 许可证：GNU General Public License v3.0（GPL-3.0）
- 说明：GRUB 源码见 `https://www.gnu.org/software/grub/`。
  完整许可证文本：`third_party/GPL-3.0.txt`。

## FreeType

- 组件：FreeType 字体渲染库（静态链接）
- 许可证：FreeType License（FTL）或 GPL-2.0，二选一
- 说明：本项目按 FTL 使用。版权声明见 FreeType 源码包。

## libpng / zlib / brotli

- libpng：libpng License（zlib 风格）
- zlib：zlib License
- brotli：MIT License
- 说明：均以静态库形式链接进 `tda-ui`。

## Noto Sans CJK

- 组件：`assets/TdaSans.otf`（Noto Sans CJK SC 的子集/衍生字体）
- 许可证：SIL Open Font License 1.1（OFL-1.1）
- 版权：Copyright 2014-2021 Adobe (http://www.adobe.com/),
  with Reserved Font Name 'Source'.
- 完整许可证文本：`third_party/NotoSansCJK-LICENSE.txt`
- 说明：字体以 OFL 允许的方式嵌入/子集化；不得单独销售字体。

## stb_image

- 组件：`third_party/stb_image.h`
- 许可证：Public Domain（或 MIT License，由使用者选择）
- 作者：Sean Barrett 及贡献者
- 来源：`https://github.com/nothings/stb`

## 拼音数据

- 组件：`third_party/pinyin.txt`（构建时生成 `assets/pinyin.bin`）
- 来源：mozillazg/pinyin-data v0.16.1，`https://github.com/mozillazg/pinyin-data`
- 许可证：MIT License
- 说明：仅使用读音数据，不含该项目的代码。

## 汉字频度数据

- 组件：`third_party/char_frequency.txt`（用于拼音候选排序）
- 来源：Unicode Unihan 数据库 `kFrequency` 字段
- 许可证：Unicode License Agreement（Unicode, Inc.）
- 说明：Unicode 数据的使用需遵守 Unicode 许可证条款。

## 其他

- 本项目自行编写的 `src/`、`scripts/`、`deploy/`、`docs/` 代码与文档，
  版权归项目所有者；交付时请按单位内部规定标注。
- 若将本镜像用于对外分发，请自行复核上述组件的许可证义务（尤其是 GPL 源码
  提供义务与字体 OFL 保留名称要求）。
