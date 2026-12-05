**简体中文** · [English](README.md)

# Vibe Key 字体

Noto Sans SC Regular，来自 Google Fonts 官方 CSS API 的定制子集。目录保留源 TTF、CSS 下载地址与字形清单。授权为 SIL OFL 1.1，见 OFL.txt。使用 lv_font_conv 1.5.3 生成 16px、4bpp、无压缩字体，字符范围为 ASCII 0x20-0x7E 与 vibe-key-glyphs.txt；编译 vibe_key_font_16.c。设备界面字形覆盖由 tools/check_vibe_font.py 检查，真实显示仍需实机验收。


2026-10-29：增加24px标题，更新16px与24px子集，各501字形。`tools/check_vibe_font.py` 对两个界面源码文件及可打印ASCII检查两份实际cmap。转换器为 lv_font_conv 1.5.3、4bpp、无压缩；保留 Google Fonts 授权TTF和字符清单。

## Vibe Key 0.4.0 更新（2026-10-29）

当前 Noto Sans SC 子集在16px和24px字号各含533个字形，已检查当前设备界面全部文本及ASCII覆盖；沿用目录内字体许可。

2026-10-29 / 0.4.3：两套字库补充蓝牙发现引导所需汉字，当前各539字形；保留字体来源、OFL许可与实际cmap覆盖检查。
