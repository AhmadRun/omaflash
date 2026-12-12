# Omaflash — build plan

A USB image writer for Omarchy, in the spirit of Fedora Media Writer: browse Linux
distributions, download one, verify it, and write it to a USB drive. Built the way
Omarchy's own apps are built (Folio, Omacut, Hype, Plain…), so it looks and behaves
like Folio: one window, keyboard first, the Omarchy theme followed live.

> Working name `omaflash` (binary, package, `.desktop`, icon, Wayland app id).
> Easy to rename before the scaffold step.

---

## 1. Stack (latest versions, checked on this machine 2026-12-12)

| Layer | Choice | Version | Why |
|---|---|---|---|
| Language | C++23 | GCC 16.2 | Same as every Omarchy app |
| UI | Qt Quick / QML, Material style | Qt 6.12.1 | Omarchy app standard; Folio's look |
| Build | CMake + Ninja/Make | CMake 4.5.1 | Omarchy app template |
| Drives | UDisks2 over D-Bus (QtDBus) | udisks2 2.12.0 | Lists USB drives, hot-plug signals, unmount, and `Block.OpenForRestore` gives a writable fd after a polkit prompt: **no root helper, no `sudo dd`** |
| Auth | polkit (Omarchy's agent shows the prompt) | polkit 128 | Built into UDisks2 |
| Network | QtNetwork `QNetworkAccessManager` (HTTP/2, Range resume) | Qt 6.12.1 | No extra dependency |
| Hashing | `QCryptographicHash` SHA-256, streamed during download | Qt 6.12.1 | Verify without a second pass |
| Decompress | liblzma (for `.raw.xz` images, e.g. Fedora ARM/IoT) | xz 5.8.4 | Stream-decompress while writing |
| Signatures (phase 2) | `gpgv` via `QProcess` + bundled distro keyrings | gnupg 2.4.9 | Verify signed `SHA256SUMS` |
| File picker | xdg-desktop-portal `FileChooser` (copy of Omacut's `portalfilepicker`) | — | For "Use a local ISO" |
| Tests | QtTest + ctest, offscreen | Qt 6.12.1 | Omarchy app standard |

Rejected:
- **Electron / Tauri 2** — heavy, doesn't follow Omarchy's Qt look or theme pipeline.
- **GTK4 / libadwaita** (like GNOME Impression) — looks GNOME, not Omarchy.
- **Rust + cxx-qt** — workable, but leaves Omarchy's shared template (Theme, Translator, tests, CI).
- **`pkexec dd` helper** — needs a root helper binary and its own polkit policy; UDisks2's
  `OpenForRestore` already does this safely and is what modern writers use.

## 2. Look and feel (Folio style)

Two-pane window like Folio, sharp or rounded corners from Hyprland's `decoration:rounding`:

```
┌───────────────┬────────────────────────────────────────────────┐
│ ⌕ Search  (/) │  Fedora Workstation                 45  ·  2.3 GB│
│               │  ─────────────────────────────────────────────  │
│ ★ Featured    │  Edition   [Workstation ▾]   Arch [x86_64 ▾]    │
│ ◎ All distros │  Version   45 (latest)       SHA-256 ✓ known    │
│ ↓ Downloaded  │                                                 │
│ ▣ Local ISO…  │  Target drive  [SanDisk Ultra 32 GB  /dev/sdb ▾]│
│               │                                                 │
│ DRIVES        │          [  Download & Write  (Space)  ]         │
│ ▮ SanDisk 32GB│                                                 │
│ ▮ Kingston 8GB│  ① Download ─ ② Verify ─ ③ Write ─ ④ Check     │
└───────────────┴────────────────────────────────────────────────┘
```

- Left: categories (Featured, All distros, Downloaded = cached images, Local ISO) and a
  live **Drives** list (appears/disappears as USB sticks are plugged in).
- Right: distro grid/list → detail page (edition, version, arch, size, checksum) → progress.
- Progress: four steps with speed, ETA, and a Cancel button.
- Destructive confirm dialog in the theme's red: "Everything on *SanDisk Ultra 32 GB* will be erased."

Keyboard:

| Key | Action |
|---|---|
| `/` | Search distros |
| `↑ ↓ Enter` | Move / open |
| `Esc` | Back |
| `Space` | Main action (Download & Write) |
| `D` | Choose target drive |
| `Ctrl+O` | Use a local ISO |
| `Ctrl+R` | Refresh catalog |
| `?` | Show all shortcuts |
| `Q` | Quit (asks first while downloading/writing) |

## 3. Dark mode and themes

- The template `Theme` reads the whole palette from
  `~/.local/state/omarchy/current/theme/colors.toml` (`accent`, `background`,
  `foreground`, `selection`, `red`, …) and the `mode` key, and **watches it**: switching
  the Omarchy theme re-colors the app instantly, no restart.
- `Material.theme: theme.light ? Material.Light : Material.Dark`, so light Omarchy themes
  give a light app and dark themes a dark app.
- Extra setting **Appearance**: `Follow Omarchy` (default) · `Always dark` · `Always light`.
  "Always dark" on a light Omarchy theme uses the app's built-in dark palette with the
  theme's accent, so text never becomes unreadable. Stored with `QSettings` in
  `~/.config/omaflash/omaflash.conf`. Omarchy's own config is never touched.
- Corners follow Hyprland rounding live (template listens for `configreloaded`).
- Language follows Omarchy's language live; ship `en` + `ar` (right-to-left tested).

## 4. Distro catalog ("show me all Linux distros")

No single API lists every distro, so the app uses a **catalog file + resolvers**:

- `catalog.json` is compiled into the binary (works offline) and refreshed from a URL you
  control (e.g. a raw GitHub file in this repo), so new distros need no app release.
- Each entry: id, name, description, homepage, logo, editions, arches, and a **resolver**
  that finds the latest version, URL, size and SHA-256 at runtime:

| Resolver | Source | Distros |
|---|---|---|
| `fedora-releases-json` | `https://fedoraproject.org/releases.json` (has sha256 + size) | Fedora Workstation, KDE, spins, Atomic, Server |
| `arch-releng-json` | `https://archlinux.org/releng/releases/json/` (has sha256) | Arch Linux |
| `sums-directory` | Mirror directory + `SHA256SUMS` + filename regex | Ubuntu (+ flavors), Debian, Linux Mint, Kali, openSUSE, Manjaro, EndeavourOS, CachyOS, Pop!_OS, elementary, Zorin, NixOS, Alpine, Rocky, AlmaLinux, Void, Tails… |
| `static` | Fixed URL + hash in the catalog | Omarchy ISO, anything without a listing |

- First release: ~20–25 distros, each resolver covered by a test with a saved fixture.
- Logos: use plain monochrome glyphs/initials tinted with the theme by default;
  official logos are trademarks, so only add ones whose usage policy allows it.
- Out of scope: Windows ISOs (need special handling, not a straight write).

## 5. Download → verify → write → check

1. **Download** with `QNetworkAccessManager` to `~/Downloads/omaflash/` (cache visible under
   "Downloaded"); resumable with HTTP `Range`; SHA-256 computed while bytes arrive.
2. **Verify** the hash against the resolver's value; mismatch = stop and say so.
   Phase 2: verify the signed `SHA256SUMS` with `gpgv` and bundled keyrings.
3. **Write**:
   - Unmount every filesystem on the drive (`org.freedesktop.UDisks2.Filesystem.Unmount`).
   - `org.freedesktop.UDisks2.Block.OpenForRestore` → polkit prompt → fd
     (`QDBusUnixFileDescriptor`).
   - Worker thread writes 4 MiB blocks (liblzma decompresses `.xz` on the fly), then
     `fdatasync`. Progress/speed reported to QML. A `QEventLoopLocker` keeps the app
     alive until the write finishes even if the window closes.
4. **Check**: `OpenForBackup`, read back the written length, compare SHA-256.
   Then offer **Eject** (`Drive.PowerOff`).
5. **Restore drive** (like Fedora Media Writer): wipe and create one exFAT/FAT32
   partition via `Block.Format`, so the stick is usable again.

Safety rules (non-negotiable):
- Only list drives with `ConnectionBus = usb` or `Removable = true`.
- Never list the drive that holds `/`, `/boot`, `/home`, or swap.
- Warn on drives larger than 256 GB; require the confirm dialog every time.
- Drive unplugged mid-write → stop and report clearly; nothing silent.
- Hot-plug via UDisks2 `ObjectManager` `InterfacesAdded/Removed` signals — no polling.

## 6. Code layout (from the Omarchy app scaffold)

```
CMakeLists.txt  bin/build  bin/test  .github/workflows/test.yml
src/main.cpp            app setup, CLI dispatch
src/backend.{h,cpp}     app state + actions exposed to QML
src/catalog.{h,cpp}     load/refresh catalog.json
src/resolvers.{h,cpp}   fedora / arch / sums-directory / static
src/downloader.{h,cpp}  resumable download + streaming SHA-256
src/drivemonitor.{h,cpp} UDisks2 drive list + hot-plug
src/blocktarget.h       abstract "where we write" (UDisks fd, or a temp file in tests)
src/writer.{h,cpp}      worker-thread writer + read-back check
src/settings.{h,cpp}    appearance override etc.
src/theme.{h,cpp}  src/translator.{h,cpp}   shared Omarchy templates
src/filepicker.h  src/portalfilepicker.{h,cpp}   copied from Omacut
src/Main.qml  src/DistroGrid.qml  src/DistroDetail.qml  src/FlashProgress.qml
src/DriveList.qml  src/ConfirmErase.qml  src/ShortcutsOverlay.qml
src/catalog.json  src/i18n/en.json  src/i18n/ar.json
tests/omaflash_tests.cpp   tests/fixtures/*
share/omaflash.desktop  share/omaflash.svg
```

## 7. Command line (for scripts and agents)

`omaflash list --json` · `omaflash resolve <id> [--edition] [--arch] --json` ·
`omaflash download <id>` · `omaflash verify <file> <sha256>` · `omaflash open` (GUI).
Writing to a drive stays GUI-only on purpose (it needs the confirm dialog).

## 8. Tests

- Catalog + each resolver against saved fixtures (no network in tests).
- Downloader against a local `QTcpServer`, including resume and a bad hash.
- Writer against a temp file through `BlockTarget`, including `.xz` and read-back mismatch.
- Drive monitor with a fake UDisks2 (filters out system disk, reacts to add/remove).
- Theme + translator (temp `colors.toml`, temp language file, light and dark).
- i18n catalogs match `en.json`.
- Real `Main.qml` offscreen, driven with keys, failing on any QML warning.
- Visual checks with `omarchy agent look app`: user theme, `catppuccin-latte`, `--language ar`.

## 9. Milestones

| # | Milestone | Done when |
|---|---|---|
| 0 | Scaffold `omaflash` from the Omarchy app template in this folder | `bin/test` green |
| 1 | Catalog + resolvers + browse UI (Folio-style two panes, search) | Lists ~20 distros with live versions |
| 2 | Drive monitor (UDisks2, hot-plug, safety filter) | Sticks appear/disappear live |
| 3 | Download + resume + SHA-256 + "Downloaded" cache | Fedora/Arch ISO verified |
| 4 | Write + read-back check + eject + restore drive | Bootable stick, verified |
| 5 | Appearance setting, live theme, Arabic RTL, shortcuts overlay | Looks right in dark, light, Arabic |
| 6 | CLI, README with screenshot, `cmake --install` to `~/.local` | In the app launcher (Super+Space) |
| 7 | Optional: GPG verification, PKGBUILD (AUR or local), GitHub CI | — |

## Status (2026-12-12)

Milestones 0–6 are built: `bin/test` passes (28 tests), and the app is installed in
`~/.local` and appears in the launcher. Defaults chosen for the open questions:
name `omaflash`, the 18 distributions in `src/catalog.json`, downloads kept in
`~/Downloads/omaflash/`, kept after writing (delete them from "Downloaded").
Not done yet: refreshing the catalog from a remote URL, GPG signature checks,
a PKGBUILD, and a test write to a real USB stick.

## 10. Open questions

1. Name: keep `omaflash`, or another short lowercase name?
2. Which distros must be in the first catalog (beyond the list above)?
3. Downloads folder: `~/Downloads/omaflash/` OK, or `~/.cache/omaflash/` (hidden)?
4. Keep downloaded ISOs after writing, or delete them automatically?
