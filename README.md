<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# VNCview 0.1.0

<img src="res/artwork.png" width="128" alt="VNCview icon">

**A VNC (RFB) client for iPhone and iPad on iOS 6.** Free software, provided as-is, without any warranty.

Italian version: [README.it.md](README.it.md).

## Devices

armv7 and armv7s devices running iOS 6, jailbroken with AppSync Unified: iPhone 3GS, 4, 4S, 5; iPad 2, 3, 4; iPad mini
(1st generation). One package for iPhone and iPad. No arm64, no armv6.

**0.1.0 is a first pre-release.** "Builds" and "passes the host tests" do not mean that a feature has been tried on a
device: assume it has not unless the [changelog](CHANGELOG.md) says so.

## Features

- RFB 3.3, 3.7 and 3.8 (Apple's 3.889 is treated as 3.8).
- Encodings: Tight (with JPEG), ZRLE, Hextile, Zlib, RRE, CopyRect, Raw; desktop size changes.
- VNC password authentication (and servers with no authentication). Passwords are kept in the Keychain.
- Remote pointer by touch, with a trackpad mode; zoom and pan.
- On-screen keyboard with special keys (Esc, Tab, Ctrl, Alt, Cmd/Super, arrows, function keys...).
- Clipboard text (Latin-1, as the protocol defines it).
- iPhone and iPad layouts; English and Italian.

## Gestures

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

## Compatibility

- macOS Screen Sharing: enable "VNC viewers may control screen with password" and set a password. Apple Remote Desktop
  authentication (user name and password) is **not supported yet**.
- Servers that require TLS / VeNCrypt or other security types are not supported.
- See [docs/SERVERS.md](docs/SERVERS.md) for notes on common servers.

## Build (Linux x86_64)

Needed: a Theos-style cross toolchain (`linux/iphone`) and the iPhoneOS 9.3 SDK. zlib comes from the SDK; there are no
other libraries.

    tools/setup_toolchain.sh        # downloads about 100 MB and verifies it; into toolchain/
    make TC=toolchain ipa           # build/VNCview.ipa

`TC` is the folder that holds them; the default is `../legacygram/toolchain`, a neighbouring checkout of the Legacygram
project. The script was copied and adapted from Legacygram. **The Apple SDK is not included** in this repository, and
you are responsible for your right to use it.

    make test     # host tests of the protocol code (gcc, python3, zlib)
    make check    # armv7+armv7s, minos 6.0, symbols, signature, Info.plist, resources, personal data
    make tools    # build/lginstall, the install helper

Icons and launch images: `python3 -I tools/make_assets.py` (needs Pillow).

## Install

The device needs a jailbreak with AppSync Unified and an SSH server.

    make ipa tools
    tools/phone_install.sh root@DEVICE_ADDRESS

Or sideload `build/VNCview.ipa` with the tool you prefer (the signature is ad hoc, so AppSync is still needed).

## Licence

GPL-3.0-or-later, see [LICENSE](LICENSE). Provided "as is", without warranty of any kind. The only library used besides
the iOS frameworks is the system's zlib.
