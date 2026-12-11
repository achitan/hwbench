// OpenGL buffer transfers. Works on old GPUs without CUDA/Vulkan (Fermi and older
// NVIDIA, Intel HD Graphics, old Radeons) through the proprietary driver or Mesa.
//
// The context comes from GLX (libGL.so.1 + libX11.so.6) when $DISPLAY is set,
// otherwise from EGL (libEGL.so.1) with a pbuffer. Everything is loaded at runtime.
//
// Preferred copy path (GL 4.4 / ARB_buffer_storage): a persistently mapped
// GL_CLIENT_STORAGE buffer in system memory is copied to/from an immutable VRAM
// buffer with glCopyBufferSubData, which the driver performs as a DMA transfer, and
// is timed with GL_TIME_ELAPSED queries. Older drivers fall back to
// glBufferSubData / glGetBufferSubData from pageable memory, timed on the CPU.

#include "gpu_device.h"

#include "common/basics.h"
#include "common/strings.h"

#include <cstdlib>
#include <cstring>
#include <dlfcn.h>

namespace hwbl {

namespace {

using GLenum = unsigned int;
using GLuint = unsigned int;
using GLint = int;
using GLsizei = int;
using GLbitfield = unsigned int;
using GLintptr = std::ptrdiff_t;
using GLsizeiptr = std::ptrdiff_t;
using GLuint64 = unsigned long long;

constexpr GLenum GL_VENDOR = 0x1F00, GL_RENDERER = 0x1F01, GL_VERSION = 0x1F02, GL_EXTENSIONS = 0x1F03;
constexpr GLenum GL_NUM_EXTENSIONS = 0x821D;
constexpr GLenum GL_COPY_READ_BUFFER = 0x8F36, GL_COPY_WRITE_BUFFER = 0x8F37;
constexpr GLenum GL_STATIC_DRAW = 0x88E4, GL_STREAM_READ = 0x88E1;
constexpr GLenum GL_TIME_ELAPSED = 0x88BF, GL_QUERY_RESULT = 0x8866;
constexpr GLbitfield GL_MAP_READ_BIT = 0x0001, GL_MAP_WRITE_BIT = 0x0002, GL_MAP_PERSISTENT_BIT = 0x0040,
                     GL_MAP_COHERENT_BIT = 0x0080, GL_DYNAMIC_STORAGE_BIT = 0x0100, GL_CLIENT_STORAGE_BIT = 0x0200;
constexpr GLenum GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX = 0x9047;

using GetProc = void* (*)(const char*);

struct GlApi {
    const unsigned char* (*glGetString)(GLenum) = nullptr;
    const unsigned char* (*glGetStringi)(GLenum, GLuint) = nullptr;
    void (*glGetIntegerv)(GLenum, GLint*) = nullptr;
    GLenum (*glGetError)() = nullptr;
    void (*glFinish)() = nullptr;
    void (*glGenBuffers)(GLsizei, GLuint*) = nullptr;
    void (*glDeleteBuffers)(GLsizei, const GLuint*) = nullptr;
    void (*glBindBuffer)(GLenum, GLuint) = nullptr;
    void (*glBufferData)(GLenum, GLsizeiptr, const void*, GLenum) = nullptr;
    void (*glBufferSubData)(GLenum, GLintptr, GLsizeiptr, const void*) = nullptr;
    void (*glGetBufferSubData)(GLenum, GLintptr, GLsizeiptr, void*) = nullptr;
    void (*glCopyBufferSubData)(GLenum, GLenum, GLintptr, GLintptr, GLsizeiptr) = nullptr;
    void (*glBufferStorage)(GLenum, GLsizeiptr, const void*, GLbitfield) = nullptr;
    void* (*glMapBufferRange)(GLenum, GLintptr, GLsizeiptr, GLbitfield) = nullptr;
    unsigned char (*glUnmapBuffer)(GLenum) = nullptr;
    void (*glGenQueries)(GLsizei, GLuint*) = nullptr;
    void (*glDeleteQueries)(GLsizei, const GLuint*) = nullptr;
    void (*glBeginQuery)(GLenum, GLuint) = nullptr;
    void (*glEndQuery)(GLenum) = nullptr;
    void (*glGetQueryObjectui64v)(GLuint, GLenum, GLuint64*) = nullptr;

