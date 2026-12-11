#include "hwb/gpu/vulkan/vulkan_backend.h"

#include <windows.h>
#include <vulkan/vulkan.h>

#include <algorithm>
#include <cstring>
#include <format>
#include <stdexcept>

#include "hwb/core/log.h"
#include "hwb/core/strings.h"

namespace hwb {
namespace {

void check(VkResult r, const char* what) {
    if (r != VK_SUCCESS) throw std::runtime_error(std::format("{} failed (VkResult {})", what, static_cast<int>(r)));
}

#define HWB_VK_INSTANCE_FNS(X)                     \
    X(vkDestroyInstance)                           \
    X(vkEnumeratePhysicalDevices)                  \
    X(vkGetPhysicalDeviceProperties)               \
    X(vkGetPhysicalDeviceProperties2)              \
    X(vkGetPhysicalDeviceFeatures2)                \
    X(vkGetPhysicalDeviceMemoryProperties)         \
    X(vkGetPhysicalDeviceQueueFamilyProperties)    \
    X(vkEnumerateDeviceExtensionProperties)        \
    X(vkCreateDevice)                              \
    X(vkGetDeviceProcAddr)

#define HWB_VK_DEVICE_FNS(X)        \
    X(vkDestroyDevice)              \
    X(vkDeviceWaitIdle)             \
    X(vkGetDeviceQueue)             \
    X(vkCreateBuffer)               \
    X(vkDestroyBuffer)              \
    X(vkGetBufferMemoryRequirements) \
    X(vkAllocateMemory)             \
    X(vkFreeMemory)                 \
    X(vkBindBufferMemory)           \
    X(vkMapMemory)                  \
    X(vkUnmapMemory)                \
    X(vkCreateCommandPool)          \
    X(vkDestroyCommandPool)         \
    X(vkAllocateCommandBuffers)     \
    X(vkResetCommandBuffer)         \
    X(vkBeginCommandBuffer)         \
    X(vkEndCommandBuffer)           \
    X(vkCmdCopyBuffer)              \
    X(vkCmdWriteTimestamp)          \
    X(vkCmdResetQueryPool)          \
    X(vkCreateQueryPool)            \
    X(vkDestroyQueryPool)           \
    X(vkResetQueryPool)             \
    X(vkGetQueryPoolResults)        \
    X(vkQueueSubmit)                \
    X(vkCreateFence)                \
    X(vkDestroyFence)               \
    X(vkWaitForFences)              \
    X(vkResetFences)

struct InstanceFns {
#define X(name) PFN_##name name = nullptr;
    HWB_VK_INSTANCE_FNS(X)
#undef X
};

struct DeviceFns {
#define X(name) PFN_##name name = nullptr;
    HWB_VK_DEVICE_FNS(X)
#undef X
};

// Owns vulkan-1.dll and the VkInstance; shared by all devices of the backend.
struct VulkanInstance {
    HMODULE library = nullptr;
    VkInstance instance = VK_NULL_HANDLE;
    std::uint32_t apiVersion = VK_API_VERSION_1_0;
    InstanceFns fn;

