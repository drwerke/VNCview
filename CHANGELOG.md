<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# Changelog

## Unreleased

- Cydia package (`make deb`, checked by `make debcheck`): the app in `/Applications` with the same binary as the .ipa and
  its own rounded icons. Installed with dpkg on an iPhone 3GS and an iPad 4 (iOS 6): the app starts from `/Applications`. postinst/postrm do not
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
