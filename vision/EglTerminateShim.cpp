//
// Copyright (C) 2026 The Evolution X Project
//
// SPDX-License-Identifier: Apache-2.0
//

// The Dolby Vision pixel processor (c2.dolby.egl.so) tears its EGL display down with
// eglTerminate() while its controller thread can still be drawing, which crashes the Adreno
// driver when a session is closed right after it opens, as on a seek. The display is shared by
// the whole dolbycodec2 process and its contexts are freed by the processor itself, so keep it
// initialized: dolbycodec2 links this ahead of libEGL, which makes this eglTerminate() the one
// its libraries resolve.

// EGLBoolean and EGLDisplay, as EGL/eglplatform.h defines them.
using EGLBoolean = unsigned int;
using EGLDisplay = void*;

extern "C" __attribute__((visibility("default"))) EGLBoolean eglTerminate(EGLDisplay /* dpy */) {
    return 1;  // EGL_TRUE
}
