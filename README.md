# Omaflash

![Omaflash](docs/screenshot.png)

Download a Linux distribution and write it to a USB drive, the Omarchy way.
Like Fedora Media Writer, but for every distribution, and following your
Omarchy theme and language live.

- **18 distributions, 35 editions**: Omarchy, Fedora (Workstation, KDE, spins, Atomic),
  Arch, Ubuntu (+ LTS, Server), Kubuntu, Xubuntu, Debian, Linux Mint, Pop!_OS,
  CachyOS, EndeavourOS, openSUSE Tumbleweed, NixOS, Kali, Rocky, AlmaLinux,
  Alpine and Void. The latest release is looked up live from each project's
  own release feed or mirror, with its published checksum.
- **Verified**: downloads are hashed as they arrive (SHA-256 or SHA-512) and
  only kept if they match; interrupted downloads resume.
- **Safe writing**: only USB or removable drives are offered, never a drive
  holding `/`, `/boot`, `/home` or swap. Writing goes through UDisks2 and
  polkit (no root helper), asks before erasing, and reads the drive back to
  check it.
- **Local images** too (`.iso`, `.img`, `.raw`, and `.xz` compressed).
- **Restore drive** turns a stick back into one empty exFAT (or FAT32) partition.
- **Appearance**: follows the Omarchy theme (light or dark) live, or force
  dark or light.

## Keyboard

| Key | Action |
|---|---|
| `/` | Search distributions |
| `↑ ↓ ← →` | Move between distributions, or between editions |
| `Return` | Open the selected distribution |
| `Space` | Main action: open, write, or finish |
| `Esc` | Back |
| `D` | Choose the next USB drive |
| `R` | Restore the drive to an empty one |
| `Ctrl+O` | Open an image file |
| `Ctrl+R` | Look for new releases again |
| `A` | Switch appearance: Omarchy, dark, light |
| `?` | Show or hide the shortcuts |
| `Q` | Quit (asks first while working) |

## Command line

```sh
omaflash list [--json]                    # the catalog
omaflash resolve <id> [edition] [--json]  # latest image, URL, checksum, size
omaflash verify <file> <checksum>         # SHA-256 or SHA-512
omaflash [open] [image]                   # the window
```

Writing to a drive is only done from the window, which asks before erasing.

## Build

Needs `cmake qt6-base qt6-declarative qt6-svg qt6-wayland xz udisks2`
(all part of Omarchy).

```sh
bin/build      # build into build/
bin/test       # build and run the tests offscreen
cmake --install build --prefix ~/.local   # add it to the app launcher
```

Images are saved in `~/Downloads/omaflash/`. The distribution list lives in
`src/catalog.json`; each edition names a resolver (`fedora`, `arch`, `json`,
`listing`, `direct`) that finds its latest release.

## License

MIT
