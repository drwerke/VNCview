<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# Changelog

## 0.4.0 - 2026-12-30

- H.264 video (encoding 50, "Open H.264"), for iVNC and other servers that send it. Software decoder (FFmpeg 7.1.6,
  LGPL, see THIRD_PARTY.md) and, with the Cydia install only (refused inside the app sandbox), the hardware decoder of
  iOS through the private VideoToolbox. New per-server setting "H.264 video" (Automatic / Off); Automatic offers it up
  to a screen size that depends on the device. The information panel shows the decoder and ms per frame, and why the
  hardware decoder was given up (error code) when the software one took over.
  Tried in the app: an iPhone 3GS (iVNC, 320x480) viewed from an iPad 4 with the Cydia install, hardware decoder,
  about 9 ms per frame; the app is not sandboxed there. Measured on an iPad 4 with command line tests of the same code: 768x1024,
  hardware 16 ms per frame (about 2 ms of CPU), software 10 ms (scrolling page) to 23 ms (mostly changing screen).
- The app grows from about 400 KB to 2.1 MB (two architectures), the .ipa from about 240 KB to 1 MB.
- Connection information is now a panel over the picture, refreshed every second (Info button to open and close, or tap
  it): desktop name, size, continuous or pipelined updates, frames/s, KB/s, network round trip (last, lowest of 10 s,
  average) and bytes received.
- Round trip measured with the client's own Fence requests (Request flag only), at most one per second and only along
  with an update or an input message, so an idle screen stays quiet. Shown as "n/a" without Fence support.

## 0.3.0 - 2026-12-30

- Fence and ContinuousUpdates offered by default (`flow_control` = 1): with iVNC 0.1.3 (`Network` auto) updates no
  longer wait for a request. Host simulation, 150 ms round trip: 19.7 / 15.0 frames/s against 13 pipelined. With
  iVNC 0.1.2 slower on high-latency links: update iVNC. Not yet measured on devices.
- Cydia package (`make deb`, checked by `make debcheck`): the app in `/Applications` with the same binary as the .ipa and
  its own rounded icons. The 0.2.0 package was installed with dpkg on an iPhone 3GS and an iPad 4 (iOS 6): the app starts from `/Applications`. postinst/postrm do not
  need the `id` command, which some devices lack.
- `lginstall -u BUNDLE_ID` uninstalls the AppSync user app (needed before installing the Cydia package).
- `tests/latency_sim.py`: frames per second through a proxy that adds a round trip, against a host build of iVNC.

## 0.2.0 - 2026-12-30

- Direct touch mode for viewing other iOS devices (iVNC): one finger works as on the device, Home and lock buttons,
  local zoom with two fingers, self-hiding toolbar. New per-server setting "Touch mode" (Automatic by default, also for
  servers saved by 0.1.0). Not yet tried on a device.
- The screen is redrawn at the end of each server frame instead of after a fixed 1/30 s.
- Pipelined update requests: the next one leaves as soon as an update starts arriving, so a Wi-Fi round trip is no
  longer paid on every frame. Measured iPhone 3GS (iVNC) to iPad 4: Tight JPEG about 8.8 to 10 frames/s.
- Fence and ContinuousUpdates implemented, off by default (`flow_control`): slower than pipelining with iVNC 0.1.2.
- README: enhanced compatibility with iVNC.

## 0.1.0 - 2026-12-30

First pre-release. Not yet tried on a device.

- VNC client for iPhone and iPad on iOS 6 (armv7, armv7s).
- RFB 3.3 / 3.7 / 3.8; no authentication and VNC password; passwords in the Keychain.
- Tight, ZRLE, Hextile, Zlib, RRE, CopyRect and Raw encodings; desktop size changes.
- Touch pointer with gestures and trackpad mode, zoom, keyboard with special keys, clipboard.
- English and Italian.