    template <typename F>
    void bind(F& fn, GetProc get, void* fallbackLib, const char* name) {
        void* p = get ? get(name) : nullptr;
        if (!p && fallbackLib) p = ::dlsym(fallbackLib, name);
        fn = reinterpret_cast<F>(p);
    }

    void load(GetProc get, void* lib) {
        bind(glGetString, get, lib, "glGetString");
        bind(glGetStringi, get, lib, "glGetStringi");
        bind(glGetIntegerv, get, lib, "glGetIntegerv");
        bind(glGetError, get, lib, "glGetError");
        bind(glFinish, get, lib, "glFinish");
        bind(glGenBuffers, get, lib, "glGenBuffers");
        bind(glDeleteBuffers, get, lib, "glDeleteBuffers");
        bind(glBindBuffer, get, lib, "glBindBuffer");
        bind(glBufferData, get, lib, "glBufferData");
        bind(glBufferSubData, get, lib, "glBufferSubData");
        bind(glGetBufferSubData, get, lib, "glGetBufferSubData");
        bind(glCopyBufferSubData, get, lib, "glCopyBufferSubData");
        bind(glBufferStorage, get, lib, "glBufferStorage");
        bind(glMapBufferRange, get, lib, "glMapBufferRange");
        bind(glUnmapBuffer, get, lib, "glUnmapBuffer");
        bind(glGenQueries, get, lib, "glGenQueries");
        bind(glDeleteQueries, get, lib, "glDeleteQueries");
        bind(glBeginQuery, get, lib, "glBeginQuery");
        bind(glEndQuery, get, lib, "glEndQuery");
        bind(glGetQueryObjectui64v, get, lib, "glGetQueryObjectui64v");
    }

    bool basicsPresent() const {
        return glGetString && glGetIntegerv && glGetError && glFinish && glGenBuffers && glDeleteBuffers && glBindBuffer &&
               glBufferData && glBufferSubData;
    }
};

// ---- Context creation ------------------------------------------------------

class GlContext {
public:
    virtual ~GlContext() = default;
    virtual GetProc getProc() const = 0;
    virtual void* library() const = 0;
    virtual std::string platform() const = 0;
};

class GlxContext final : public GlContext {
public:
    bool create(std::string& error) {
        x11_ = ::dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
        gl_ = ::dlopen("libGL.so.1", RTLD_NOW | RTLD_GLOBAL);
        if (!x11_ || !gl_) {
            error = "libX11.so.6 / libGL.so.1 not found";
            return false;
        }
        auto XOpenDisplay = reinterpret_cast<void* (*)(const char*)>(::dlsym(x11_, "XOpenDisplay"));
        auto XDefaultScreen = reinterpret_cast<int (*)(void*)>(::dlsym(x11_, "XDefaultScreen"));
        xFree_ = reinterpret_cast<int (*)(void*)>(::dlsym(x11_, "XFree"));
        xClose_ = reinterpret_cast<int (*)(void*)>(::dlsym(x11_, "XCloseDisplay"));
        auto choose = reinterpret_cast<void** (*)(void*, int, const int*, int*)>(::dlsym(gl_, "glXChooseFBConfig"));
        auto newContext = reinterpret_cast<void* (*)(void*, void*, int, void*, int)>(::dlsym(gl_, "glXCreateNewContext"));
        auto pbuffer = reinterpret_cast<unsigned long (*)(void*, void*, const int*)>(::dlsym(gl_, "glXCreatePbuffer"));
        auto makeCurrent = reinterpret_cast<int (*)(void*, unsigned long, unsigned long, void*)>(::dlsym(gl_, "glXMakeContextCurrent"));
        destroyContext_ = reinterpret_cast<void (*)(void*, void*)>(::dlsym(gl_, "glXDestroyContext"));
        destroyPbuffer_ = reinterpret_cast<void (*)(void*, unsigned long)>(::dlsym(gl_, "glXDestroyPbuffer"));
        release_ = makeCurrent;
        getProc_ = reinterpret_cast<GetProc>(::dlsym(gl_, "glXGetProcAddressARB"));
        if (!XOpenDisplay || !XDefaultScreen || !xFree_ || !xClose_ || !choose || !newContext || !pbuffer || !makeCurrent ||
            !destroyContext_ || !destroyPbuffer_) {
            error = "GLX 1.3 functions missing";
            return false;
        }
        display_ = XOpenDisplay(nullptr);
        if (!display_) {
            error = "cannot open X display " + std::string(std::getenv("DISPLAY") ? std::getenv("DISPLAY") : "");
            return false;
        }
        const int configAttribs[] = {0x8010 /*GLX_DRAWABLE_TYPE*/, 0x4 /*GLX_PBUFFER_BIT*/,
                                     0x8011 /*GLX_RENDER_TYPE*/,   0x1 /*GLX_RGBA_BIT*/, 0};
        int count = 0;
        void** configs = choose(display_, XDefaultScreen(display_), configAttribs, &count);
        if (!configs || count == 0) {
            error = "no GLX pbuffer configuration";
            return false;
        }
        void* config = configs[0];
        context_ = newContext(display_, config, 0x8014 /*GLX_RGBA_TYPE*/, nullptr, 1);
        const int pbAttribs[] = {0x8041 /*GLX_PBUFFER_WIDTH*/, 1, 0x8040 /*GLX_PBUFFER_HEIGHT*/, 1, 0};
        if (context_) surface_ = pbuffer(display_, config, pbAttribs);
        xFree_(configs);
        if (!context_ || !surface_ || !makeCurrent(display_, surface_, surface_, context_)) {
            error = "cannot create a GLX context";
            return false;
        }
        return true;
    }

