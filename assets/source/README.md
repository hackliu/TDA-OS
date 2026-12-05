# LOGO 源文件与导出规范

本目录保存三张内置 LOGO 的高分辨率源文件。构建只使用上一级目录中的
`Logo.png`、`GB.png`、`Login.png`、`logo.png`。

| 文件 | 说明 |
| --- | --- |
| `Logo.svg` | 默认警示 LOGO 的矢量源（1600×2000，文字已转曲） |
| `Login.svg` | 登录页 / 警示 LOGO 的矢量源（1024×832） |
| `GB-original.png` | GB 46864 徽标的原始栅格源 |
| `GB-master.png` | GB 徽标的 4096 像素清理母版 |
| `Logo-master.png` | 默认警示 LOGO 的 4096 像素母版 |
| `Login-master.png` | 登录 LOGO 的 4096 像素母版 |
| `*-render.png` | 矢量源未加安全边距的 4096 像素渲染中间文件 |

## 统一导出规格

- 色彩：sRGB，8 位 RGBA；
- 背景：透明；
- 长边：2048 像素；
- 安全边距：内容外 4% 透明边距；
- 透明像素：颜色按最近不透明像素扩散（color bleed），避免缩放时出现白边；
- 清理：去除孤立 Alpha 噪点和小面积近白色斑点；
- 页面显示：始终等比缩放，不拉伸；完整警示页最大 280×220 设计像素，
  GB 声明模式最大 520×470，登录页最大 300×180。

当前导出尺寸：

| 文件 | 尺寸 |
| --- | --- |
| `../Logo.png` | 1724×2048 |
| `../GB.png` | 1997×2048 |
| `../Login.png` | 2048×1689 |

## 重新生成

```bash
pip install --target /tmp/logo_tools cairosvg
TDA_LOGO_TOOLS=/tmp/logo_tools python3 -I scripts/gen_logo_assets.py
make clean && make iso DEV=0
```

脚本需要 Pillow、numpy、scipy、fontTools；`cairosvg` 仅用于把 SVG 渲染为 PNG。
不重新生成时，直接替换上一级目录的 PNG 并重新构建即可。
