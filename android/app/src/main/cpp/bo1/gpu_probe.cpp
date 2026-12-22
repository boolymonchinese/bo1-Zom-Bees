#include "gpu_probe.h"

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <set>
#include <string>
#include <vector>

#include <dlfcn.h>

#include <EGL/egl.h>
#include <GLES3/gl3.h>
#include <vulkan/vulkan.h>

#if defined(__ANDROID__)
#include <sys/system_properties.h>
#endif

#include "vk_requirements_gen.inc"

namespace bo1 {
namespace {

void appendf(std::string& out, const char* fmt, ...) __attribute__((format(printf, 2, 3)));
void appendf(std::string& out, const char* fmt, ...) {
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(buf, sizeof buf, fmt, ap);
    va_end(ap);
    out += buf;
    out += '\n';
}

std::string sysprop(const char* key) {
#if defined(__ANDROID__)
    char v[PROP_VALUE_MAX] = {0};
    __system_property_get(key, v);
    return v;
#else
    (void)key;
    return "";
#endif
}

void ProbeSystem(std::string& out) {
    appendf(out, "== Device ==");
    appendf(out, "model: %s %s", sysprop("ro.product.manufacturer").c_str(), sysprop("ro.product.model").c_str());
    appendf(out, "soc: %s %s (platform %s)", sysprop("ro.soc.manufacturer").c_str(), sysprop("ro.soc.model").c_str(),
            sysprop("ro.board.platform").c_str());
    appendf(out, "android: %s (sdk %s)", sysprop("ro.build.version.release").c_str(), sysprop("ro.build.version.sdk").c_str());
    appendf(out, "abis: %s", sysprop("ro.product.cpu.abilist").c_str());
    appendf(out, "this build: %s, pointer size %zu bytes", 
#if defined(__aarch64__)
            "arm64-v8a",
#else
            "host",
#endif
            sizeof(void*));
    out += '\n';
}

// ---------------------------------------------------------------------------------------------------------------
void ProbeGles(std::string& out, GpuProbeResult& r) {
    appendf(out, "== OpenGL ES (EGL) ==");
    EGLDisplay dpy = eglGetDisplay(EGL_DEFAULT_DISPLAY);
    EGLint major = 0, minor = 0;
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor)) {
        appendf(out, "EGL: initialisation failed (error 0x%x)", eglGetError());
        out += '\n';
        return;
    }
    r.eglOk = true;
    appendf(out, "EGL %d.%d, vendor %s", major, minor, eglQueryString(dpy, EGL_VENDOR));