    ~GlxContext() override {
        if (display_) {
            if (release_) release_(display_, 0, 0, nullptr);
            if (surface_) destroyPbuffer_(display_, surface_);
            if (context_) destroyContext_(display_, context_);
            xClose_(display_);
        }
        // Libraries stay loaded: drivers register exit handlers.
    }

    GetProc getProc() const override { return getProc_; }
    void* library() const override { return gl_; }
    std::string platform() const override { return "GLX"; }

private:
    void* x11_ = nullptr;
    void* gl_ = nullptr;
    void* display_ = nullptr;
    void* context_ = nullptr;
    unsigned long surface_ = 0;
    GetProc getProc_ = nullptr;
    int (*xFree_)(void*) = nullptr;
    int (*xClose_)(void*) = nullptr;
    int (*release_)(void*, unsigned long, unsigned long, void*) = nullptr;
    void (*destroyContext_)(void*, void*) = nullptr;
    void (*destroyPbuffer_)(void*, unsigned long) = nullptr;
};

class EglContext final : public GlContext {
public:
    bool create(std::string& error) {
        egl_ = ::dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!egl_) {
            error = "libEGL.so.1 not found";
            return false;
        }
        gl_ = ::dlopen("libOpenGL.so.0", RTLD_NOW | RTLD_LOCAL);
        if (!gl_) gl_ = ::dlopen("libGL.so.1", RTLD_NOW | RTLD_LOCAL);
        auto getDisplay = reinterpret_cast<void* (*)(void*)>(::dlsym(egl_, "eglGetDisplay"));
        auto initialize = reinterpret_cast<unsigned (*)(void*, int*, int*)>(::dlsym(egl_, "eglInitialize"));
        auto bindApi = reinterpret_cast<unsigned (*)(unsigned)>(::dlsym(egl_, "eglBindAPI"));
        auto choose = reinterpret_cast<unsigned (*)(void*, const int*, void**, int, int*)>(::dlsym(egl_, "eglChooseConfig"));
        auto pbuffer = reinterpret_cast<void* (*)(void*, void*, const int*)>(::dlsym(egl_, "eglCreatePbufferSurface"));
        auto createContext = reinterpret_cast<void* (*)(void*, void*, void*, const int*)>(::dlsym(egl_, "eglCreateContext"));
        makeCurrent_ = reinterpret_cast<unsigned (*)(void*, void*, void*, void*)>(::dlsym(egl_, "eglMakeCurrent"));
        destroyContext_ = reinterpret_cast<unsigned (*)(void*, void*)>(::dlsym(egl_, "eglDestroyContext"));
        destroySurface_ = reinterpret_cast<unsigned (*)(void*, void*)>(::dlsym(egl_, "eglDestroySurface"));
        terminate_ = reinterpret_cast<unsigned (*)(void*)>(::dlsym(egl_, "eglTerminate"));
        getProc_ = reinterpret_cast<GetProc>(::dlsym(egl_, "eglGetProcAddress"));
        if (!getDisplay || !initialize || !bindApi || !choose || !pbuffer || !createContext || !makeCurrent_ ||
            !destroyContext_ || !destroySurface_ || !terminate_) {
            error = "EGL functions missing";
            return false;
        }
        int major = 0, minor = 0;
        // 1. The default display (X11 / Wayland session).
        display_ = getDisplay(nullptr);  // EGL_DEFAULT_DISPLAY
        if (display_ && initialize(display_, &major, &minor)) {
            kind_ = "EGL";
        } else {
            display_ = nullptr;
            // 2. Headless: the first GPU (EGL_EXT_platform_device, NVIDIA), then Mesa's surfaceless platform.
            using PlatformDisplay = void* (*)(unsigned, void*, const int*);
            using QueryDevices = unsigned (*)(int, void**, int*);
            auto platformDisplay = reinterpret_cast<PlatformDisplay>(getProc_ ? getProc_("eglGetPlatformDisplayEXT") : nullptr);
            auto queryDevices = reinterpret_cast<QueryDevices>(getProc_ ? getProc_("eglQueryDevicesEXT") : nullptr);
            if (platformDisplay && queryDevices) {
                void* devices[8] = {};
                int n = 0;
                if (queryDevices(8, devices, &n) && n > 0) {
                    display_ = platformDisplay(0x313F /*EGL_PLATFORM_DEVICE_EXT*/, devices[0], nullptr);
                    if (display_ && initialize(display_, &major, &minor)) kind_ = "EGL device";
                    else display_ = nullptr;
                }
            }
            if (!display_ && platformDisplay) {
                display_ = platformDisplay(0x31DD /*EGL_PLATFORM_SURFACELESS_MESA*/, nullptr, nullptr);
                if (display_ && initialize(display_, &major, &minor)) kind_ = "EGL surfaceless";
                else display_ = nullptr;
            }
        }
        if (!display_) {
            error = "eglInitialize failed (no display, no headless EGL platform)";
            return false;
        }
        if (!bindApi(0x30A2 /*EGL_OPENGL_API*/)) {
            error = "EGL cannot create desktop OpenGL contexts";
            return false;
        }
        const int ctxAttribs[] = {0x3038 /*EGL_NONE*/};
        // A 1x1 pbuffer where supported, otherwise no surface at all (EGL_KHR_surfaceless_context).
        const int pbufferConfig[] = {0x3033 /*EGL_SURFACE_TYPE*/, 0x0001 /*EGL_PBUFFER_BIT*/,
                                     0x3040 /*EGL_RENDERABLE_TYPE*/, 0x0008 /*EGL_OPENGL_BIT*/, 0x3038};
        const int anyConfig[] = {0x3033, 0, 0x3040, 0x0008, 0x3038};
        void* config = nullptr;
        int count = 0;
        if (choose(display_, pbufferConfig, &config, 1, &count) && count > 0) {
            const int pbAttribs[] = {0x3057 /*EGL_WIDTH*/, 1, 0x3056 /*EGL_HEIGHT*/, 1, 0x3038};
            surface_ = pbuffer(display_, config, pbAttribs);
        } else if (!choose(display_, anyConfig, &config, 1, &count) || count == 0) {
            error = "no EGL configuration for OpenGL";
            return false;
        }
        context_ = createContext(display_, config, nullptr, ctxAttribs);
        if (!context_ || !makeCurrent_(display_, surface_, surface_, context_)) {
            error = "cannot create an EGL OpenGL context";
            return false;
        }
        return true;
    }

