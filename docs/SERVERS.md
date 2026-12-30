<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# Servers

VNCview supports two security types: none, and VNC password authentication. It does not encrypt: see the Security
section of the [README](../README.md). The notes below have not all been tried with VNCview.

| Server | What to set |
|---|---|
| iVNC (`ivncd`, jailbroken iOS 6) | set a password with `ivncd passwd`; it listens on 127.0.0.1 unless started with `--lan` |
| macOS Screen Sharing | "VNC viewers may control screen with password"; Apple Remote Desktop authentication is not supported |
| TigerVNC | security type `VncAuth` (not the TLS or VeNCrypt ones) |
| x11vnc | `-rfbauth FILE`; `-localhost` when used through a tunnel |

## iVNC

iVNC is a small VNC server for a jailbroken iOS 6 device. By default it is reachable only through an SSH tunnel:

    ssh -N -L 5901:127.0.0.1:5900 root@PHONE

For two iOS devices on a trusted local network, `ivncd --lan` lets VNCview connect directly; the traffic is then not
encrypted.
