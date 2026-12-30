<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# VNCview 0.4.0

<img src="res/artwork.png" width="128" alt="VNCview icon">

**A VNC (RFB) client for iPhone and iPad on iOS 6.** Free software, provided as-is, without any warranty.

Italian version: [README.it.md](README.it.md).

## Devices

armv7 and armv7s devices running iOS 6, jailbroken with AppSync Unified: iPhone 3GS, 4, 4S, 5; iPad 2, 3, 4; iPad mini
(1st generation). One package for iPhone and iPad. No arm64, no armv6.

**0.4.0 is an early pre-release.** "Builds" and "passes the host tests" do not mean that a feature has been tried on a
device: assume it has not unless the [changelog](CHANGELOG.md) says so.

## Features

- RFB 3.3, 3.7 and 3.8 (Apple's 3.889 is treated as 3.8).
- Encodings: Tight (with JPEG), ZRLE, Hextile, Zlib, RRE, CopyRect, Raw; desktop size changes.
- H.264 video (Open H.264, encoding 50, as iVNC and TigerVNC send it): see below.
- VNC password authentication (and servers with no authentication). Passwords are kept in the Keychain.
- Remote pointer by touch, with a trackpad mode; zoom and pan.
- On-screen keyboard with special keys (Esc, Tab, Ctrl, Alt, Cmd/Super, arrows, function keys...).
- Clipboard text (Latin-1, as the protocol defines it).
- iPhone and iPad layouts; English and Italian.

## H.264

**Tried on devices:** an iPhone 3GS (iVNC) viewed from an iPad 4 with the Cydia install, hardware decoder, about
9 ms per frame. For servers that send motion as H.264, such as iVNC on a device with a
hardware encoder: much less data than Tight while scrolling, which counts most on slow Wi-Fi or SSH tunnels.

- Each server has an **H.264 video** setting: *Automatic* (default) or *Off*.
- *Automatic* offers it only for remote screens this device is expected to keep up with: up to 1024x1024 pixels
  (so a 768x1024 iPad) on iPad 3, 4, mini, iPhone 4S and 5; up to 640x960 on iPad 2; up to 320x480 on iPhone 3GS and 4.
  These limits are estimates from measurements on an iPad 4 only. Larger screens get Tight or ZRLE as before.
- **Hardware decoding only with the Cydia install**: the private VideoToolbox of iOS 6 is refused inside the app
  sandbox, where the AppSync (.ipa) copy runs. There, and wherever it fails, FFmpeg decodes in software.
- A broken stream never closes the connection: the screen is asked for again, and after repeated errors H.264 is
  withdrawn and the server goes on with the other encodings.
- The information panel shows which decoder is in use (hardware, software, off) and the milliseconds per frame.

Measured on an iPad 4 (iOS 6.1.3) with command line tests of the same decoder code, per 768x1024 picture, decoding
plus writing into the framebuffer, without network and drawing on screen:

| content | hardware | software |
|---|---|---|
| scrolling page | 16 ms (about 2 ms of CPU) | 10 ms |
| two thirds of the screen changing (6 Mbit/s) | 16 ms (about 2 ms of CPU) | 23 ms |

At 320x480 software takes 2 to 5 ms. Only the iPad 4 was measured.

## Gestures

### Desktop (mouse)

| Gesture | Action |
|---|---|
| one-finger tap | left click |
| two-finger tap | right click |
| long press, then move | drag with the left button |
| two-finger pan | scroll wheel |
| pinch | zoom |
| double tap | double click; on the black margin (or in view-only mode) switches between fit to screen and 1:1 (also a toolbar button) |
| three-finger tap | show or hide the toolbar |

The **trackpad mode** button in the toolbar makes the screen work like a laptop trackpad: the finger moves the pointer
instead of clicking where it touches.

### Direct touch (iOS devices)

For viewing another iPhone or iPad. Each server has a **Touch mode** setting: *Automatic* (default) uses direct touch
when the server's desktop name is `iVNC` or contains "iPhone" or "iPad"; *Desktop* and *iOS device* force one or the
other. View-only connections never use it.

| Gesture | Action |
|---|---|
| one finger | touches the remote screen as it is: tap, swipe, scroll, touch and hold, drag |
| two fingers, pinch or drag | zoom and move the local view (the remote receives one finger only) |
| two-finger double tap | fit to screen / 1:1 |
| Home button (toolbar) | Home: tap to press, hold to keep it pressed, tap twice for a double click |
| Lock button (toolbar) | the lock button, in the same way |
| three-finger tap, or the handle at the right edge | show the toolbar (it hides after 3 s) |

The screen starts fitted and no pointer is drawn. Home and lock are sent as the right and middle mouse buttons, which
is what iVNC expects; the server releases them after 5 s at most.

## Security

**VNC is not encrypted.** The screen, what you type and the clipboard can be read by others on the network, and VNC
password authentication is weak (DES, only the first 8 characters of the password count). Use it on a network you trust,
or better through an SSH tunnel or a VPN. Never expose a VNC server to the Internet.

With an SSH tunnel the server listens only on its own loopback address and a computer forwards a port:

    ssh -N -L 5901:127.0.0.1:5900 USER@SERVER

`ssh -L` listens on the computer where it runs, so for the iPhone or iPad to use it either the tunnel runs on the device
itself, or the computer has to forward on its local network (`-L 0.0.0.0:5901:...`), which leaves that last stretch
unencrypted. For access from the device over an untrusted network, a VPN is the simplest choice.

This also works with [iVNC](docs/SERVERS.md), a VNC server for another jailbroken iOS 6 device.

## Enhanced compatibility with iVNC

[iVNC](https://github.com/drwerke/ivnc) is a VNC server for jailbroken iOS 6 by the same author. VNCview and iVNC
are made to work together:

- VNCview recognises iVNC by its desktop name and switches to **direct touch** by itself (per-server setting
  "Touch mode": Automatic / Desktop / iOS device). One finger works as on the device; two fingers zoom and move the view.
- The toolbar has **Home** (iVNC's right button: held as long as your finger, 5 s at most, so Siri and the double click
  for the multitasking bar work) and **Lock** (middle button).
- The Info button opens a panel with frames/s, KB/s and the network round trip (measured with RFB Fence), updated
  every second: useful to see what iVNC's `Network` "auto" is working with.
- Encodings: iVNC's H.264 while the screen moves (see [H.264](#h264); tried with an iPhone 3GS), and its
  software encoders (Tight with JPEG, ZRLE, Hextile, Zlib, RRE, CopyRect, Raw) otherwise.
- Tested: pixel-exact interop with a host build of iVNC in `make test`; an iPhone 3GS viewed from an iPad 4.
- Speed: VNCview offers Fence and ContinuousUpdates, so iVNC sends updates without waiting for a request each time.
  **Use iVNC 0.1.3 or later** (its `Network` setting "auto" sizes the flow window from the measured round trip): in a
  host simulation with 150 ms round trip, 19.7 / 15.0 frames/s (small / large frames) against 13 with pipelined
  requests. With iVNC 0.1.2 continuous updates are slower on high-latency Wi-Fi (10 / 5 frames/s). Not yet measured
  on devices with 0.3.0; with 0.2.0 (pipelined) an iPhone 3GS viewed from an iPad 4 gave about 10 frames/s with Tight
  JPEG, the limit being the 3GS (about 35 ms capture plus 60 ms JPEG per frame).
- iVNC notes: one viewer at a time; VNC passwords count 6–8 characters; screens above 1024x768 are sent at half size
  by default (iPad 4: 768x1024); arrow keys have no effect on iOS. VNC is unencrypted: use iVNC's default SSH tunnel or
  its LAN option only on a network you trust.

## Compatibility

- macOS Screen Sharing: enable "VNC viewers may control screen with password" and set a password. Apple Remote Desktop
  authentication (user name and password) is **not supported yet**.
- Servers that require TLS / VeNCrypt or other security types are not supported.
- See [docs/SERVERS.md](docs/SERVERS.md) for notes on common servers.

## Build (Linux x86_64)

Needed: a Theos-style cross toolchain (`linux/iphone`) and the iPhoneOS 9.3 SDK. zlib comes from the SDK; the only
other library is FFmpeg's H.264 decoder (see [THIRD_PARTY.md](THIRD_PARTY.md)), built from the official release.

    tools/setup_toolchain.sh        # downloads about 100 MB and verifies it; into toolchain/
    TC=toolchain tools/build_ffmpeg.sh   # FFmpeg for armv7, armv7s and this computer
    make TC=toolchain ipa           # build/VNCview.ipa

The last build of FFmpeg, for this computer, is what lets `make test` run the H.264 tests; without it they are skipped.

`TC` is the folder that holds them; the default is `../legacygram/toolchain`, a neighbouring checkout of the Legacygram
project. The script was copied and adapted from Legacygram. **The Apple SDK is not included** in this repository, and
you are responsible for your right to use it.

    make test     # host tests of the protocol code (gcc, python3, zlib; FFmpeg for H.264)
    make check    # armv7+armv7s, minos 6.0, symbols, signature, Info.plist, resources, personal data
    make tools    # build/lginstall, the install helper
    make deb      # debs/*.deb, the Cydia package (needs dpkg-deb)
    make debcheck # builds it and checks its contents

Icons and launch images: `python3 -I tools/make_assets.py` (needs Pillow).
The rounded icons of the Cydia package (`res/deb/`) come from `python3 -I tools/make_deb_icons.py`.

## Install

There are two ways; use only one. Both copies have the same bundle id, so **do not install both**: remove one before
installing the other.

### Cydia

Once published: add the source `https://drwerke.github.io/cydia/` in Cydia and install **VNCview**. It needs a
jailbreak, not AppSync, and installs into `/Applications`.

Coming from the .ipa copy, delete that app first. Its saved servers do not move to the Cydia app: add them again and
type their passwords again (old entries may remain in the Keychain, but the new servers do not use them).

### AppSync (.ipa)

The device needs a jailbreak with AppSync Unified and an SSH server.

    make ipa tools
    tools/phone_install.sh root@DEVICE_ADDRESS

Or sideload `build/VNCview.ipa` with the tool you prefer (the signature is ad hoc, so AppSync is still needed).

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). Provided "as is", without warranty of any kind. Besides the iOS frameworks
and the system's zlib the app contains FFmpeg's libavcodec and libavutil (LGPL-2.1-or-later), see
[THIRD_PARTY.md](THIRD_PARTY.md). H.264 is covered by patents in some countries.
