#include "hwb/gpu/d3d12/d3d12_backend.h"

#include <windows.h>
#include <d3d12.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

#include <cstring>
#include <format>
#include <stdexcept>

#include "hwb/core/log.h"
#include "hwb/core/strings.h"

namespace hwb {
namespace {

using Microsoft::WRL::ComPtr;

void check(HRESULT hr, const char* what) {
    if (FAILED(hr)) throw std::runtime_error(std::format("{} failed (HRESULT 0x{:08X})", what, static_cast<unsigned>(hr)));
}

class D3D12Device final : public IGpuDevice {
public:
    D3D12Device(ComPtr<ID3D12Device> device, GpuDeviceInfo info) : device_(std::move(device)), info_(std::move(info)) {
        D3D12_FEATURE_DATA_D3D12_OPTIONS3 options3{};
        const bool copyTimestamps =
            SUCCEEDED(device_->CheckFeatureSupport(D3D12_FEATURE_D3D12_OPTIONS3, &options3, sizeof(options3))) &&
            options3.CopyQueueTimestampQueriesSupported;
        listType_ = copyTimestamps ? D3D12_COMMAND_LIST_TYPE_COPY : D3D12_COMMAND_LIST_TYPE_DIRECT;
        queryType_ = copyTimestamps ? D3D12_QUERY_HEAP_TYPE_COPY_QUEUE_TIMESTAMP : D3D12_QUERY_HEAP_TYPE_TIMESTAMP;

        D3D12_COMMAND_QUEUE_DESC qd{};
        qd.Type = listType_;
        check(device_->CreateCommandQueue(&qd, IID_PPV_ARGS(&queue_)), "CreateCommandQueue");
        check(queue_->GetTimestampFrequency(&timestampFrequency_), "GetTimestampFrequency");
        check(device_->CreateFence(0, D3D12_FENCE_FLAG_NONE, IID_PPV_ARGS(&fence_)), "CreateFence");
        event_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!event_) throw std::runtime_error("CreateEvent failed");
    }

    ~D3D12Device() override {
        destroyStaging();
        if (event_) CloseHandle(event_);
    }

    const GpuDeviceInfo& info() const override { return info_; }

    std::vector<double> timeCopies(CopyDirection direction, std::uint64_t bytes, int iterations) override {
        ComPtr<ID3D12Resource> src, dst;
        switch (direction) {
            case CopyDirection::HostToDevice:
                src = createBuffer(D3D12_HEAP_TYPE_UPLOAD, bytes, D3D12_RESOURCE_STATE_GENERIC_READ);
                dst = createBuffer(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_STATE_COMMON);
                fillUpload(src.Get(), bytes);
                break;
            case CopyDirection::DeviceToHost:
                src = createBuffer(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_STATE_COMMON);
                dst = createBuffer(D3D12_HEAP_TYPE_READBACK, bytes, D3D12_RESOURCE_STATE_COPY_DEST);
                break;
            case CopyDirection::DeviceToDevice:
                src = createBuffer(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_STATE_COMMON);
                dst = createBuffer(D3D12_HEAP_TYPE_DEFAULT, bytes, D3D12_RESOURCE_STATE_COMMON);
                break;
        }

        D3D12_QUERY_HEAP_DESC qhd{};
        qhd.Type = queryType_;
        qhd.Count = 2;
        ComPtr<ID3D12QueryHeap> queryHeap;
        check(device_->CreateQueryHeap(&qhd, IID_PPV_ARGS(&queryHeap)), "CreateQueryHeap");
        ComPtr<ID3D12Resource> timestamps =
            createBuffer(D3D12_HEAP_TYPE_READBACK, 2 * sizeof(std::uint64_t), D3D12_RESOURCE_STATE_COPY_DEST);

        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        check(device_->CreateCommandAllocator(listType_, IID_PPV_ARGS(&allocator)), "CreateCommandAllocator");
        check(device_->CreateCommandList(0, listType_, allocator.Get(), nullptr, IID_PPV_ARGS(&list)),
              "CreateCommandList");
        check(list->Close(), "Close");

        std::vector<double> seconds;
        for (int i = 0; i < iterations; ++i) {
            // One submission per copy: buffers in COMMON state are implicitly promoted for the copy
            // and decay back at the end of each ExecuteCommandLists, so no barriers are needed.
            check(allocator->Reset(), "CommandAllocator::Reset");
            check(list->Reset(allocator.Get(), nullptr), "CommandList::Reset");
            list->EndQuery(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0);
            list->CopyBufferRegion(dst.Get(), 0, src.Get(), 0, bytes);
            list->EndQuery(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 1);
            list->ResolveQueryData(queryHeap.Get(), D3D12_QUERY_TYPE_TIMESTAMP, 0, 2, timestamps.Get(), 0);
            check(list->Close(), "Close");
            execute(list.Get());
            waitIdle();

            std::uint64_t* ts = nullptr;
            D3D12_RANGE readRange{0, 2 * sizeof(std::uint64_t)};
            check(timestamps->Map(0, &readRange, reinterpret_cast<void**>(&ts)), "Map(timestamps)");
            const std::uint64_t ticks = ts[1] - ts[0];
            D3D12_RANGE noWrite{0, 0};
            timestamps->Unmap(0, &noWrite);
            seconds.push_back(static_cast<double>(ticks) / static_cast<double>(timestampFrequency_));
        }
        return seconds;
    }