    ~EglContext() override {
        if (display_) {
            makeCurrent_(display_, nullptr, nullptr, nullptr);
            if (context_) destroyContext_(display_, context_);
            if (surface_) destroySurface_(display_, surface_);
            terminate_(display_);
        }
    }

    GetProc getProc() const override { return getProc_; }
    void* library() const override { return gl_; }
    std::string platform() const override { return kind_; }

private:
    void* egl_ = nullptr;
    void* gl_ = nullptr;
    void* display_ = nullptr;
    void* surface_ = nullptr;
    void* context_ = nullptr;
    std::string kind_ = "EGL";
    GetProc getProc_ = nullptr;
    unsigned (*makeCurrent_)(void*, void*, void*, void*) = nullptr;
    unsigned (*destroyContext_)(void*, void*) = nullptr;
    unsigned (*destroySurface_)(void*, void*) = nullptr;
    unsigned (*terminate_)(void*) = nullptr;
};

// ---- Device ------------------------------------------------------------------

std::uint16_t vendorFromStrings(const std::string& vendor, const std::string& renderer) {
    const std::string all = toLower(vendor + " " + renderer);
    if (all.find("nvidia") != std::string::npos || all.find("nouveau") != std::string::npos) return 0x10DE;
    if (all.find("intel") != std::string::npos) return 0x8086;
    if (all.find("amd") != std::string::npos || all.find("ati ") != std::string::npos ||
        all.find("radeon") != std::string::npos)
        return 0x1002;
    return 0;
}

class GlDevice final : public IGpuDevice {
public:
    GlDevice(std::unique_ptr<GlContext> ctx, const GlApi& gl) : ctx_(std::move(ctx)), gl_(gl) {}

