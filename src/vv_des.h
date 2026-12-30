// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// Single-DES encryption, only what VNC Authentication needs.

#ifndef VV_DES_H
#define VV_DES_H

#include <stdint.h>

// Encrypts one 8-byte block (ECB). key is a standard DES key (parity bits ignored).
void vv_des_encrypt(const uint8_t key[8], const uint8_t in[8], uint8_t out[8]);

// VNC Authentication: password truncated / zero padded to 8 bytes, every byte bit-reversed, used as
// the key to encrypt the 16-byte challenge.
void vv_des_vnc_response(const char *password, const uint8_t challenge[16], uint8_t response[16]);

#endif
