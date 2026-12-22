# oriole-camera

Google's camera algorithms from the stock image for libcamera on the Google Pixel 6 (`google-oriole`): auto exposure (gcam AE) and
phase-detection autofocus (PDAF), run as small services next to libcamera.

Part of the unofficial [Pixel 6 port of Nura (formerly postmarketOS)](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial). Issues go to the main project.

> [!IMPORTANT]
> Code and text in this repository were written largely with AI (Claude). Nura and postmarketOS
> [do not accept AI-generated contributions](https://docs.nura.eco/policies-and-processes/development/ai-policy.html):
> do not submit anything from here to them, not even in parts or rewritten, and do not ask them for help with it.
> This is not an official project of Nura, postmarketOS or Google.

## What it does and why

Android's camera HAL decides exposure with Google's gcam AE library (`libgcam_ae.so`) and focuses the main camera with Google's PDAF
library (`libgoog_pdaf2_core.so`). Those libraries are bionic (Android) libraries, so they cannot be loaded into libcamera directly.
Instead, two small bionic programs load them and answer requests over Unix sockets:

| Service | Program | Socket | Library | Used by (libcamera soft IPA) |
|---|---|---|---|---|
| `gcam-ae.service` | `gcam-ae-service` | `/run/gcam-ae.sock` | `libgcam_ae.so` | algorithm `GcamAe`: exposure decisions from the AE statistics grid (`ProcessAeStats`, `RunFactorizeTet`) |
| `pdaf.service` | `pdaf-service` | `/run/pdaf.sock` | `libgoog_pdaf2_core.so` | algorithm `Af`: disparity, confidence and defocus per tile from the PD lines of the main camera (GN1) |

Both are socket-activated by systemd (mode 0660, group `video`), start on the first connection and exit after 60 s without one.
They run in the bionic environment of [oriole-gnss](https://github.com/Rocho-EL-Locho/oriole-gnss) (its `linker64` and libraries),
sandboxed (`DynamicUser`, no network, no devices). The binary protocols are defined in `src/gcam-ae-protocol.h` and
`src/pdaf-protocol.h` (little endian, fixed-size request and response structs, layouts checked with `_Static_assert`).

The matching libcamera fork with the clients is [libcamera-gs101](https://github.com/Rocho-EL-Locho/libcamera-gs101).

## Layout

| Path | Content |
|---|---|
| `src/gcam-ae-service.c`, `src/gcam-ae-protocol.h` | gcam AE service and its protocol |
| `src/pdaf-service.c`, `src/pdaf-protocol.h` | PDAF service and its protocol |
| `systemd/` | socket and service units (`gcam-ae.*`, `pdaf.*`) |
| `config/90-oriole-camera.gschema.override` | default for GNOME Snapshot: record videos with the hardware encoder (kernel r331 and later) |
| `tools/gcam-ae-client.py`, `tools/pdaf-client.py` | test clients that speak the protocols over the socket |
| `tools/gcam-ae-probe.c`, `tools/gcam-ae-test.c`, `tools/pdaf-test.c` | call Google's libraries directly (symbol check, synthetic scenes, captured PD frame) |
| `tools/stubs.sh` | builds stub libraries (`libEGL`, `libGLESv2`, `libnativewindow`, `libsync`) that `libgoog_pdaf2_core.so` needs for loading |
| `tools/graphdef.py`, `tools/hdrnet_weights.py` | read a TensorFlow frozen graph and convert the HDRnet weights for libcamera's `Ltm` algorithm |
| `docs/gcam-ae-abi-spec.txt` | structures and function signatures of `libgcam_ae.so` recovered by reverse engineering |

## Private parts (not included)

Google's libraries and everything derived from them are proprietary and are **not** in this repository. You have to take them from the
official [factory image](https://developers.google.com/android/images) yourself:

- `libgcam_ae.so` and `libgoog_pdaf2_core.so` from the camera HAL (APEX) of the stock image;
- the HDRnet weights file (`hdrnet0.hdrw`), generated with `tools/hdrnet_weights.py` from the deobfuscated frozen graph of model 0 of
  `libgoog_catpipe.so` (for the `Ltm` algorithm; not needed by the two services);
- the bionic environment of [oriole-gnss](https://github.com/Rocho-EL-Locho/oriole-gnss).

## Build and install

The services and C tools are bionic programs and are not built on the host. Build them with the Android NDK r27c, for example:

```sh
CC=aarch64-linux-android30-clang
$CC -O2 -Wall -Wextra -Isrc -o gcam-ae-service src/gcam-ae-service.c
$CC -O2 -Wall -Wextra -Isrc -o pdaf-service src/pdaf-service.c
sh tools/stubs.sh $CC pdaf-stubs
```

Then put `gcam-ae-service`, `pdaf-service`, the `pdaf-stubs/` directory, `libgcam_ae.so` and `libgoog_pdaf2_core.so` (and the weights
file) into `/usr/lib/gcam-oriole/` of a private package. The units expect exactly these names there.

```sh
make check                           # syntax check of the C files (gcc -fsyntax-only), py_compile of the scripts
make install DESTDIR=/tmp/pkg        # installs only the units and enables the two sockets by symlink; PREFIX, LIBDIR adjustable
```

Test without systemd (on the phone, in the bionic environment): `gcam-ae-service libgcam_ae.so /tmp/gcam.sock`, then
`python3 -I tools/gcam-ae-client.py /tmp/gcam.sock`; likewise `pdaf-service libgoog_pdaf2_core.so /tmp/pdaf.sock` with
`tools/pdaf-client.py <socket> <dcc.bin> <pd-file> full|bin <lens-logical> [n]`.

## Turning it off

- `systemctl mask --now gcam-ae.socket pdaf.socket`: libcamera then runs without gcam AE and without PDAF autofocus.

## Documentation

German notes in the main project:

- [Ledger K.5a: image quality](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/2026-10-24-k5a-ledger.md)
- [gcam AE ABI](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/k5c/2026-10-24-gcam-ae-abi.md)
- [gcam AE report](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/k5c/2026-10-24-g3a-ae-bericht.md)
- [HDRnet in catpipe](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/k5c/2026-10-24-catpipe-hdrnet.md)
- [LTM report](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/k5c/2026-10-24-ltm-bericht.md)
- [Ledger K.6: rear cameras](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/k6/2026-10-25-k6-ledger.md)
- [Autofocus RE (K.6d)](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/k6/2026-10-25-k6d-af-rea.md)
- [PDAF ABI (K.6e)](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/k6/2026-10-25-k6e-pdaf-abi.md)
- [PD data path (K.6e)](https://github.com/Rocho-EL-Locho/pixel6-nura-postmarketos-unofficial/blob/main/docs/kamera/k6/2026-10-25-k6e-pd-datenweg.md)

## License

GPL-3.0-or-later, see `LICENSE`, except the two protocol headers `src/gcam-ae-protocol.h` and `src/pdaf-protocol.h`, which are
LGPL-2.1-or-later as stated in their SPDX lines. The other files carry no SPDX line and fall under
the repository license.