    const EGLint cfgAttrs[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_RED_SIZE, 8,
                               EGL_GREEN_SIZE, 8, EGL_BLUE_SIZE, 8, EGL_NONE};
    EGLConfig cfg = nullptr;
    EGLint ncfg = 0;
    if (!eglChooseConfig(dpy, cfgAttrs, &cfg, 1, &ncfg) || ncfg < 1) {
        appendf(out, "EGL: no ES3 pbuffer config");
        eglTerminate(dpy);
        out += '\n';
        return;
    }
    const EGLint ctxAttrs[] = {EGL_CONTEXT_CLIENT_VERSION, 3, EGL_NONE};
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttrs);
    const EGLint pbAttrs[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    EGLSurface surf = eglCreatePbufferSurface(dpy, cfg, pbAttrs);
    if (ctx == EGL_NO_CONTEXT || surf == EGL_NO_SURFACE || !eglMakeCurrent(dpy, surf, surf, ctx)) {
        appendf(out, "EGL: could not create/make current an ES3 context (error 0x%x)", eglGetError());
    } else {
        r.gles3Ok = true;
        const char* ver = reinterpret_cast<const char*>(glGetString(GL_VERSION));
        const char* ren = reinterpret_cast<const char*>(glGetString(GL_RENDERER));
        const char* ven = reinterpret_cast<const char*>(glGetString(GL_VENDOR));
        r.glRenderer = ren ? ren : "";
        appendf(out, "GL_VERSION: %s", ver ? ver : "?");
        appendf(out, "GL_RENDERER: %s", ren ? ren : "?");
        appendf(out, "GL_VENDOR: %s", ven ? ven : "?");
        GLint tex = 0, ubo = 0, drawBuf = 0, aniso = 0;
        glGetIntegerv(GL_MAX_TEXTURE_SIZE, &tex);
        glGetIntegerv(GL_MAX_UNIFORM_BLOCK_SIZE, &ubo);
        glGetIntegerv(GL_MAX_DRAW_BUFFERS, &drawBuf);
        appendf(out, "max texture %d, max UBO %d, max draw buffers %d", tex, ubo, drawBuf);
        (void)aniso;

        std::set<std::string> exts;
        GLint n = 0;
        glGetIntegerv(GL_NUM_EXTENSIONS, &n);
        for (GLint i = 0; i < n; ++i) {
            const char* e = reinterpret_cast<const char*>(glGetStringi(GL_EXTENSIONS, static_cast<GLuint>(i)));
            if (e) exts.insert(e);
        }
        auto has = [&](const char* e) { return exts.count(e) ? "yes" : "NO"; };
        appendf(out, "texture compression: ASTC LDR %s, ETC2 (core in ES3) yes, S3TC/DXT %s, BPTC %s, RGTC %s",
                has("GL_KHR_texture_compression_astc_ldr"), has("GL_EXT_texture_compression_s3tc"),
                has("GL_EXT_texture_compression_bptc"), has("GL_EXT_texture_compression_rgtc"));
        appendf(out, "anisotropic filtering %s, %zu extensions", has("GL_EXT_texture_filter_anisotropic"), exts.size());
    }
    eglMakeCurrent(dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT);
    if (surf != EGL_NO_SURFACE) eglDestroySurface(dpy, surf);
    if (ctx != EGL_NO_CONTEXT) eglDestroyContext(dpy, ctx);
    eglTerminate(dpy);
    out += '\n';
}

// ---------------------------------------------------------------------------------------------------------------
struct VkFns {
    PFN_vkGetInstanceProcAddr getInstanceProcAddr = nullptr;
    PFN_vkCreateInstance createInstance = nullptr;
    PFN_vkEnumerateInstanceVersion enumInstanceVersion = nullptr;
    PFN_vkDestroyInstance destroyInstance = nullptr;
    PFN_vkEnumeratePhysicalDevices enumDevices = nullptr;
    PFN_vkGetPhysicalDeviceProperties2 getProps2 = nullptr;
    PFN_vkGetPhysicalDeviceFeatures2 getFeatures2 = nullptr;
    PFN_vkEnumerateDeviceExtensionProperties enumDevExts = nullptr;
    PFN_vkGetPhysicalDeviceFormatProperties getFormatProps = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties getMemProps = nullptr;
};

const char* DeviceTypeName(VkPhysicalDeviceType t) {
    switch (t) {
        case VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU: return "integrated";
        case VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU: return "discrete";
        case VK_PHYSICAL_DEVICE_TYPE_VIRTUAL_GPU: return "virtual";
        case VK_PHYSICAL_DEVICE_TYPE_CPU: return "cpu";
        default: return "other";
    }
}

