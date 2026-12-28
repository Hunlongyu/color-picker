<p align="center">
  <img width="96" src="docs/logo.png" alt="Color Picker Logo">
</p>

<h1 align="center">Color Picker 取色器</h1>

<p align="center">
  轻量、纯粹的 Windows 桌面取色工具。<br>
  <b>~460 KB 单文件 · 免安装即用 · 毫秒级启动</b>
</p>

<p align="center">
  <a href="https://github.com/Hunlongyu/color-picker/releases/latest"><img alt="GitHub Release" src="https://img.shields.io/github/v/release/Hunlongyu/color-picker?include_prereleases&style=flat-square&logo=github"></a>
  <a href="https://github.com/Hunlongyu/color-picker/releases"><img alt="GitHub Downloads" src="https://img.shields.io/github/downloads/Hunlongyu/color-picker/total?style=flat-square&color=087F70"></a>
  <a href="https://github.com/Hunlongyu/color-picker/releases/latest/download/color-picker-x64.exe"><img alt="Binary Size" src="https://img.shields.io/badge/size-~460%20KB%20(Single%20EXE)-2ea44f?style=flat-square"></a>
  <img alt="Platform" src="https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0078D4?style=flat-square&logo=windows">
  <a href="LICENSE"><img alt="License" src="https://img.shields.io/github/license/Hunlongyu/color-picker?style=flat-square"></a>
</p>

<p align="center">
  <a href="README.md">English</a> · <b>简体中文</b>
</p>

<p align="center">
  <img src="docs/panel-preview.svg" alt="Color Picker 主界面">
</p>

<details>
<summary>📸 <b>更多界面截图</b>（紧凑面板、色值预览与设置页）</summary>
<br>
<table align="center">
  <tr>
    <th>紧凑面板与色值预览</th>
    <th>设置页</th>
  </tr>
  <tr>
    <td align="center">
      <img src="docs/panel-empty.png" alt="没有历史记录时的紧凑面板"><br><br>
      <img src="docs/panel-formats.png" alt="下拉预览同一颜色的五种格式">
    </td>
    <td align="center"><img src="docs/settings.png" width="320" alt="设置页"></td>
  </tr>
</table>
</details>

## ✨ 功能特性

- **一键精准取色** — 按下 `F2` 定格屏幕并呼出放大镜，单击即可将目标像素颜色复制到剪贴板。
- **多种颜色格式** — 点击主面板的只读色值可预览并切换 `HEX`、`HSL`、`RGB`、`CMYK`、`HWB`。面板按当前格式的最长色值确定宽度。点击复制图标或按 `Ctrl+C` 复制当前色值。
- **历史色板记录** — 按当前格式的面板宽度保留一行最近的颜色，重复取色会移到最左侧。色板已满或切换到较窄的格式时，最旧的颜色会从历史记录中删除，切回宽格式也不会恢复。
- **全局热键与托盘常驻** — 常驻系统托盘且不占用任务栏空间，隐藏主面板后依然可以随时快捷键取色。
- **浅色 / 深色主题** — 默认跟随系统的明暗主题与语言设置（简体中文 / English），也支持手动切换。
- **~460 KB 单文件免安装** — 纯 C 原生构建，无任何外部运行时依赖。仅单个 `.exe` 文件，体积不到 500 KB，内存占用极低，双击即用。

## 📦 下载使用

- **[下载最新便携版 color-picker-x64.exe（~460 KB 单文件免安装）](https://github.com/Hunlongyu/color-picker/releases/latest/download/color-picker-x64.exe)**
- 或前往 **[GitHub Releases](https://github.com/Hunlongyu/color-picker/releases)** 查看所有版本

> **提示：** 在 Windows 10 / 11 (x64) 下，将 `color-picker-x64.exe` 放到当前用户可写的目录，双击即可运行。设置和历史颜色保存在同目录的 `color-picker.ini` 中。

## 后台取色与开机启动

- 主面板失焦或隐藏到托盘后，按 `F2` 仍可取色。要更换快捷键，在设置中输入组合键（如 `Ctrl+Shift+F9`）并按回车。如果启动时快捷键被占用，程序会在占用解除后自动恢复。
- 右键单击托盘图标，勾选「开机启动」即可在当前用户登录 Windows 时静默启动。此选项默认关闭，取消勾选即可停用。移动或重命名程序前，先关闭此选项，再从新位置重新开启。

## 静默更新

- 默认开启「自动检查更新」和「静默更新」。程序每 24 小时检查一次 GitHub 稳定版，后台下载并校验新版。检查时间保存在便携配置中。
- 校验通过后，主面板左上角的设置齿轮右侧会出现更新图标，托盘也会显示提示。点击提示可查看更新说明并选择「重启安装」。也可以继续取色，正常退出时程序会安装新版并清理旧文件，下次打开即为新版。隐藏到托盘不会安装，退出时未完成的下载会取消。
- 可在设置或托盘菜单中关闭「静默更新」，改为手动下载和重启安装。关闭「自动检查更新」会暂停静默更新，保留原选择。仍可随时手动检查更新。

## ⌨️ 快捷操作

| 操作 | 说明 |
| :--- | :--- |
| `F2`（可自定义）/ 点击滴管 | 开启屏幕放大镜取色 |
| `↑` `↓` `←` `→` 方向键 | 取色时逐像素微调准星位置 |
| `C` | 取色时循环切换颜色格式（`HEX` → `HSL` → `RGB` → `CMYK` → `HWB`） |
| `左键单击` / `Enter` | 确认取色并复制到剪贴板 |
| `右键单击` / `Esc` | 取消本次取色 |
| **历史色块操作** | **单击**查看颜色值 · **双击**复制颜色值 · **右键**删除该颜色 |

## 📄 开源协议

基于 [MIT License](LICENSE) 开源发布。
