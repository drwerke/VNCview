// SPDX-License-Identifier: GPL-3.0-or-later
// Copyright (C) 2026 VNCview contributors
//
// dlopen/dlsym only: which private video symbols exist on this device.
#include <dlfcn.h>
#include <stdio.h>

int main(void)
{
    static const char *libs[] = {
        "/System/Library/Frameworks/VideoToolbox.framework/VideoToolbox",
        "/System/Library/PrivateFrameworks/VideoToolbox.framework/VideoToolbox",
        "/System/Library/Frameworks/CoreMedia.framework/CoreMedia",
        "/System/Library/Frameworks/AVFoundation.framework/AVFoundation",
    };
    static const char *syms[] = {
        "VTDecompressionSessionCreate", "VTDecompressionSessionDecodeFrame",
        "VTDecompressionSessionWaitForAsynchronousFrames", "VTDecompressionSessionInvalidate",
        "VTCompressionSessionCreate", "CMVideoFormatDescriptionCreate",
        "CMVideoFormatDescriptionCreateFromH264ParameterSets",
        "FigVideoFormatDescriptionCreateFromSPSAndPPS", "CMBlockBufferCreateWithMemoryBlock",
        "CMSampleBufferCreate", "OBJC_CLASS_$_AVSampleBufferDisplayLayer",
    };
    void *h[4];
    for (int i = 0; i < 4; i++) {
        h[i] = dlopen(libs[i], RTLD_LAZY);
        printf("%-72s %s\n", libs[i], h[i] ? "loaded" : "NOT LOADED");
    }
    for (unsigned s = 0; s < sizeof syms / sizeof *syms; s++) {
        void *p = NULL;
        for (int i = 0; i < 4 && !p; i++)
            if (h[i])
                p = dlsym(h[i], syms[s]);
        printf("%-52s %s\n", syms[s], p ? "yes" : "NO");
    }
    return 0;
}
