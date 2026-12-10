# SEELE // COMMAND HUD (GTK4 + C++20)

Native Linux tactical desktop command center rewritten in C++20 and GTK4 with real `/proc`, `/sys`, `statvfs`, and `libcurl` telemetry.

## Features Beyond the Browser Version
- **Real Hardware Telemetry**: Per-tick CPU% from `/proc/stat`, RAM/Swap from `/proc/meminfo`, thermal zones from `/sys/class/thermal`, battery state from `/sys/class/power_supply`, and disk usage via `statvfs`.
- **Live Network & Socket Probe**: Per-interface RX/TX throughput (KB/s) from `/proc/net/dev` and active listening/established TCP/UDP socket counts from `/proc/net/tcp` & `/proc/net/udp`.
- **Top Process Monitor**: Live process list from `/proc/[pid]/comm` and `/proc/[pid]/statm` sorted by resident memory.
- **Native Shell (`TTY0`)**: Executes real Linux commands asynchronously via `sh -c` and streams output into the terminal panel.
- **Cairo Vector Graphics**: Native 7-eyed SEELE emblem and live CPU/Network sparkline waveform rendered with Cairo.
- **Persistent State**: Directives, notes (`N1`–`N3`), and theme preferences saved to `~/.config/seele-hud/state.ini` via `GKeyFile`.
- **Zero-CORS Live Feeds**: Background `libcurl` threads for Open-Meteo weather, CoinGecko crypto, and Hacker News top stories.

## Dependencies

### Ubuntu / Debian
```bash
sudo apt update && sudo apt install -y build-essential cmake pkg-config libgtk-4-dev libcurl4-openssl-dev
```

### Fedora
```bash
sudo dnf install -y gcc-c++ cmake pkgconf-pkg-config gtk4-devel libcurl-devel
```

### Arch Linux
```bash
sudo pacman -S --needed base-devel cmake pkgconf gtk4 curl
```

## Build & Run
```bash
cmake -B build
cmake --build build -j$(nproc)
./build/seele-hud
```

Press `F11` to toggle fullscreen, `/` to focus the omni-launcher, and `Ctrl+1`..`4` to switch themes (`RED`, `AMB`, `CYA`, `EMR`).
