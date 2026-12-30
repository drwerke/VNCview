<!-- SPDX-License-Identifier: GPL-3.0-or-later
     Copyright (C) 2026 VNCview contributors -->
# Contributing

- Contributions come under GPL-3.0-or-later. Start new files with the SPDX line and
  `Copyright (C) 2026 VNCview contributors`. Files taken from other projects keep their notices; add a dated note if changed.
- `src/` is portable C99 (contract: `src/vv_rfb.h`), `app/` is Objective-C with ARC, without storyboards or Auto Layout.
  Nothing newer than iOS 6 without a runtime check. No dependencies besides zlib, the system frameworks and
  FFmpeg's H.264 decoder (THIRD_PARTY.md).
- Validate every length received from the server. Passwords never go to NSUserDefaults or to a log.
- Visible text goes through `res/en.lproj` and `res/it.lproj`.
- Do not add personal data (`make check` looks for it). Before sending a change: `make test` and `make check`, and say
  what was only compiled, not tried on a device.