    void createStaging(std::uint64_t chunkBytes, int slots) override {
        destroyStaging();
        stagingChunk_ = chunkBytes;
        const std::uint64_t total = chunkBytes * static_cast<std::uint64_t>(slots);
        stagingUpload_ = createBuffer(D3D12_HEAP_TYPE_UPLOAD, total, D3D12_RESOURCE_STATE_GENERIC_READ);
        stagingDevice_ = createBuffer(D3D12_HEAP_TYPE_DEFAULT, total, D3D12_RESOURCE_STATE_COMMON);
        D3D12_RANGE noRead{0, 0};
        check(stagingUpload_->Map(0, &noRead, reinterpret_cast<void**>(&stagingPtr_)), "Map(staging)");
        for (int s = 0; s < slots; ++s) {
            Slot slot;
            check(device_->CreateCommandAllocator(listType_, IID_PPV_ARGS(&slot.allocator)), "CreateCommandAllocator");
            check(device_->CreateCommandList(0, listType_, slot.allocator.Get(), nullptr, IID_PPV_ARGS(&slot.list)),
                  "CreateCommandList");
            check(slot.list->Close(), "Close");
            slots_.push_back(std::move(slot));
        }
    }

    std::byte* stagingPointer(int slot) override {
        return stagingPtr_ + static_cast<std::uint64_t>(slot) * stagingChunk_;  // upload heaps are 64 KiB aligned
    }

    void submitUpload(int slot, std::uint64_t bytes) override {
        waitUpload(slot);
        Slot& s = slots_[static_cast<std::size_t>(slot)];
        const std::uint64_t offset = static_cast<std::uint64_t>(slot) * stagingChunk_;
        check(s.allocator->Reset(), "CommandAllocator::Reset");
        check(s.list->Reset(s.allocator.Get(), nullptr), "CommandList::Reset");
        s.list->CopyBufferRegion(stagingDevice_.Get(), offset, stagingUpload_.Get(), offset, bytes);
        check(s.list->Close(), "Close");
        execute(s.list.Get());
        s.fenceValue = signal();
    }

    void waitUpload(int slot) override {
        if (slot < 0 || static_cast<std::size_t>(slot) >= slots_.size()) return;
        waitFor(slots_[static_cast<std::size_t>(slot)].fenceValue);
    }

    void destroyStaging() override {
        if (!slots_.empty()) waitIdle();
        slots_.clear();
        if (stagingUpload_ && stagingPtr_) stagingUpload_->Unmap(0, nullptr);
        stagingPtr_ = nullptr;
        stagingUpload_.Reset();
        stagingDevice_.Reset();
    }

private:
    struct Slot {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12GraphicsCommandList> list;
        std::uint64_t fenceValue = 0;
    };

