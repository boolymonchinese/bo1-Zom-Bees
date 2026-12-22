// GPU / Vulkan capability probe.
//
// Produces a plain-text report about the phone's GPU stack and, importantly, checks the Vulkan driver against the exact
// requirements of the D3D9->Vulkan translation layer (DXVK) that the port uses for the renderer. Nothing here is
// assumed about the Mali-G720: every line of the report comes from the device's own driver.
#pragma once

#include <string>
#include <vector>

namespace bo1 {

struct GpuProbeResult {
    bool eglOk = false;
    bool gles3Ok = false;
    bool vulkanLoaded = false;
    bool vulkanDeviceFound = false;
    bool dxvkBaselineSatisfied = false;   // all required extensions/features/limits present
    int dxvkMissing = 0;                  // required items that are absent
    int dxvkUnknown = 0;                  // required items this build could not check
    std::string vulkanDeviceName;
    std::string glRenderer;
    std::vector<std::string> missingItems;
    std::string report;                   // full multi-line text
};

// Safe to call from any thread, takes a few hundred ms, and creates (then destroys) its own EGL / Vulkan objects.
GpuProbeResult RunGpuProbe();

}  // namespace bo1