    ~GlDevice() override { endStream(); }

    bool init(std::string& error) {
        auto str = [&](GLenum e) {
            const unsigned char* s = gl_.glGetString(e);
            return s ? std::string(reinterpret_cast<const char*>(s)) : std::string();
        };
        const std::string vendor = str(GL_VENDOR), renderer = str(GL_RENDERER), version = str(GL_VERSION);
        if (containsNoCase(renderer, "llvmpipe") || containsNoCase(renderer, "softpipe") ||
            containsNoCase(renderer, "swrast")) {
            error = "only a software renderer (" + renderer + ") is available";
            return false;
        }
        std::sscanf(version.c_str(), "%d.%d", &major_, &minor_);
        info_.api = "OpenGL";
        info_.name = renderer;
        info_.pciVendor = vendorFromStrings(vendor, renderer);
        info_.detail = "OpenGL " + version + " via " + ctx_->platform();

        // Extension list (compatibility contexts support GL_EXTENSIONS).
        if (const unsigned char* e = gl_.glGetString(GL_EXTENSIONS)) {
            extensions_ = " " + std::string(reinterpret_cast<const char*>(e)) + " ";
        } else if (gl_.glGetStringi) {
            GLint n = 0;
            gl_.glGetIntegerv(GL_NUM_EXTENSIONS, &n);
            for (GLint i = 0; i < n; ++i)
                if (const unsigned char* x = gl_.glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)))
                    extensions_ += " " + std::string(reinterpret_cast<const char*>(x));
            extensions_ += " ";
        }
        gl_.glGetError();

        copy_ = gl_.glCopyBufferSubData && (atLeast(3, 1) || hasExtension("GL_ARB_copy_buffer"));
        storage_ = copy_ && gl_.glBufferStorage && gl_.glMapBufferRange && (atLeast(4, 4) || hasExtension("GL_ARB_buffer_storage"));
        timer_ = gl_.glGenQueries && gl_.glBeginQuery && gl_.glEndQuery && gl_.glGetQueryObjectui64v &&
                 (atLeast(3, 3) || hasExtension("GL_ARB_timer_query"));
        info_.hostMemory = storage_ ? "GL client-storage buffer (DMA)" : "pageable memory via the driver";