    ComPtr<ID3D12Resource> createBuffer(D3D12_HEAP_TYPE heap, std::uint64_t bytes, D3D12_RESOURCE_STATES state) {
        D3D12_HEAP_PROPERTIES hp{};
        hp.Type = heap;
        D3D12_RESOURCE_DESC rd{};
        rd.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
        rd.Width = bytes;
        rd.Height = 1;
        rd.DepthOrArraySize = 1;
        rd.MipLevels = 1;
        rd.Format = DXGI_FORMAT_UNKNOWN;
        rd.SampleDesc.Count = 1;
        rd.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
        ComPtr<ID3D12Resource> resource;
        check(device_->CreateCommittedResource(&hp, D3D12_HEAP_FLAG_NONE, &rd, state, nullptr, IID_PPV_ARGS(&resource)),
              "CreateCommittedResource");
        return resource;
    }

    static void fillUpload(ID3D12Resource* buffer, std::uint64_t bytes) {
        void* p = nullptr;
        D3D12_RANGE noRead{0, 0};
        check(buffer->Map(0, &noRead, &p), "Map(upload)");
        std::memset(p, 0x5A, bytes);
        buffer->Unmap(0, nullptr);
    }

    void execute(ID3D12GraphicsCommandList* list) {
        ID3D12CommandList* lists[] = {list};
        queue_->ExecuteCommandLists(1, lists);
    }

    std::uint64_t signal() {
        check(queue_->Signal(fence_.Get(), ++fenceValue_), "Signal");
        return fenceValue_;
    }

    void waitFor(std::uint64_t value) {
        if (value == 0 || fence_->GetCompletedValue() >= value) return;
        check(fence_->SetEventOnCompletion(value, event_), "SetEventOnCompletion");
        WaitForSingleObject(event_, INFINITE);
    }

    void waitIdle() { waitFor(signal()); }

    ComPtr<ID3D12Device> device_;
    GpuDeviceInfo info_;
    D3D12_COMMAND_LIST_TYPE listType_ = D3D12_COMMAND_LIST_TYPE_COPY;
    D3D12_QUERY_HEAP_TYPE queryType_ = D3D12_QUERY_HEAP_TYPE_COPY_QUEUE_TIMESTAMP;
    ComPtr<ID3D12CommandQueue> queue_;
    ComPtr<ID3D12Fence> fence_;
    std::uint64_t fenceValue_ = 0;
    std::uint64_t timestampFrequency_ = 1;
    HANDLE event_ = nullptr;

    ComPtr<ID3D12Resource> stagingUpload_;
    ComPtr<ID3D12Resource> stagingDevice_;
    std::byte* stagingPtr_ = nullptr;
    std::uint64_t stagingChunk_ = 0;
    std::vector<Slot> slots_;
};

class D3D12Backend final : public IGpuBackend {
public:
    GpuApi api() const override { return GpuApi::D3D12; }

    std::vector<std::unique_ptr<IGpuDevice>> enumerate() override {
        ComPtr<IDXGIFactory1> factory;
        check(CreateDXGIFactory1(IID_PPV_ARGS(&factory)), "CreateDXGIFactory1");

        std::vector<std::unique_ptr<IGpuDevice>> devices;
        ComPtr<IDXGIAdapter1> adapter;
        for (UINT i = 0; factory->EnumAdapters1(i, &adapter) != DXGI_ERROR_NOT_FOUND; ++i) {
            DXGI_ADAPTER_DESC1 desc{};
            adapter->GetDesc1(&desc);
            if (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) continue;  // skip WARP / Basic Render Driver

            ComPtr<ID3D12Device> device;
            if (FAILED(D3D12CreateDevice(adapter.Get(), D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(&device)))) {
                logWarn(std::format("D3D12: cannot create a device on {}", toUtf8(desc.Description)));
                continue;
            }

            GpuDeviceInfo info;
            info.name = trim(toUtf8(desc.Description));
            info.api = GpuApi::D3D12;
            info.vendorId = desc.VendorId;
            info.deviceId = desc.DeviceId;
            info.dedicatedVramBytes = desc.DedicatedVideoMemory;
            D3D12_FEATURE_DATA_ARCHITECTURE arch{};
            if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_ARCHITECTURE, &arch, sizeof(arch))))
                info.integrated = arch.UMA;

            try {
                devices.push_back(std::make_unique<D3D12Device>(std::move(device), std::move(info)));
            } catch (const std::exception& e) {
                logWarn(std::format("D3D12: {}", e.what()));
            }
        }
        return devices;
    }
};

}  // namespace

std::unique_ptr<IGpuBackend> createD3D12Backend() { return std::make_unique<D3D12Backend>(); }

}  // namespace hwb
