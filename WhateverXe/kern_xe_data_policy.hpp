// Copyright (c) 2026 b00t0x. BSD-3-Clause.
#pragma once
#include <string.h>

namespace XeDataPolicy {
enum class Client { None, Compiler, WebKitGPU };
// Identity comes from the running process's kernel code-signing state, never
// Info.plist, a basename, or caller-provided metadata. Safari updates and moves
// must not require enumerating executable locations.
inline bool webKitGPU(const char *identity, bool platformBinary, bool valid) {
    return platformBinary && valid && identity && !strcmp(identity, "com.apple.WebKit.GPU");
}
inline bool service(const char *path, Client client = Client::Compiler) {
    // Compiler access keeps its original exact-path contract. WebKit has no
    // path-based fallback: even a familiar location must pass signature checks.
    return client == Client::Compiler && path && !strcmp(path,
        "/System/Library/Frameworks/Metal.framework/Versions/A/"
        "XPCServices/MTLCompilerService.xpc/Contents/MacOS/MTLCompilerService");
}
inline bool file(const char *path, bool executable) {
    if (!path) return false;
    // vn_getpath may expose the Data mount rather than its firmlink.
    constexpr const char data[] = "/System/Volumes/Data";
    if (!strncmp(path, data, sizeof(data)-1)) path += sizeof(data)-1;
    if (!executable && (!strcmp(path, "/Library/GPUBundles/XeCompilerAdapter.bundle") ||
        !strcmp(path, "/Library/GPUBundles/XeCompilerAdapter.bundle/Contents") ||
        !strcmp(path, "/Library/GPUBundles/XeCompilerAdapter.bundle/Contents/MacOS"))) return true;
    constexpr const char dir[] = "/Library/GPUBundles/XeCompilerAdapter.bundle/Contents/";
    if (strncmp(path, dir, sizeof(dir)-1)) return false;
    path += sizeof(dir)-1;
    if (!strcmp(path, "MacOS/adapter.dylib") || !strcmp(path, "MacOS/libigc-tgl.dylib")) return true;
    return !executable && (!strcmp(path, "MacOS/runtime.igc64.bc") || !strcmp(path, "Info.plist"));
}
inline Client clientForFile(const char *path, bool executable) {
    if (file(path, executable)) return Client::Compiler;
    // WebKit already permits Data reads; allow executable maps of fixed GPU images.
    if (!path || !executable) return Client::None;
    constexpr const char data[] = "/System/Volumes/Data";
    if (!strncmp(path, data, sizeof(data)-1)) path += sizeof(data)-1;
    constexpr const char va[] = "/Library/GPUBundles/AppleIntelTGLGraphicsVADriver.bundle/Contents/MacOS/";
    if (!strncmp(path, va, sizeof(va)-1)) {
        path += sizeof(va)-1;
        // G15 VP9 (26/11): V9 is the G15 VP9 context library the TGLVA loads (weak) next to the driver; without it
        // Safari's in-process VP9 decode cannot create a context and YouTube falls back to 480p.
        return !strcmp(path, "AppleIntelTGLGraphicsVADriver") || !strcmp(path, "TGLVA") || !strcmp(path, "P") ||
               !strcmp(path, "V9") ?
            Client::WebKitGPU : Client::None;
    }
    // G15 (26/11): the TGL VAME bundle (ME access for video, the path Apple's WebKit GPU sandbox already admits through
    // AppleIntelMEUserClient / AppleIntelMEVABundleName); on real Macs it lives in /System/Library/Extensions.
    if (!strcmp(path, "/Library/GPUBundles/AppleIntelTGLGraphicsVAME.bundle/Contents/MacOS/AppleIntelTGLGraphicsVAME"))
        return Client::WebKitGPU;
    constexpr const char metal[] = "/Library/GPUBundles/AppleIntelTGLGraphicsMTLDriver.bundle/Contents/MacOS/";
    if (strncmp(path, metal, sizeof(metal)-1)) return Client::None;
    path += sizeof(metal)-1;
    // G15 (26/11): impostor-real.dylib is the original impostor, renamed when the G15 stencilfix shim took the
    // impostor.dylib name (the shim re-exports it); without it the Metal driver fails to load in WebKit GPU (no WebGL).
    return !strcmp(path, "AppleIntelTGLGraphicsMTLDriver") || !strcmp(path, "descriptor.dylib") ||
        !strcmp(path, "impostor.dylib") || !strcmp(path, "impostor-real.dylib") || !strcmp(path, "libigdmd.dylib") || !strcmp(path, "CS") ?
        Client::WebKitGPU : Client::None;
}
inline bool readOnly(int mode) { return mode == 1; } // FREAD, no create/truncate/write flags.
inline bool executeOnly(int prot, int flags) {
    return (prot == 4 || prot == 5) && (flags & 3) == 2; // RX/X, MAP_PRIVATE.
}
}