        if (hasExtension("GL_NVX_gpu_memory_info")) {
            GLint kb = 0;
            gl_.glGetIntegerv(GL_GPU_MEMORY_INFO_DEDICATED_VIDMEM_NVX, &kb);
            if (gl_.glGetError() == 0 && kb > 0) info_.vramBytes = static_cast<std::uint64_t>(kb) * 1024;
        }
        return true;
    }

    const GpuDeviceInfo& info() const override { return info_; }

    std::vector<double> timeCopies(CopyKind kind, std::size_t bytes, int iterations, std::string& error) override {
        std::vector<double> out;
        if (kind == CopyKind::DeviceToDevice && !copy_) {
            error = "glCopyBufferSubData not supported (needs OpenGL 3.1)";
            return out;
        }
        const auto size = static_cast<GLsizeiptr>(bytes);
        GLuint buffers[2] = {0, 0};
        gl_.glGenBuffers(2, buffers);
        PageBuffer pageable;
        void* mapped = nullptr;
        bool gpuTimed = false;

        // buffers[0]: source/destination in VRAM. buffers[1]: staging (H2D/D2H) or second VRAM buffer (D2D).
        if (storage_) {
            gl_.glBindBuffer(GL_COPY_WRITE_BUFFER, buffers[0]);
            gl_.glBufferStorage(GL_COPY_WRITE_BUFFER, size, nullptr, 0);
            gl_.glBindBuffer(GL_COPY_READ_BUFFER, buffers[1]);
            if (kind == CopyKind::DeviceToDevice) {
                gl_.glBufferStorage(GL_COPY_READ_BUFFER, size, nullptr, 0);
            } else {
                const GLbitfield flags = GL_MAP_READ_BIT | GL_MAP_WRITE_BIT | GL_MAP_PERSISTENT_BIT | GL_MAP_COHERENT_BIT |
                                         GL_CLIENT_STORAGE_BIT;
                gl_.glBufferStorage(GL_COPY_READ_BUFFER, size, nullptr, flags);
                mapped = gl_.glMapBufferRange(GL_COPY_READ_BUFFER, 0, size, flags & ~GL_CLIENT_STORAGE_BIT);
                if (mapped) std::memset(mapped, 0x5A, bytes);
            }
            gpuTimed = timer_;
        } else {
            for (GLuint b : buffers) {
                gl_.glBindBuffer(GL_COPY_WRITE_BUFFER, b);
                gl_.glBufferData(GL_COPY_WRITE_BUFFER, size, nullptr, kind == CopyKind::DeviceToHost ? GL_STREAM_READ : GL_STATIC_DRAW);
            }
            if (kind != CopyKind::DeviceToDevice) {
                pageable = PageBuffer(bytes, false);
                std::memset(pageable.data(), 0x5A, bytes);
            }
            gpuTimed = timer_ && kind == CopyKind::DeviceToDevice;  // CPU-side copies need wall-clock timing
        }
        if (const GLenum err = gl_.glGetError()) {
            error = strf("buffer allocation failed (GL error 0x%X)", err);
        } else if (storage_ && kind != CopyKind::DeviceToDevice && !mapped) {
            error = "cannot map the client-storage buffer";
        } else if (!storage_ && kind == CopyKind::DeviceToHost && !gl_.glGetBufferSubData) {
            error = "glGetBufferSubData missing";
        }

        GLuint query = 0;
        if (gpuTimed && error.empty()) gl_.glGenQueries(1, &query);

        auto op = [&] {
            if (storage_ || kind == CopyKind::DeviceToDevice) {
                // H2D: staging -> VRAM; D2H: VRAM -> staging; D2D: VRAM -> VRAM.
                const GLuint src = kind == CopyKind::DeviceToHost ? buffers[0] : buffers[1];
                const GLuint dst = kind == CopyKind::DeviceToHost ? buffers[1] : buffers[0];
                gl_.glBindBuffer(GL_COPY_READ_BUFFER, src);
                gl_.glBindBuffer(GL_COPY_WRITE_BUFFER, dst);
                gl_.glCopyBufferSubData(GL_COPY_READ_BUFFER, GL_COPY_WRITE_BUFFER, 0, 0, size);
            } else if (kind == CopyKind::HostToDevice) {
                gl_.glBindBuffer(GL_COPY_WRITE_BUFFER, buffers[0]);
                gl_.glBufferSubData(GL_COPY_WRITE_BUFFER, 0, size, pageable.data());
            } else {
                gl_.glBindBuffer(GL_COPY_READ_BUFFER, buffers[0]);
                gl_.glGetBufferSubData(GL_COPY_READ_BUFFER, 0, size, pageable.data());
            }
        };

        for (int i = -1; error.empty() && i < iterations; ++i) {  // i == -1: warm-up
            double seconds = 0;
            if (gpuTimed) {
                gl_.glBeginQuery(GL_TIME_ELAPSED, query);
                op();
                gl_.glEndQuery(GL_TIME_ELAPSED);
                GLuint64 ns = 0;
                gl_.glGetQueryObjectui64v(query, GL_QUERY_RESULT, &ns);
                seconds = static_cast<double>(ns) / 1e9;
            } else {
                gl_.glFinish();
                const double t0 = nowSeconds();
                op();
                gl_.glFinish();
                seconds = nowSeconds() - t0;
            }
            if (const GLenum err = gl_.glGetError()) error = strf("copy failed (GL error 0x%X)", err);
            else if (i >= 0 && seconds > 0) out.push_back(seconds);
        }

        if (query) gl_.glDeleteQueries(1, &query);
        if (mapped) {
            gl_.glBindBuffer(GL_COPY_READ_BUFFER, buffers[1]);
            gl_.glUnmapBuffer(GL_COPY_READ_BUFFER);
        }
        gl_.glDeleteBuffers(2, buffers);
        gl_.glFinish();
        if (!error.empty()) out.clear();
        return out;
    }

    bool beginStream(std::size_t chunkBytes, int slots, std::string& error) override {
        // One buffer per slot: writing into a buffer the GPU is still reading makes drivers stall.
        streamBuffers_.assign(static_cast<std::size_t>(slots), 0);
        gl_.glGenBuffers(slots, streamBuffers_.data());
        for (GLuint b : streamBuffers_) {
            gl_.glBindBuffer(GL_COPY_WRITE_BUFFER, b);
            gl_.glBufferData(GL_COPY_WRITE_BUFFER, static_cast<GLsizeiptr>(chunkBytes), nullptr, GL_STATIC_DRAW);
        }
        if (const GLenum err = gl_.glGetError()) {
            error = strf("buffer allocation failed (GL error 0x%X)", err);
            return false;
        }
        for (int i = 0; i < slots; ++i) {
            hostSlots_.emplace_back(chunkBytes, false);
            std::memset(hostSlots_.back().data(), 0, chunkBytes);
        }
        return true;
    }

    void* slotHostBuffer(int slot) override { return hostSlots_[static_cast<std::size_t>(slot)].data(); }

    void uploadSlot(int slot, std::size_t bytes) override {
        // glBufferSubData has consumed the host memory when it returns.
        gl_.glBindBuffer(GL_COPY_WRITE_BUFFER, streamBuffers_[static_cast<std::size_t>(slot)]);
        gl_.glBufferSubData(GL_COPY_WRITE_BUFFER, 0, static_cast<GLsizeiptr>(bytes), hostSlots_[static_cast<std::size_t>(slot)].data());
    }

    void waitSlot(int) override {}

    void endStream() override {
        if (streamBuffers_.empty()) return;
        gl_.glFinish();
        gl_.glDeleteBuffers(static_cast<GLsizei>(streamBuffers_.size()), streamBuffers_.data());
        streamBuffers_.clear();
        hostSlots_.clear();
    }

