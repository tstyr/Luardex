<p align="center">
  <img src="docs/assets/luardex-logo.webp" alt="Luardex" width="560">
</p>

<p align="center">
  <strong>Make Windows 11 beautiful without replacing it.</strong><br>
  A light native app that adds a top bar, a dock, a full-screen launcher, live wallpapers and widgets.
</p>

<p align="center">
  <a href="README.md">日本語</a> · <strong>English</strong>
</p>

<p align="center">
  <a href="https://github.com/tstyr/Luardex/releases"><img src="https://img.shields.io/github/v/release/tstyr/Luardex?include_prereleases&label=release" alt="Latest release"></a>
  <a href="https://github.com/tstyr/Luardex/actions/workflows/windows-release.yml"><img src="https://github.com/tstyr/Luardex/actions/workflows/windows-release.yml/badge.svg?branch=main" alt="CI"></a>
  <a href="#requirements"><img src="https://img.shields.io/badge/Windows%2011-x64-0078D4" alt="Windows 11 x64"></a>
  <a href="#contributing"><img src="https://img.shields.io/badge/C%2B%2B20-Win32-00599C" alt="C++20 / Win32"></a>
</p>

<p align="center">
  <a href="#what-it-does">What it does</a> ·
  <a href="#what-makes-it-different">What makes it different</a> ·
  <a href="#measured-footprint">Measured footprint</a> ·
  <a href="#getting-started">Getting started</a> ·
  <a href="#plugins">Plugins</a> ·
  <a href="#status-and-roadmap">Roadmap</a>
</p>

![The Luardex top bar, dock and full-screen launcher](docs/assets/readme/hero.jpg)

