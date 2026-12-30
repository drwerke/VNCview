// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors

#include "vv_rfb.h"

uint32_t vv_keysym_from_unicode(uint32_t cp)
{
    switch (cp) {
    case '\n': return VV_XK_Return;
    case '\b': return VV_XK_BackSpace;
    case '\t': return VV_XK_Tab;
    default: break;
    }
    if ((cp >= 0x20 && cp <= 0x7e) || (cp >= 0xa0 && cp <= 0xff))
        return cp;
    if (cp < 0x100 || cp > 0xfffd || (cp >= 0xd800 && cp <= 0xdfff))
        return 0;
    return 0x01000000u | cp;
}