private:
    bool atLeast(int major, int minor) const { return major_ > major || (major_ == major && minor_ >= minor); }
    bool hasExtension(const char* name) const { return extensions_.find(" " + std::string(name) + " ") != std::string::npos; }

    std::unique_ptr<GlContext> ctx_;
    GlApi gl_;
    GpuDeviceInfo info_;
    int major_ = 0, minor_ = 0;
    std::string extensions_;
    bool copy_ = false, storage_ = false, timer_ = false;
    std::vector<GLuint> streamBuffers_;
    std::vector<PageBuffer> hostSlots_;
};

class OpenGlBackend final : public IGpuBackend {
public:
    std::string name() const override { return "OpenGL"; }

    std::vector<std::unique_ptr<IGpuDevice>> enumerate(std::string& error) override {
        std::vector<std::unique_ptr<IGpuDevice>> out;
        std::unique_ptr<GlContext> ctx;
        std::string glxError, eglError;
        if (std::getenv("DISPLAY")) {
            auto glx = std::make_unique<GlxContext>();
            if (glx->create(glxError)) ctx = std::move(glx);
        } else {
            glxError = "$DISPLAY not set";
        }
        if (!ctx) {
            auto egl = std::make_unique<EglContext>();
            if (egl->create(eglError)) ctx = std::move(egl);
        }
        if (!ctx) {
            error = "GLX: " + glxError + "; EGL: " + eglError;
            return out;
        }
        GlApi gl;
        gl.load(ctx->getProc(), ctx->library());
        if (!gl.basicsPresent()) {
            error = "OpenGL 1.5 buffer functions missing";
            return out;
        }
        auto device = std::make_unique<GlDevice>(std::move(ctx), gl);
        if (!device->init(error)) return out;
        out.push_back(std::move(device));
        return out;
    }
};

}  // namespace

std::unique_ptr<IGpuBackend> createOpenGlBackend() { return std::make_unique<OpenGlBackend>(); }

}  // namespace hwbl