void ProbeFormats(std::string& out, const VkFns& f, VkPhysicalDevice dev) {
    struct F { VkFormat fmt; const char* name; };
    const F formats[] = {
        {VK_FORMAT_BC1_RGBA_UNORM_BLOCK, "BC1 (DXT1)"},        {VK_FORMAT_BC2_UNORM_BLOCK, "BC2 (DXT3)"},
        {VK_FORMAT_BC3_UNORM_BLOCK, "BC3 (DXT5)"},             {VK_FORMAT_BC5_UNORM_BLOCK, "BC5 (ATI2)"},
        {VK_FORMAT_BC7_UNORM_BLOCK, "BC7"},                    {VK_FORMAT_ASTC_4x4_UNORM_BLOCK, "ASTC 4x4"},
        {VK_FORMAT_ETC2_R8G8B8A8_UNORM_BLOCK, "ETC2 RGBA8"},   {VK_FORMAT_D24_UNORM_S8_UINT, "D24S8"},
        {VK_FORMAT_X8_D24_UNORM_PACK32, "D24X8"},              {VK_FORMAT_D32_SFLOAT_S8_UINT, "D32S8"},
        {VK_FORMAT_D16_UNORM, "D16"},                          {VK_FORMAT_R16G16B16A16_SFLOAT, "RGBA16F"},
        {VK_FORMAT_R32_SFLOAT, "R32F"},                        {VK_FORMAT_A2B10G10R10_UNORM_PACK32, "A2B10G10R10"},
    };
    appendf(out, "format support (sampled / colour or depth attachment):");
    for (const F& e : formats) {
        VkFormatProperties p{};
        f.getFormatProps(dev, e.fmt, &p);
        VkFormatFeatureFlags o = p.optimalTilingFeatures;
        bool sampled = (o & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) != 0;
        bool att = (o & (VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT | VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) != 0;
        appendf(out, "  %-14s %s / %s", e.name, sampled ? "yes" : "NO", att ? "yes" : "no");
    }
}

void ProbeVulkan(std::string& out, GpuProbeResult& r) {
    appendf(out, "== Vulkan ==");
    void* lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) {
        appendf(out, "libvulkan.so: not available (%s)", dlerror());
        out += '\n';
        return;
    }
    VkFns f;
    f.getInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vkGetInstanceProcAddr"));
    if (!f.getInstanceProcAddr) {
        appendf(out, "vkGetInstanceProcAddr not found");
        dlclose(lib);
        return;
    }
    r.vulkanLoaded = true;
    f.createInstance = reinterpret_cast<PFN_vkCreateInstance>(f.getInstanceProcAddr(nullptr, "vkCreateInstance"));
    f.enumInstanceVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(f.getInstanceProcAddr(nullptr, "vkEnumerateInstanceVersion"));
    uint32_t instVer = VK_API_VERSION_1_0;
    if (f.enumInstanceVersion) f.enumInstanceVersion(&instVer);
    appendf(out, "instance version: %u.%u.%u", VK_VERSION_MAJOR(instVer), VK_VERSION_MINOR(instVer), VK_VERSION_PATCH(instVer));

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "bo1-gpu-probe";
    app.apiVersion = instVer >= VK_API_VERSION_1_3 ? VK_API_VERSION_1_3 : (instVer >= VK_API_VERSION_1_1 ? VK_API_VERSION_1_1 : VK_API_VERSION_1_0);
    VkInstanceCreateInfo ici{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ici.pApplicationInfo = &app;
    VkInstance inst = VK_NULL_HANDLE;
    VkResult vr = f.createInstance ? f.createInstance(&ici, nullptr, &inst) : VK_ERROR_INITIALIZATION_FAILED;
    if (vr != VK_SUCCESS) {
        appendf(out, "vkCreateInstance failed: %d", static_cast<int>(vr));
        dlclose(lib);
        out += '\n';
        return;
    }
#define LOADI(member, name) f.member = reinterpret_cast<PFN_##name>(f.getInstanceProcAddr(inst, #name))
    LOADI(destroyInstance, vkDestroyInstance);
    LOADI(enumDevices, vkEnumeratePhysicalDevices);
    LOADI(getProps2, vkGetPhysicalDeviceProperties2);
    LOADI(getFeatures2, vkGetPhysicalDeviceFeatures2);
    LOADI(enumDevExts, vkEnumerateDeviceExtensionProperties);
    LOADI(getFormatProps, vkGetPhysicalDeviceFormatProperties);
    LOADI(getMemProps, vkGetPhysicalDeviceMemoryProperties);
#undef LOADI
    if (!f.getProps2) {  // vkGetPhysicalDeviceProperties2 was core in 1.1; fall back to the KHR alias on 1.0 drivers
        f.getProps2 = reinterpret_cast<PFN_vkGetPhysicalDeviceProperties2>(f.getInstanceProcAddr(inst, "vkGetPhysicalDeviceProperties2KHR"));
        f.getFeatures2 = reinterpret_cast<PFN_vkGetPhysicalDeviceFeatures2>(f.getInstanceProcAddr(inst, "vkGetPhysicalDeviceFeatures2KHR"));
    }

    uint32_t ndev = 0;
    f.enumDevices(inst, &ndev, nullptr);
    std::vector<VkPhysicalDevice> devs(ndev);
    if (ndev) f.enumDevices(inst, &ndev, devs.data());
    appendf(out, "physical devices: %u", ndev);
    if (ndev == 0 || !f.getProps2 || !f.getFeatures2) {
        appendf(out, "no usable physical device / *2 query functions");
        f.destroyInstance(inst, nullptr);
        dlclose(lib);
        out += '\n';
        return;
    }
    VkPhysicalDevice dev = devs[0];
    r.vulkanDeviceFound = true;

    VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    f.getProps2(dev, &p2);
    const VkPhysicalDeviceProperties& p = p2.properties;
    r.vulkanDeviceName = p.deviceName;
    appendf(out, "device: %s (%s), vendor 0x%04x, device 0x%04x", p.deviceName, DeviceTypeName(p.deviceType), p.vendorID, p.deviceID);
    appendf(out, "device Vulkan API: %u.%u.%u, driver version 0x%08x", VK_VERSION_MAJOR(p.apiVersion), VK_VERSION_MINOR(p.apiVersion),
            VK_VERSION_PATCH(p.apiVersion), p.driverVersion);
    appendf(out, "limits: maxPushConstantsSize %u, maxImageDimension2D %u, maxUniformBufferRange %u, maxBoundDescriptorSets %u",
            p.limits.maxPushConstantsSize, p.limits.maxImageDimension2D, p.limits.maxUniformBufferRange, p.limits.maxBoundDescriptorSets);
    appendf(out, "limits: maxPerStageDescriptorSamplers %u, maxColorAttachments %u, maxSamplerAnisotropy %.0f", p.limits.maxPerStageDescriptorSamplers,
            p.limits.maxColorAttachments, p.limits.maxSamplerAnisotropy);
    if (f.getMemProps) {
        VkPhysicalDeviceMemoryProperties mp{};
        f.getMemProps(dev, &mp);
        uint64_t deviceLocal = 0;
        for (uint32_t i = 0; i < mp.memoryHeapCount; ++i)
            if (mp.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) deviceLocal += mp.memoryHeaps[i].size;
        appendf(out, "device-local memory: %llu MiB (shared with the CPU on a phone)", static_cast<unsigned long long>(deviceLocal >> 20));
    }

    // Extensions.
    std::set<std::string> exts;
    uint32_t next = 0;
    f.enumDevExts(dev, nullptr, &next, nullptr);
    std::vector<VkExtensionProperties> ep(next);
    if (next) f.enumDevExts(dev, nullptr, &next, ep.data());
    for (const auto& e : ep) exts.insert(e.extensionName);
    appendf(out, "device extensions: %zu", exts.size());

    appendf(out, "");
    appendf(out, "-- DXVK requirement check (profile %s, Vulkan %s) --", kProfileName, kProfileApiVersion);
    int missing = 0, unknown = 0;
    for (const ReqExt& e : kReqExts) {
        bool ok = exts.count(e.name) != 0;
        appendf(out, "  [%s] extension %s  (%s)", ok ? " ok " : "MISS", e.name, e.capability);
        if (!ok) {
            ++missing;
            r.missingItems.push_back(std::string("extension ") + e.name);
        }
    }

    // One zeroed buffer per distinct pNext structure, all chained into a single *2 query.
    struct Slot { int sType; size_t size; std::vector<uint8_t> mem; };
    std::vector<Slot> slots;
    auto slotFor = [&](int sType, size_t size) -> Slot& {
        for (Slot& s : slots) if (s.sType == sType) return s;
        slots.push_back({sType, size, std::vector<uint8_t>(size, 0)});
        return slots.back();
    };
    for (const ReqField& rf : kReqFields) {
        if (!rf.sTypeAvailable || rf.sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2 || rf.sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2) continue;
        slotFor(rf.sType, rf.structSize);
    }
    // Feature structures chain into Features2, property structures into Properties2; the requirement table tags which is which.
    VkPhysicalDeviceFeatures2 feat2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
    VkPhysicalDeviceProperties2 prop2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
    void* featTail = nullptr;
    void* propTail = nullptr;
    auto link = [](void*& tail, void* head, void* node) {
        struct Hdr { VkStructureType s; void* next; };
        if (tail) reinterpret_cast<Hdr*>(tail)->next = node; else reinterpret_cast<Hdr*>(head)->next = node;
        tail = node;
    };
    for (Slot& s : slots) {
        reinterpret_cast<VkStructureType*>(s.mem.data())[0] = static_cast<VkStructureType>(s.sType);
        bool isProp = false;
        for (const ReqField& rf : kReqFields) if (rf.sTypeAvailable && rf.sType == s.sType) { isProp = rf.isProperty != 0; break; }
        if (isProp) link(propTail, &prop2, s.mem.data()); else link(featTail, &feat2, s.mem.data());
    }
    f.getFeatures2(dev, &feat2);
    f.getProps2(dev, &prop2);

    for (const ReqField& rf : kReqFields) {
        std::string label = std::string(rf.structName) + "." + rf.field;
        if (!rf.sTypeAvailable) {
            appendf(out, "  [ ?? ] %s  (not checkable in this build)", label.c_str());
            ++unknown;
            continue;
        }
        const uint8_t* base = nullptr;
        if (rf.sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) base = reinterpret_cast<const uint8_t*>(&feat2);
        else if (rf.sType == VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2) base = reinterpret_cast<const uint8_t*>(&prop2);
        else for (Slot& s : slots) if (s.sType == rf.sType) base = s.mem.data();
        unsigned long long value = 0;
        if (base) {
            if (rf.width == 8) { uint64_t v; memcpy(&v, base + rf.offset, 8); value = v; }
            else { uint32_t v; memcpy(&v, base + rf.offset, 4); value = v; }
        }
        bool ok = rf.isBool ? (value != 0) == (rf.minValue != 0) : value >= rf.minValue;
        if (rf.isBool) appendf(out, "  [%s] %s = %s  (%s)", ok ? " ok " : "MISS", label.c_str(), value ? "true" : "false", rf.capability);
        else appendf(out, "  [%s] %s = %llu (need >= %llu)  (%s)", ok ? " ok " : "MISS", label.c_str(), value, rf.minValue, rf.capability);
        if (!ok) {
            ++missing;
            r.missingItems.push_back(label);
        }
    }
    r.dxvkMissing = missing;
    r.dxvkUnknown = unknown;
    r.dxvkBaselineSatisfied = (missing == 0 && unknown == 0);
    appendf(out, "");
    if (missing == 0 && unknown == 0) appendf(out, "DXVK D3D9 baseline: SATISFIED by this driver.");
    else appendf(out, "DXVK D3D9 baseline: NOT satisfied. %d required item(s) missing, %d not checkable. DXVK needs patching or a fallback renderer for this driver.", missing, unknown);
    appendf(out, "");
    ProbeFormats(out, f, dev);

    f.destroyInstance(inst, nullptr);
    dlclose(lib);
    out += '\n';
}

}  // namespace

GpuProbeResult RunGpuProbe() {
    GpuProbeResult r;
    ProbeSystem(r.report);
    ProbeGles(r.report, r);
    ProbeVulkan(r.report, r);
    return r;
}

}  // namespace bo1
