<p align="center">
  <img width="96" src="docs/logo.png" alt="Color Picker Logo">
</p>

<h1 align="center">Color Picker</h1>

<p align="center">
  A lightweight, native screen color picker for Windows.<br>
  <b>~460 KB Single EXE · No Installation · Instant Startup</b>
</p>

<p align="center">
  <a href="https://github.com/Hunlongyu/color-picker/releases/latest"><img alt="GitHub Release" src="https://img.shields.io/github/v/release/Hunlongyu/color-picker?include_prereleases&style=flat-square&logo=github"></a>
  <a href="https://github.com/Hunlongyu/color-picker/releases"><img alt="GitHub Downloads" src="https://img.shields.io/github/downloads/Hunlongyu/color-picker/total?style=flat-square&color=087F70"></a>
  <a href="https://github.com/Hunlongyu/color-picker/releases/latest/download/color-picker-x64.exe"><img alt="Binary Size" src="https://img.shields.io/badge/size-~460%20KB%20(Single%20EXE)-2ea44f?style=flat-square"></a>
  <img alt="Platform" src="https://img.shields.io/badge/platform-Windows%2010%2F11%20x64-0078D4?style=flat-square&logo=windows">
  <a href="LICENSE"><img alt="License" src="https://img.shields.io/github/license/Hunlongyu/color-picker?style=flat-square"></a>
</p>

<p align="center">
  <b>English</b> · <a href="README.zh-CN.md">简体中文</a>
</p>

<p align="center">
  <img src="docs/panel-preview.svg" alt="Color Picker Main Interface">
</p>

<details>
<summary>📸 <b>More Screenshots</b> (Compact Panel, Color Formats & Settings)</summary>
<br>
<table align="center">
  <tr>
    <th>Compact Panel &amp; Color Formats</th>
    <th>Settings</th>
  </tr>
  <tr>
    <td align="center">
      <img src="docs/panel-empty.png" alt="Compact panel with no history"><br><br>
      <img src="docs/panel-formats.png" alt="Previewing a color in all five formats">
    </td>
    <td align="center"><img src="docs/settings-en.png" width="320" alt="Settings in dark mode"></td>
  </tr>
</table>
</details>

## ✨ Features

- **Instant Pixel Picking** — Press `F2` to freeze the screen, inspect pixels with the magnifier, and copy any color in a single click.
- **Multiple Color Formats** — Click the read-only color value to preview and switch between `HEX`, `HSL`, `RGB`, `CMYK`, and `HWB`. The panel fits the longest value in the selected format. Click the copy icon or press `Ctrl+C` to copy the displayed value.
- **Color History** — The panel keeps as many recent colors as fit in one row. Picking a color again moves it to the left. When the row fills up or you switch to a narrower format, the oldest colors are removed. Switching back to a wider format won’t restore them.
- **Global Hotkey & Tray Mode** — Runs quietly in the system tray without occupying the taskbar. Pick colors anytime, even with the panel hidden.
- **Adaptive Appearance** — Supports Light and Dark modes as well as English and Simplified Chinese, following your system preferences by default.
- **Tiny Single-File EXE (~460 KB)** — Built in pure C with zero runtime dependencies. One standalone `.exe`, no installer, minimal memory footprint, and ready to run anywhere.

## 📦 Download

- **[Download color-picker-x64.exe (~460 KB, Single-File Portable)](https://github.com/Hunlongyu/color-picker/releases/latest/download/color-picker-x64.exe)**
- Or browse all versions on **[GitHub Releases](https://github.com/Hunlongyu/color-picker/releases)**

> **Note** — On Windows 10 or 11 (x64), put `color-picker-x64.exe` in a writable folder and double-click it. Settings and color history are saved beside it in `color-picker.ini`.

## Background picking and startup

- Press `F2` even when another app has focus or the panel is hidden. To change the shortcut, type a combination such as `Ctrl+Shift+F9` in Settings and press Enter. If another app owns the shortcut at launch, Color Picker retries until it becomes available.
- Right-click the tray icon and select **Run at startup** to start in the tray when you sign in to Windows. This option is off by default and applies only to your account. Before moving or renaming the EXE, turn it off, then enable it again from the new location.

## Silent updates

- Automatic checks and silent updates are on by default. Color Picker checks GitHub for stable releases every 24 hours and downloads and verifies updates in the background. The portable INI stores the last check time.
- After verification, an update icon appears just to the right of the Settings gear in the top-left corner. The tray icon also shows a badge. Open the update to read the release notes and choose **Restart and install**, or keep working. Quitting installs the new version, removes the old EXE and leaves the app closed until you launch it again. Hiding the panel keeps the update pending. Quitting during a download cancels it.
- Turn off **Silent updates** in Settings or the tray menu to download and restart manually. Disabling automatic checks pauses silent updates and preserves your preference. You can still check manually.

## ⌨️ Controls

| Action | Description |
| :--- | :--- |
| `F2` *(customizable)* / Eyedropper | Open the screen magnifier to pick a color |
| `↑` `↓` `←` `→` | Fine-tune cursor position pixel by pixel |
| `C` | Cycle color format (`HEX` → `HSL` → `RGB` → `CMYK` → `HWB`) |
| `Left Click` / `Enter` | Copy color to clipboard and save to history |
| `Right Click` / `Esc` | Cancel color picking |
| **History Swatch** | **Click** to view · **Double-click** to copy · **Right-click** to delete |

## 📄 License

Released under the [MIT License](LICENSE).