    ~VulkanInstance() {
        if (instance && fn.vkDestroyInstance) fn.vkDestroyInstance(instance, nullptr);
        if (library) FreeLibrary(library);
    }
};

std::shared_ptr<VulkanInstance> createInstance() {
    auto vk = std::make_shared<VulkanInstance>();
    vk->library = LoadLibraryW(L"vulkan-1.dll");
    if (!vk->library) throw std::runtime_error("vulkan-1.dll not found (no Vulkan driver installed)");
    auto getInstanceProcAddr =
        reinterpret_cast<PFN_vkGetInstanceProcAddr>(GetProcAddress(vk->library, "vkGetInstanceProcAddr"));
    if (!getInstanceProcAddr) throw std::runtime_error("vkGetInstanceProcAddr missing from vulkan-1.dll");

    auto enumerateVersion = reinterpret_cast<PFN_vkEnumerateInstanceVersion>(
        getInstanceProcAddr(VK_NULL_HANDLE, "vkEnumerateInstanceVersion"));
    std::uint32_t loaderVersion = VK_API_VERSION_1_0;
    if (enumerateVersion) enumerateVersion(&loaderVersion);
    vk->apiVersion = std::min<std::uint32_t>(loaderVersion, VK_API_VERSION_1_2);

    auto createInstanceFn =
        reinterpret_cast<PFN_vkCreateInstance>(getInstanceProcAddr(VK_NULL_HANDLE, "vkCreateInstance"));
    if (!createInstanceFn) throw std::runtime_error("vkCreateInstance not available");

    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "hwbench";
    app.applicationVersion = 1;
    app.pEngineName = "hwbench";
    app.apiVersion = vk->apiVersion;
    VkInstanceCreateInfo ci{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    ci.pApplicationInfo = &app;
    check(createInstanceFn(&ci, nullptr, &vk->instance), "vkCreateInstance");

#define X(name) vk->fn.name = reinterpret_cast<PFN_##name>(getInstanceProcAddr(vk->instance, #name));
    HWB_VK_INSTANCE_FNS(X)
#undef X
    return vk;
}

class VulkanDevice final : public IGpuDevice {
public:
    VulkanDevice(std::shared_ptr<VulkanInstance> vk, VkPhysicalDevice phys, GpuDeviceInfo info)
        : vk_(std::move(vk)), phys_(phys), info_(std::move(info)) {
        const auto& fi = vk_->fn;
        VkPhysicalDeviceProperties props{};
        fi.vkGetPhysicalDeviceProperties(phys_, &props);
        timestampPeriodNs_ = props.limits.timestampPeriod;
        fi.vkGetPhysicalDeviceMemoryProperties(phys_, &memProps_);

        // Host query reset (Vulkan 1.2) lets us use transfer-only queues, which cannot reset queries themselves.
        bool hostQueryReset = false;
        VkPhysicalDeviceVulkan12Features features12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        if (vk_->apiVersion >= VK_API_VERSION_1_2 && props.apiVersion >= VK_API_VERSION_1_2 &&
            fi.vkGetPhysicalDeviceFeatures2) {
            VkPhysicalDeviceFeatures2 f2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2};
            f2.pNext = &features12;
            fi.vkGetPhysicalDeviceFeatures2(phys_, &f2);
            hostQueryReset = features12.hostQueryReset == VK_TRUE;
        }

        family_ = pickQueueFamily(hostQueryReset);
        const float priority = 1.0f;
        VkDeviceQueueCreateInfo qci{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
        qci.queueFamilyIndex = family_;
        qci.queueCount = 1;
        qci.pQueuePriorities = &priority;

        VkPhysicalDeviceVulkan12Features enable12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES};
        enable12.hostQueryReset = VK_TRUE;
        VkDeviceCreateInfo dci{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO};
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        if (useHostQueryReset_) dci.pNext = &enable12;
        check(fi.vkCreateDevice(phys_, &dci, nullptr, &device_), "vkCreateDevice");

#define X(name) f_.name = reinterpret_cast<PFN_##name>(fi.vkGetDeviceProcAddr(device_, #name));
        HWB_VK_DEVICE_FNS(X)
#undef X
        f_.vkGetDeviceQueue(device_, family_, 0, &queue_);

        VkCommandPoolCreateInfo pci{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
        pci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        pci.queueFamilyIndex = family_;
        check(f_.vkCreateCommandPool(device_, &pci, nullptr, &pool_), "vkCreateCommandPool");
        cmd_ = allocateCommandBuffer();
        fence_ = createFence();

        VkQueryPoolCreateInfo qpi{VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO};
        qpi.queryType = VK_QUERY_TYPE_TIMESTAMP;
        qpi.queryCount = 2;
        check(f_.vkCreateQueryPool(device_, &qpi, nullptr, &queryPool_), "vkCreateQueryPool");
    }

    ~VulkanDevice() override {
        if (!device_) return;
        f_.vkDeviceWaitIdle(device_);
        destroyStaging();
        if (queryPool_) f_.vkDestroyQueryPool(device_, queryPool_, nullptr);
        if (fence_) f_.vkDestroyFence(device_, fence_, nullptr);
        if (pool_) f_.vkDestroyCommandPool(device_, pool_, nullptr);
        f_.vkDestroyDevice(device_, nullptr);
    }

    const GpuDeviceInfo& info() const override { return info_; }

    std::vector<double> timeCopies(CopyDirection direction, std::uint64_t bytes, int iterations) override {
        Buffer src, dst;
        switch (direction) {
            case CopyDirection::HostToDevice:
                src = createBuffer(bytes, MemoryKind::Upload);
                dst = createBuffer(bytes, MemoryKind::Device);
                std::memset(src.mapped, 0x5A, bytes);
                break;
            case CopyDirection::DeviceToHost:
                src = createBuffer(bytes, MemoryKind::Device);
                dst = createBuffer(bytes, MemoryKind::Readback);
                break;
            case CopyDirection::DeviceToDevice:
                src = createBuffer(bytes, MemoryKind::Device);
                dst = createBuffer(bytes, MemoryKind::Device);
                break;
        }

        std::vector<double> seconds;
        try {
            for (int i = 0; i < iterations; ++i) {
                if (useHostQueryReset_) f_.vkResetQueryPool(device_, queryPool_, 0, 2);
                check(f_.vkResetCommandBuffer(cmd_, 0), "vkResetCommandBuffer");
                VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
                begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
                check(f_.vkBeginCommandBuffer(cmd_, &begin), "vkBeginCommandBuffer");
                if (!useHostQueryReset_) f_.vkCmdResetQueryPool(cmd_, queryPool_, 0, 2);
                f_.vkCmdWriteTimestamp(cmd_, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, queryPool_, 0);
                VkBufferCopy region{0, 0, bytes};
                f_.vkCmdCopyBuffer(cmd_, src.buffer, dst.buffer, 1, &region);
                f_.vkCmdWriteTimestamp(cmd_, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, queryPool_, 1);
                check(f_.vkEndCommandBuffer(cmd_), "vkEndCommandBuffer");
                submitAndWait(cmd_, fence_);

                std::uint64_t ts[2] = {};
                check(f_.vkGetQueryPoolResults(device_, queryPool_, 0, 2, sizeof(ts), ts, sizeof(std::uint64_t),
                                               VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT),
                      "vkGetQueryPoolResults");
                const std::uint64_t ticks = (ts[1] - ts[0]) & timestampMask_;
                seconds.push_back(static_cast<double>(ticks) * timestampPeriodNs_ * 1e-9);
            }
        } catch (...) {
            destroyBuffer(src);
            destroyBuffer(dst);
            throw;
        }
        destroyBuffer(src);
        destroyBuffer(dst);
        return seconds;
    }

    void createStaging(std::uint64_t chunkBytes, int slots) override {
        destroyStaging();
        chunk_ = chunkBytes;
        const std::uint64_t total = chunkBytes * static_cast<std::uint64_t>(slots);
        // Over-allocate so the slots can start on a 4 KiB boundary for unbuffered file I/O.
        stagingHost_ = createBuffer(total + 4096, MemoryKind::Upload);
        stagingDevice_ = createBuffer(total, MemoryKind::Device);
        const auto base = reinterpret_cast<std::uintptr_t>(stagingHost_.mapped);
        stagingAlignOffset_ = ((base + 4095) & ~std::uintptr_t{4095}) - base;
        for (int s = 0; s < slots; ++s) slots_.push_back({allocateCommandBuffer(), createFence(), false});
    }

    std::byte* stagingPointer(int slot) override {
        return static_cast<std::byte*>(stagingHost_.mapped) + stagingAlignOffset_ +
               static_cast<std::uint64_t>(slot) * chunk_;
    }

    void submitUpload(int slot, std::uint64_t bytes) override {
        waitUpload(slot);
        Slot& s = slots_[static_cast<std::size_t>(slot)];
        const std::uint64_t offset = static_cast<std::uint64_t>(slot) * chunk_;
        check(f_.vkResetCommandBuffer(s.cmd, 0), "vkResetCommandBuffer");
        VkCommandBufferBeginInfo begin{VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO};
        begin.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        check(f_.vkBeginCommandBuffer(s.cmd, &begin), "vkBeginCommandBuffer");
        VkBufferCopy region{stagingAlignOffset_ + offset, offset, bytes};
        f_.vkCmdCopyBuffer(s.cmd, stagingHost_.buffer, stagingDevice_.buffer, 1, &region);
        check(f_.vkEndCommandBuffer(s.cmd), "vkEndCommandBuffer");
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &s.cmd;
        check(f_.vkQueueSubmit(queue_, 1, &si, s.fence), "vkQueueSubmit");
        s.pending = true;
    }

    void waitUpload(int slot) override {
        const auto i = static_cast<std::size_t>(slot);
        if (i >= slots_.size() || !slots_[i].pending) return;
        check(f_.vkWaitForFences(device_, 1, &slots_[i].fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
        check(f_.vkResetFences(device_, 1, &slots_[i].fence), "vkResetFences");
        slots_[i].pending = false;
    }

    void destroyStaging() override {
        if (!slots_.empty()) f_.vkDeviceWaitIdle(device_);
        for (auto& s : slots_) f_.vkDestroyFence(device_, s.fence, nullptr);  // command buffers die with the pool
        slots_.clear();
        destroyBuffer(stagingHost_);
        destroyBuffer(stagingDevice_);
    }

private:
    enum class MemoryKind { Device, Upload, Readback };

    struct Buffer {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        void* mapped = nullptr;
    };

    struct Slot {
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        VkFence fence = VK_NULL_HANDLE;
        bool pending = false;
    };

    std::uint32_t pickQueueFamily(bool hostQueryReset) {
        std::uint32_t count = 0;
        vk_->fn.vkGetPhysicalDeviceQueueFamilyProperties(phys_, &count, nullptr);
        std::vector<VkQueueFamilyProperties> families(count);
        vk_->fn.vkGetPhysicalDeviceQueueFamilyProperties(phys_, &count, families.data());

        auto setMask = [&](std::uint32_t bits) {
            timestampMask_ = bits >= 64 ? ~std::uint64_t{0} : ((std::uint64_t{1} << bits) - 1);
        };
        // 1) dedicated transfer (DMA) queue with timestamps, 2) any graphics/compute queue with timestamps.
        if (hostQueryReset) {
            for (std::uint32_t i = 0; i < count; ++i) {
                const auto f = families[i].queueFlags;
                if ((f & VK_QUEUE_TRANSFER_BIT) && !(f & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) &&
                    families[i].timestampValidBits > 0) {
                    useHostQueryReset_ = true;
                    setMask(families[i].timestampValidBits);
                    return i;
                }
            }
        }
        for (std::uint32_t i = 0; i < count; ++i) {
            if ((families[i].queueFlags & (VK_QUEUE_GRAPHICS_BIT | VK_QUEUE_COMPUTE_BIT)) &&
                families[i].timestampValidBits > 0) {
                setMask(families[i].timestampValidBits);
                return i;
            }
        }
        throw std::runtime_error("no Vulkan queue family supports timestamps");
    }

    std::uint32_t findMemoryType(std::uint32_t typeBits, MemoryKind kind) const {
        int bestScore = -1;
        std::uint32_t best = 0;
        for (std::uint32_t i = 0; i < memProps_.memoryTypeCount; ++i) {
            if (!(typeBits & (1u << i))) continue;
            const auto flags = memProps_.memoryTypes[i].propertyFlags;
            const bool deviceLocal = flags & VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT;
            const bool hostVisible = flags & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT;
            const bool coherent = flags & VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
            const bool cached = flags & VK_MEMORY_PROPERTY_HOST_CACHED_BIT;
            int score = -1;
            if (kind == MemoryKind::Device) {
                if (deviceLocal) score = hostVisible ? 1 : 2;
            } else if (hostVisible && coherent) {
                // Prefer system RAM (not device-local / ReBAR) so the copy really crosses the bus.
                score = deviceLocal ? 1 : 3;
                if (kind == MemoryKind::Readback && cached) score += 1;
            }
            if (score > bestScore) {
                bestScore = score;
                best = i;
            }
        }
        if (bestScore < 0) throw std::runtime_error("no suitable Vulkan memory type");
        return best;
    }

    Buffer createBuffer(std::uint64_t bytes, MemoryKind kind) {
        Buffer b;
        VkBufferCreateInfo bi{VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
        bi.size = bytes;
        bi.usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
        bi.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        check(f_.vkCreateBuffer(device_, &bi, nullptr, &b.buffer), "vkCreateBuffer");
        VkMemoryRequirements req{};
        f_.vkGetBufferMemoryRequirements(device_, b.buffer, &req);
        VkMemoryAllocateInfo ai{VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO};
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = findMemoryType(req.memoryTypeBits, kind);
        const VkResult r = f_.vkAllocateMemory(device_, &ai, nullptr, &b.memory);
        if (r != VK_SUCCESS) {
            f_.vkDestroyBuffer(device_, b.buffer, nullptr);
            check(r, "vkAllocateMemory");
        }
        check(f_.vkBindBufferMemory(device_, b.buffer, b.memory, 0), "vkBindBufferMemory");
        if (kind != MemoryKind::Device) check(f_.vkMapMemory(device_, b.memory, 0, VK_WHOLE_SIZE, 0, &b.mapped), "vkMapMemory");
        return b;
    }

    void destroyBuffer(Buffer& b) {
        if (b.mapped) f_.vkUnmapMemory(device_, b.memory);
        if (b.buffer) f_.vkDestroyBuffer(device_, b.buffer, nullptr);
        if (b.memory) f_.vkFreeMemory(device_, b.memory, nullptr);
        b = {};
    }

    VkCommandBuffer allocateCommandBuffer() {
        VkCommandBufferAllocateInfo ai{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
        ai.commandPool = pool_;
        ai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        ai.commandBufferCount = 1;
        VkCommandBuffer cmd = VK_NULL_HANDLE;
        check(f_.vkAllocateCommandBuffers(device_, &ai, &cmd), "vkAllocateCommandBuffers");
        return cmd;
    }

    VkFence createFence() {
        VkFenceCreateInfo fci{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
        VkFence fence = VK_NULL_HANDLE;
        check(f_.vkCreateFence(device_, &fci, nullptr, &fence), "vkCreateFence");
        return fence;
    }

    void submitAndWait(VkCommandBuffer cmd, VkFence fence) {
        VkSubmitInfo si{VK_STRUCTURE_TYPE_SUBMIT_INFO};
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cmd;
        check(f_.vkQueueSubmit(queue_, 1, &si, fence), "vkQueueSubmit");
        check(f_.vkWaitForFences(device_, 1, &fence, VK_TRUE, UINT64_MAX), "vkWaitForFences");
        check(f_.vkResetFences(device_, 1, &fence), "vkResetFences");
    }

    std::shared_ptr<VulkanInstance> vk_;
    VkPhysicalDevice phys_;
    GpuDeviceInfo info_;
    VkPhysicalDeviceMemoryProperties memProps_{};
    DeviceFns f_;
    VkDevice device_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    std::uint32_t family_ = 0;
    bool useHostQueryReset_ = false;
    float timestampPeriodNs_ = 1.0f;
    std::uint64_t timestampMask_ = ~std::uint64_t{0};
    VkCommandPool pool_ = VK_NULL_HANDLE;
    VkCommandBuffer cmd_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    VkQueryPool queryPool_ = VK_NULL_HANDLE;

    Buffer stagingHost_;
    Buffer stagingDevice_;
    std::uint64_t stagingAlignOffset_ = 0;
    std::uint64_t chunk_ = 0;
    std::vector<Slot> slots_;
};

class VulkanBackend final : public IGpuBackend {
public:
    GpuApi api() const override { return GpuApi::Vulkan; }

    std::vector<std::unique_ptr<IGpuDevice>> enumerate() override {
        auto vk = createInstance();
        std::uint32_t count = 0;
        check(vk->fn.vkEnumeratePhysicalDevices(vk->instance, &count, nullptr), "vkEnumeratePhysicalDevices");
        std::vector<VkPhysicalDevice> physicals(count);
        check(vk->fn.vkEnumeratePhysicalDevices(vk->instance, &count, physicals.data()), "vkEnumeratePhysicalDevices");

        std::vector<std::unique_ptr<IGpuDevice>> devices;
        for (VkPhysicalDevice phys : physicals) {
            VkPhysicalDeviceProperties props{};
            vk->fn.vkGetPhysicalDeviceProperties(phys, &props);
            if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU) continue;  // software rasterizers

            GpuDeviceInfo info;
            info.name = trim(props.deviceName);
            info.api = GpuApi::Vulkan;
            info.vendorId = props.vendorID;
            info.deviceId = props.deviceID;
            info.integrated = props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU;
            info.pciBus = pciBus(*vk, phys);

            VkPhysicalDeviceMemoryProperties mem{};
            vk->fn.vkGetPhysicalDeviceMemoryProperties(phys, &mem);
            if (!info.integrated)
                for (std::uint32_t h = 0; h < mem.memoryHeapCount; ++h)
                    if (mem.memoryHeaps[h].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)
                        info.dedicatedVramBytes = std::max<std::uint64_t>(info.dedicatedVramBytes, mem.memoryHeaps[h].size);

            try {
                devices.push_back(std::make_unique<VulkanDevice>(vk, phys, std::move(info)));
            } catch (const std::exception& e) {
                logWarn(std::format("Vulkan: {}: {}", trim(props.deviceName), e.what()));
            }
        }
        return devices;
    }

private:
    static std::optional<std::uint32_t> pciBus(const VulkanInstance& vk, VkPhysicalDevice phys) {
        if (!vk.fn.vkGetPhysicalDeviceProperties2 || vk.apiVersion < VK_API_VERSION_1_1) return std::nullopt;
        std::uint32_t count = 0;
        vk.fn.vkEnumerateDeviceExtensionProperties(phys, nullptr, &count, nullptr);
        std::vector<VkExtensionProperties> exts(count);
        vk.fn.vkEnumerateDeviceExtensionProperties(phys, nullptr, &count, exts.data());
        const bool supported = std::any_of(exts.begin(), exts.end(), [](const VkExtensionProperties& e) {
            return std::strcmp(e.extensionName, VK_EXT_PCI_BUS_INFO_EXTENSION_NAME) == 0;
        });
        if (!supported) return std::nullopt;
        VkPhysicalDevicePCIBusInfoPropertiesEXT pci{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PCI_BUS_INFO_PROPERTIES_EXT};
        VkPhysicalDeviceProperties2 p2{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2};
        p2.pNext = &pci;
        vk.fn.vkGetPhysicalDeviceProperties2(phys, &p2);
        return pci.pciBus;
    }
};

}  // namespace

std::unique_ptr<IGpuBackend> createVulkanBackend() { return std::make_unique<VulkanBackend>(); }

}  // namespace hwb
