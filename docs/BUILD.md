# Building on Bazzite (or any distrobox host)

Everything is compiled inside an Ubuntu 24.04 distrobox, which matches
upstream's `linux_gcc-13_x64` CI job. Nothing is installed on the host.
Release build only, two compile jobs at a time, because RAM is the limit.

Needs `distrobox`, `podman` and `git` on the host, and about 25 GB of free disk.

Run every block from a normal host terminal. The first argument of `bash -c`
runs inside the box.

## 1. Create the box

The box gets its own home folder, so Conan's cache and the app's settings stay
in `~/wx/box-home` instead of your real home.

```bash
mkdir -p ~/wx && cd ~/wx
distrobox create --yes --name scwx \
  --image docker.io/library/ubuntu:24.04 --home "$HOME/wx/box-home"
```

## 2. Install the build tools

```bash
distrobox enter scwx -- bash -c '
sudo apt-get update &&
sudo DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends \
  gcc-13 g++-13 gcc g++ make cmake ninja-build git pkg-config ca-certificates \
  python3 python3-venv python3.12-venv \
  wayland-protocols libwayland-dev libwayland-egl-backend-dev \
  libgl1-mesa-dev libglu1-mesa-dev libegl1-mesa-dev libvulkan-dev \
  libxkbcommon-dev libxkbcommon-x11-dev libxcb-cursor-dev \
  libpulse0 time'
```

The list comes from `tools/setup-cursor-cloud.sh` and `.github/workflows/ci.yml`.
Added here because a bare Ubuntu image lacks them:

- compilers, `make`, `cmake`, `git`, `ca-certificates`: preinstalled on CI machines
- `libpulse0`: sound client library that Qt Multimedia links against. Without it
  the last link step fails with `undefined reference to pa_...@PULSE_0`
- `time`: only used to measure the build

## 3. Get the source

```bash
cd ~/wx
git clone https://github.com/FireSkorpio/supercell-wx.git
cd supercell-wx
git remote add upstream https://github.com/dpaulat/supercell-wx.git
git submodule update --init
git -C external/maplibre-native-qt config submodule.vendor/maplibre-native.update none
git submodule update --init --recursive
```

Avoid `git clone --recurse-submodules`. It also fetches a second copy of the map
engine (6.6 GB plus its own submodules) into
`external/maplibre-native-qt/vendor`. The build does not use that copy:
`external/maplibre-native-qt.cmake` sets `MLN_CORE_PATH` to
`external/maplibre-native`. The `update none` line skips it.

## 4. Install Qt 6.12.0 inside the box

The setup script expects Qt in `/opt/Qt` but does not install it.

```bash
distrobox enter scwx -- bash -c '
set -e
cd "/home/$USER/wx/supercell-wx"
python3 -m venv .venv && source .venv/bin/activate
python3 -m pip install --upgrade pip aqtinstall
sudo mkdir -p /opt/Qt && sudo chown "$(id -u):$(id -g)" /opt/Qt
AQT_CONFIG="$PWD/tools/aqt-settings.ini" \
  aqt install-qt linux desktop 6.12.0 linux_gcc_64 \
  -m qtimageformats qtmultimedia qtpositioning qtserialport --outputdir /opt/Qt'
```

## 5. Limit Conan to two jobs, then configure

Conan otherwise uses every CPU thread when it compiles libraries.

```bash
distrobox enter scwx -- bash -c '
set -e
mkdir -p ~/.conan2 && echo "tools.build:jobs=2" > ~/.conan2/global.conf
cd "/home/$USER/wx/supercell-wx"
CONAN_SYSTEM_PACKAGE_MANAGER=install tools/setup-linux-ninja-release.sh'
```

## 6. Build

```bash
distrobox enter scwx -- bash -c '
set -e
cd "/home/$USER/wx/supercell-wx"
source .venv/bin/activate
/usr/bin/time -v ninja -C build-release -j2 supercell-wx'
```

If it runs out of memory, close other programs and run the same block again; it
continues where it stopped. Do not raise `-j`.

## 7. Run

```bash
distrobox enter scwx -- "$HOME/wx/supercell-wx/build-release/Release/bin/supercell-wx"
```

The first start opens a setup window. For the map provider, choose either:

- **OpenFreeMap**: no account or key
- **MapTiler**: free key from <https://cloud.maptiler.com>, pasted into the app

An empty key box contains a `?`. Delete it before pasting: a key saved as
`?yourkey` is rejected with HTTP 403 and the map stays black.

Keys are stored in `~/wx/box-home/.local/share/Supercell Wx/settings.json`, which
is outside this repository. Never commit a key.

`va` / `va-drm` / `va-x11` warnings at startup are about video hardware decoding
and are harmless here.

## Measurements

Ryzen 3 3100, 8 GB RAM, 12 GB swap (4 GB of it zram), Bazzite 45, 2026-12-15, with
a browser and chat app open. "Box RAM" is the memory of all processes in the box
added together, sampled every 5 seconds.

| Step | Time | Peak box RAM | Largest single process | Lowest free RAM on the PC |
| --- | --- | --- | --- | --- |
| Conan libraries (8 compiled, the rest downloaded) | 11 min | 428 MB | 333 MB | 1.1 GB |
| App, `ninja -j2`, 1360 steps | 34 min | 2.1 GB | 1.6 GB | 433 MB |

| Disk | Size |
| --- | --- |
| Source with submodules, before building | 7.2 GB |
| Qt in the box | 2.0 GB |

Running app, four map panels, the first minutes after the basemap loaded, sampled
every 5 seconds:

| | Average | Peak |
| --- | --- | --- |
| RAM | 1.0 GB | 1.2 GB |
| CPU (100% = one of 8 threads) | about 27% | 195% |

This is a short sample, not a long-session measurement.

### Clean rebuild, 2026-12-19

Steps 1 to 6 run exactly as written, in a new box and an empty folder. Only the
box name and folder were changed, so the working copy was not touched. No step
failed or needed anything extra.

| Step | Time |
| --- | --- |
| 1-2. Box and build tools | 3 min |
| 3. Source and submodules | 8 min |
| 4. Qt | 1 min |
| 5. Conan libraries and configure | 11 min |
| 6. App, `ninja -j2` | 35 min |
| **Total** | **58 min** |

Largest single process in step 6: 1.6 GB. Lowest free RAM on the PC: 402 MB, with
a browser open and about 5.6 GB of swap in use. Close the browser and games first.
Source plus build output is 9.5 GB, and the box home folder is 1.6 GB.

## Status

- Clean rebuild from this guide: works, 2026-12-19.
- KTLH and KEVX live Level II (REF and VEL): both loaded in the rebuilt app on
  2026-12-19, on a virtual screen with software rendering.
- Dylan's on-screen check: KEVX confirmed 2026-12-15, KTLH still to confirm.
- Spotter Network placefile: deferred, no feed yet.