> [!NOTE]
> The current release is **v0.1.0-alpha.9**, an unsigned pre-release. Before you use it on your main desktop, [try it with the standard taskbar left in place](#getting-started). **The interface is mostly in Japanese.** Under General in the settings, the display language can be set to English for the setting categories and main controls, the top bar, search, the app list and part of the notifications; many descriptions and status messages stay in Japanese. What changed in this version is in the [changelog](CHANGELOG.md) (Japanese).

[Developer documentation index (Japanese)](docs/README.md) · [Windows 11 hardware validation (Japanese)](docs/testing/実機検証項目.md)

## What makes it different

Some tools that change the look of a desktop replace Explorer or take over window management. Luardex goes the other way: **whatever Windows can do, it leaves to Windows.**

| | What Luardex does | What that means for you |
| --- | --- | --- |
| **Explorer** | Never replaced. Luardex only sits on top | Snap, Alt+Tab, virtual desktops, the notification area and your usual shortcuts keep working. |
| **Drawing** | C++20 and Win32. No Electron, no WebView2 | No browser stays in memory, and there is no runtime to install. The [measurements](#measured-footprint) are published with their conditions. |
| **When something fails** | A separate process keeps watch | If Luardex crashes, the hidden standard taskbar comes back by itself. [A shortcut and a command](#if-something-goes-wrong) bring it back too. |
| **Extensions** | Each plugin runs in its own process | A plugin that hangs or crashes takes down only itself. |
| **Windows settings** | No permanent changes | The standard taskbar returns when you quit. No administrator rights are needed. The one thing that stays is a still wallpaper that you chose yourself. |

## What it does

### Top bar

A capsule that grows and shrinks with its content. It holds the track that is playing, the clock, CPU and memory, the state of Japanese input and the apps of the notification area. Click an item and it opens into a panel on the spot.

![The media, control center and weather panels](docs/assets/readme/panels.jpg)

- **Media** — artwork, seeking, a choice of player, and a waveform that follows the sound
- **Control center** — volume, volume per app, output devices, brightness, connecting to and leaving Wi-Fi, Bluetooth
- **Weather and calendar** — an hourly and a 7-day forecast for a place you choose, and a month calendar
- **Notifications** — a list, if Windows allows access. Their text never goes into the diagnostic log

### Launcher and dock

Your apps appear as large icons over a blurred view of your wallpaper. Turn pages with the wheel, the arrow keys or a drag, and open folders in place. `Ctrl` + `Alt` + `Space` opens search, which covers apps, settings and files. The dock steps aside when a window needs the space and comes back when you do.

![The launcher in light, and an open folder in dark](docs/assets/readme/launcher.jpg)

### Wallpapers and widgets

Pictures and videos live in one library. Videos pause while a full-screen app that Luardex takes for a game is open. Put a clock, a monitor, the weather or a plugin's widget on the desktop.

### Make it yours

Light, dark or following the system, an accent color taken from the wallpaper, the translucency of the material, corner radius, typeface, and which items the top bar shows: all of it is in a settings window with a sidebar.

![Settings in light and dark](docs/assets/readme/settings.jpg)

The rules for spacing, type, color and motion are in the [design notes](docs/design/hig-refresh.md). There are recordings of the [launcher](docs/design/hig-refresh/launcher.mp4) and the [settings](docs/design/hig-refresh/settings.mp4) in motion. Every picture is the product's own drawing; the apps, the track and the weather in it are made-up data.

## Measured footprint

Luardex stays running all day, so its limits were set first and are then measured: for **the app and its recovery guard together**, a private working set of 30 MB or less, 0.1% average CPU or less, and ready for input within one second.

| Idle, default settings | Limit | alpha.8 | **alpha.9** |
| --- | ---: | ---: | ---: |
| Memory | 30 MB | 15.2 MiB | **15.2 MiB** |
| Average CPU | 0.1% | 0.068% | **0.068%** |
| From start to answering input | 1 s | 0.46 s | **0.50 s** |

Medians on Windows Server 2025 (build 26100), Core i7-6700, a 2560×1440 display at 100%. The two versions took turns, five runs each. Idle load is unchanged; start-up takes about 0.04 s longer. **alpha.9 has not been measured on a Windows 11 machine yet.**

Playing a video wallpaper, or keeping the settings or the launcher open, goes above the idle figures. Conditions, method and raw values are in the [release record](docs/release/alpha9.md#性能) (Japanese). Earlier versions: [alpha.8](docs/archive/alpha8/performance.md), [alpha.7](docs/archive/alpha7/performance.md), [alpha.5](docs/archive/alpha5/performance.md), [alpha.4](docs/archive/alpha4/performance.md).

## Getting started

### Requirements

Windows 11 x64. No extra runtime.

### Install

1. Download `Luardex-0.1.0-alpha.9-win-x64.zip` from the [release page](https://github.com/tstyr/Luardex/releases/tag/v0.1.0-alpha.9) and extract it to an empty folder.
2. Open PowerShell in that folder. First try it **with the standard taskbar still visible** and with settings kept apart from the normal ones.

   ```powershell
   .\Luardex.exe --dev-profile --keep-taskbar --settings
   ```

   To stop it:

   ```powershell
   .\Luardex.exe --dev-profile --exit
   ```

3. If you like it, start `Luardex.exe` on its own. It hides the standard taskbar only after the recovery guard is ready.

The files are not signed, so Windows may show a warning when you start them. To check your download, compare this value with the SHA-256 on the release page.

```powershell
(Get-FileHash .\Luardex-0.1.0-alpha.9-win-x64.zip).Hash
```

### Everyday controls

| To do this | Use |
| --- | --- |
| Open search | `Ctrl` + `Alt` + `Space` |
| Bring the widgets forward | `Ctrl` + `Alt` + `W` |
| Open the app list | The leftmost button of the dock |
| Open the settings | Right-click the top bar, 「設定」 |
| Show the standard taskbar | `Ctrl` + `Alt` + `Shift` + `F12` |
| Hide it again | `Ctrl` + `Alt` + `Shift` + `F11` |
| Quit | Right-click the top bar, 「終了」 |

### If something goes wrong

| Situation | Use |
| --- | --- |
| You want the standard taskbar back now | `Ctrl` + `Alt` + `Shift` + `F12` |
| The screen does not respond | `.\Luardex.exe --restore-windows` |
| A setting keeps it from starting | `.\Luardex.exe --safe-mode --settings` |

To remove Luardex, quit it, check that the standard taskbar is back, and delete the folder. Your settings stay in `%LOCALAPPDATA%\DesktopExtension` (the project's former name). [Recovery in detail](docs/recovery.md) · [Known issues](docs/known-issues.md)

## Plugins

You can add your own top bar items, panels, desktop widgets and launcher search results. You declare what to show; Luardex takes care of drawing, light and dark, scaling and screen readers. This is a complete plugin:

```cpp
#include "luardex_plugin.h"

int main() {
    bool greeted = false;
    luardex::Plugin plugin;
    plugin.render = [&](std::wstring_view) {
        luardex::Items items;
        items.icon(L'\uE76E').text(greeted ? L"Nice to meet you" : L"Hello").button(L"greet", L"Greet");
        return items;
    };
    plugin.action = [&](std::wstring_view) { greeted = !greeted; luardex::invalidate(); };
    return luardex::run(plugin);
}
```

- There are 4 templates to start from and 20 working [official samples](samples/plugins/README.md). The samples on main may use features of the app still in development, so for the current release build them from the [alpha.9 source](https://github.com/tstyr/Luardex/tree/v0.1.0-alpha.9/samples/plugins).
- Plugins talk JSON-RPC over standard input and output, so any language that can build an `.exe` will do.
- Copying a plugin into place does not run it. You turn it on after seeing where it appears and what it receives, and you are asked again when its program changes.

Separate processes keep a failure from spreading. They are not a sandbox: a plugin has the same rights as any program you run, so turn on only the ones you trust.

[Writing a plugin](docs/plugin-development.md) · [Sharing it](docs/plugin-development.md#プラグインを配る) (the store lists the official samples but cannot install them directly yet) · [How it works and its limits](docs/plugins.md) · [Protocol](docs/plugin-protocol.md)

## Network and privacy

- Nothing collects or sends usage data.
- If you turn on the weather and choose a place, its name and coordinates are sent to [Open-Meteo](https://open-meteo.com/). The forecast data is CC BY 4.0, and the free API is for non-commercial use.
- The portable version never checks for updates over the network.
- Opening the plugin store in the settings fetches its list from GitHub, and installing from GitHub reads the releases of the repository you name.
- Notification history is stored only if you turn it on, in a form that only the same Windows user can decrypt.
- What you open from the launcher (path, count and time) is stored only in `launcher-usage.txt` in the settings folder. You can clear it in the launcher settings.
- What a plugin sends is up to that plugin.

## Status and roadmap

This is an alpha. Everything described above works, but it has not been tried on enough machines.

| Stage | What it covers |
| --- | --- |
| **alpha.9 (current release)** | A rebuilt notification center; adding, placing, sizing, styling and stacking widgets; an English interface for the main screens; a choice of display for the top bar and dock; layouts for different uses; an action palette; a plugin store, plugins that restart by themselves, and a switch for each kind of information they receive. Recovery and the saving of settings were reviewed too |
| alpha.8 | No new screens, only stability: damaged settings, adding and updating plugins, starting on a busy computer, and closing |
| alpha.7 | The full-screen launcher; rebuilt settings and panels; plugin panels, widgets and search; a review of recovery, saving of settings, and load |
| **Before the beta** | Checks on real Windows 11 machines (several displays at different scales, real notifications and games, sleep, Explorer restarts, signing out) · a public license · signed downloads. The full list is in the [release criteria](docs/release/readiness.md#beta-の条件) (Japanese) |
| **Candidates after that** | English for the remaining screens · releasing the installer and automatic updates · a public plugin list · a true live blur behind the material · a top bar and dock per display |

Development of alpha.9 was also checked mostly on Windows Server 2025. **It has not yet been checked as a whole on a Windows 11 machine.** Measurements of this version are in the [alpha.9 release record](docs/release/alpha9.md), and what has been verified for each candidate is in the [hardware ledger](docs/testing/実機検証項目.md) (both Japanese).

## Contributing

What helps most is **how it runs on your own Windows 11 machine**. Open an [issue](https://github.com/tstyr/Luardex/issues) with your display scale, refresh rate, number of displays, and whatever went wrong. English is welcome. The [Windows 11 checklist](docs/windows11-check.md) (in Japanese) lists what to try, in order.

To build it you need Visual Studio 2022 or Build Tools 2022 (MSVC v143), Windows SDK `10.0.26100.0`, CMake 4.2 or later, and Ninja.

```powershell
git clone https://github.com/tstyr/Luardex.git
Set-Location Luardex
.\Build.ps1
ctest --preset win-x64-release
.\work\ninja\Release\Luardex.exe --dev-profile --keep-taskbar --settings
```

No third-party library is bundled. Luardex uses only the Windows API and SDK.

| Folder | What is in it |
| --- | --- |
| [`src/`](src/) | The app: `app` for screens and input, `services` for settings and data, `recovery` for bringing back the standard taskbar, `plugins` for running plugins. The updater and the installer are here too |
| [`sdk/`](sdk/), [`samples/plugins/`](samples/plugins/) | The plugin SDK, its schemas and templates, and the official samples |
| [`tests/`](tests/) | CTest for Windows. `portable` also runs on Linux; `hardware` helps with checks on real machines |
| [`packaging/`](packaging/), [`registry/`](registry/) | Building and checking the downloads, and the tools for the plugin list |
| [`docs/`](docs/README.md) | Design, procedures and records (Japanese) |

[Development guide](CONTRIBUTING.md) · [Current state](docs/status.md) · [Architecture](docs/architecture.md) · [Roadmap](docs/backlog.md) · [Hardware validation](docs/testing/CODEX_REAL_HARDWARE_VALIDATION.md) · [Rules for AI-assisted work](AGENTS.md) · [Reporting serious failures and vulnerabilities](SECURITY.md)

## License

**No public license has been chosen yet.** Until then the source is open to read, but you are not given permission to redistribute it or to distribute modified versions. The decision is due before the beta. Dependencies and assets are listed in [docs/licenses.md](docs/licenses.md).
