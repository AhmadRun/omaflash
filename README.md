<div align="center">

<img src="docs/logo.png" width="96" alt="Omaflash logo">

# Omaflash (VIBE CODING)

**Download any Linux distribution and write it to a USB drive — the Omarchy way.**

[Install](#install) · [Features](#features) · [Screenshots](#screenshots) · [Keyboard](#keyboard) · [Command line](#command-line) · [Build](#build-from-source)

![Qt 6.12](https://img.shields.io/badge/Qt-6.12-41cd52?logo=qt&logoColor=white)
![C++23](https://img.shields.io/badge/C%2B%2B-23-00599c?logo=cplusplus&logoColor=white)
![Linux](https://img.shields.io/badge/Linux-any%20distro-1793d1?logo=linux&logoColor=white)
![License: MIT](https://img.shields.io/badge/license-MIT-yellow)

<br>

<img src="docs/screenshot.png" alt="Omaflash main window" width="820">

</div>

---

Omaflash is a small, keyboard-first desktop app in the spirit of **Fedora Media
Writer**, but for every distribution. Pick a distro, and Omaflash finds its
latest release, downloads it, checks it, and writes a bootable USB stick. It
looks like the rest of [Omarchy](https://omarchy.org) and follows your theme
and language as you change them.

## Install

On any recent Linux distribution, one line:

```sh
curl -fsSL https://raw.githubusercontent.com/AhmadRun/omaflash/main/install.sh | bash
```

It installs the build tools with your package manager, builds Omaflash, and puts
it in your app launcher. Run the same line again to update.

| Tested on (Dec 2026) | Qt | Result |
|---|---|---|
| Omarchy / Arch Linux | 6.12 | ✅ |
| Fedora 45 | 6.11 | ✅ |
| Ubuntu 26.04 LTS | 6.10 | ✅ |
| Debian 13 (trixie) | 6.8 | ✅ |
| openSUSE Tumbleweed | 6.12 | ✅ |
| Alpine Linux | 6.12 | ✅ |
| Void Linux | 6.12 | ✅ |
| Debian 12, Ubuntu 24.04 | 6.4 | ❌ Qt too old (needs 6.5+) |

Also works on their relatives (Manjaro, EndeavourOS, CachyOS, Linux Mint, Pop!_OS,
Rocky, AlmaLinux…) and Solus. Uses `sudo` or `doas`.

To remove it:

```sh
curl -fsSL https://raw.githubusercontent.com/AhmadRun/omaflash/main/install.sh | bash -s -- --uninstall
```

## Features

| | |
|---|---|
| 🐧 **18 distributions, 35 editions** | Omarchy, Fedora (Workstation, KDE, Atomic, spins), Arch, Ubuntu (+ LTS, Server), Kubuntu, Xubuntu, Debian, Linux Mint, Pop!_OS, CachyOS, EndeavourOS, openSUSE Tumbleweed, NixOS, Kali, Rocky, AlmaLinux, Alpine, Void |
| 🔄 **Always the latest release** | Looked up live from each project's own release feed or mirror — no stale links |
| ✅ **Verified downloads** | Hashed while downloading (SHA-256 / SHA-512) and only kept if the checksum matches. Interrupted downloads resume |
| 🛡️ **Safe writing** | Only USB / removable drives are shown — never your system disk. Asks before erasing. Uses UDisks2 + polkit, no `sudo dd` |
| 🔍 **Checked after writing** | Reads the stick back and compares, so a failing drive is caught |
| 💿 **Your own images** | `.iso`, `.img`, `.raw` and `.xz`-compressed images |
| ♻️ **Restore drive** | Turns a stick back into one empty exFAT partition |
| 🎨 **Dark mode & themes** | Follows your Omarchy theme live (light or dark), or force Dark / Light |
| 🌍 **Your language** | Follows Omarchy's language — English, Arabic (right to left), Danish |

## Screenshots

<table>
  <tr>
    <td><img src="docs/detail.png" alt="A distribution with its editions and latest release"></td>
    <td><img src="docs/light.png" alt="Light theme"></td>
  </tr>
  <tr>
    <td align="center"><sub>Pick an edition — the latest release is found live</sub></td>
    <td align="center"><sub>Light themes give a light app</sub></td>
  </tr>
  <tr>
    <td><img src="docs/arabic.png" alt="Arabic, right to left"></td>
    <td><img src="docs/shortcuts.png" alt="Keyboard shortcuts"></td>
  </tr>
  <tr>
    <td align="center"><sub>Arabic, right to left</sub></td>
    <td align="center"><sub>Press <kbd>?</kbd> for every shortcut</sub></td>
  </tr>
</table>

## How it works

1. **Choose** a distribution and edition (or open your own image with <kbd>Ctrl</kbd>+<kbd>O</kbd>).
2. **Plug in** a USB stick — it appears in the sidebar by itself.
3. Press <kbd>Space</kbd>, confirm, and enter your password when asked.
4. Omaflash **downloads → verifies → writes → checks**, then offers to eject.

Images are saved in `~/Downloads/omaflash/` and listed under **Downloaded**, so
writing the same distro again needs no new download.

## Keyboard

| Key | Action |
|---|---|
| <kbd>/</kbd> | Search distributions |
| <kbd>↑</kbd> <kbd>↓</kbd> <kbd>←</kbd> <kbd>→</kbd> | Move between distributions, or between editions |
| <kbd>Return</kbd> | Open the selected distribution |
| <kbd>Space</kbd> | Main action: open, write, or finish |
| <kbd>Esc</kbd> | Back |
| <kbd>D</kbd> | Choose the next USB drive |
| <kbd>R</kbd> | Restore the drive to an empty one |
| <kbd>Ctrl</kbd>+<kbd>O</kbd> | Open an image file |
| <kbd>Ctrl</kbd>+<kbd>R</kbd> | Look for new releases again |
| <kbd>A</kbd> | Switch appearance: Omarchy, dark, light |
| <kbd>?</kbd> | Show or hide the shortcuts |
| <kbd>Q</kbd> | Quit (asks first while working) |

## Command line

```sh
omaflash list [--json]                    # every distribution and edition
omaflash resolve <id> [edition] [--json]  # latest version, URL, checksum, size
omaflash verify <file> <checksum>         # check a file (SHA-256 or SHA-512)
omaflash [open] [image]                   # open the window
```

```console
$ omaflash resolve fedora 0
version  45
url      https://download.fedoraproject.org/pub/fedora/linux/releases/45/Workstation/...
checksum 68338c6bfe4f0d64151f2e47efe9f44a8855ad05b460e56b844fb3fa2c9a3beb
size     2925092864
```

Writing to a drive is only done from the window, which asks before erasing.

## Build from source

Needs `cmake qt6-base qt6-declarative qt6-svg qt6-wayland xz udisks2` (all part of Omarchy).

```sh
git clone https://github.com/AhmadRun/omaflash.git && cd omaflash
bin/build                                   # build into build/
bin/test                                    # run the tests offscreen
cmake --install build --prefix ~/.local     # add it to the app launcher
```

### Add a distribution

Distributions live in [`src/catalog.json`](src/catalog.json). Each edition names a
resolver that finds its latest release: `fedora`, `arch`, `json` (a release API),
`listing` (a mirror folder with `SHA256SUMS` or per-file checksums) or `direct`.
Pull requests welcome!

## Credits

Built with Qt Quick following the conventions of Omarchy's own apps. The portal
file picker is adapted from [Omacut](https://github.com/omacom/omacut) (MIT).
Distribution names belong to their projects; Omaflash draws its own badges
instead of their logos.

<div align="center"><sub>MIT License · Made for Omarchy</sub></div>
