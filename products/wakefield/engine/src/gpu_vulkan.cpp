// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Linux Vulkan 1.1+ GPU compute backend for Wakefield using dynamic libvulkan.so.1 loading
// (never fails plugin load on headless/minimal systems; falls back cleanly to CPU reference).
#include "wk/gpu_backend.h"
#include "wavefield_spv.h"

#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#include <dlfcn.h>

#include <algorithm>
#include <chrono>
#include <cstring>
#include <vector>

namespace wk {

namespace {

struct VkFns {
    void* lib = nullptr;
    PFN_vkGetInstanceProcAddr getInstanceProcAddr = nullptr;
    PFN_vkCreateInstance createInstance = nullptr;
    PFN_vkDestroyInstance destroyInstance = nullptr;
    PFN_vkEnumeratePhysicalDevices enumeratePhysicalDevices = nullptr;
    PFN_vkGetPhysicalDeviceProperties getPhysicalDeviceProperties = nullptr;
    PFN_vkGetPhysicalDeviceQueueFamilyProperties getPhysicalDeviceQueueFamilyProperties = nullptr;
    PFN_vkGetPhysicalDeviceMemoryProperties getPhysicalDeviceMemoryProperties = nullptr;
    PFN_vkCreateDevice createDevice = nullptr;
    PFN_vkDestroyDevice destroyDevice = nullptr;
    PFN_vkGetDeviceQueue getDeviceQueue = nullptr;
    PFN_vkDeviceWaitIdle deviceWaitIdle = nullptr;
    PFN_vkCreateBuffer createBuffer = nullptr;
    PFN_vkDestroyBuffer destroyBuffer = nullptr;
    PFN_vkGetBufferMemoryRequirements getBufferMemoryRequirements = nullptr;
    PFN_vkAllocateMemory allocateMemory = nullptr;
    PFN_vkFreeMemory freeMemory = nullptr;
    PFN_vkBindBufferMemory bindBufferMemory = nullptr;
    PFN_vkMapMemory mapMemory = nullptr;
    PFN_vkUnmapMemory unmapMemory = nullptr;
    PFN_vkCreateDescriptorSetLayout createDescriptorSetLayout = nullptr;
    PFN_vkDestroyDescriptorSetLayout destroyDescriptorSetLayout = nullptr;
    PFN_vkCreatePipelineLayout createPipelineLayout = nullptr;
    PFN_vkDestroyPipelineLayout destroyPipelineLayout = nullptr;
    PFN_vkCreateShaderModule createShaderModule = nullptr;
    PFN_vkDestroyShaderModule destroyShaderModule = nullptr;
    PFN_vkCreateComputePipelines createComputePipelines = nullptr;
    PFN_vkDestroyPipeline destroyPipeline = nullptr;
    PFN_vkCreateDescriptorPool createDescriptorPool = nullptr;
    PFN_vkDestroyDescriptorPool destroyDescriptorPool = nullptr;
    PFN_vkAllocateDescriptorSets allocateDescriptorSets = nullptr;
    PFN_vkUpdateDescriptorSets updateDescriptorSets = nullptr;
    PFN_vkCreateCommandPool createCommandPool = nullptr;
    PFN_vkDestroyCommandPool destroyCommandPool = nullptr;
    PFN_vkAllocateCommandBuffers allocateCommandBuffers = nullptr;
    PFN_vkResetCommandBuffer resetCommandBuffer = nullptr;
    PFN_vkBeginCommandBuffer beginCommandBuffer = nullptr;
    PFN_vkEndCommandBuffer endCommandBuffer = nullptr;
    PFN_vkCmdBindPipeline cmdBindPipeline = nullptr;
    PFN_vkCmdBindDescriptorSets cmdBindDescriptorSets = nullptr;
    PFN_vkCmdPushConstants cmdPushConstants = nullptr;
    PFN_vkCmdDispatch cmdDispatch = nullptr;
    PFN_vkCmdPipelineBarrier cmdPipelineBarrier = nullptr;
    PFN_vkCreateFence createFence = nullptr;
    PFN_vkDestroyFence destroyFence = nullptr;
    PFN_vkResetFences resetFences = nullptr;
    PFN_vkWaitForFences waitForFences = nullptr;
    PFN_vkQueueSubmit queueSubmit = nullptr;

    bool loadBase() {
        lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib)
            return false;
        getInstanceProcAddr = reinterpret_cast<PFN_vkGetInstanceProcAddr>(dlsym(lib, "vkGetInstanceProcAddr"));
        if (!getInstanceProcAddr)
            return false;
        createInstance = reinterpret_cast<PFN_vkCreateInstance>(getInstanceProcAddr(nullptr, "vkCreateInstance"));
        return createInstance != nullptr;
    }

    template <typename Fn> bool loadInst(VkInstance inst, const char* sym, Fn& dst) {
        dst = reinterpret_cast<Fn>(getInstanceProcAddr(inst, sym));
        return dst != nullptr;
    }

    bool loadAll(VkInstance inst) {
        return loadInst(inst, "vkDestroyInstance", destroyInstance) &&
               loadInst(inst, "vkEnumeratePhysicalDevices", enumeratePhysicalDevices) &&
               loadInst(inst, "vkGetPhysicalDeviceProperties", getPhysicalDeviceProperties) &&
               loadInst(inst, "vkGetPhysicalDeviceQueueFamilyProperties", getPhysicalDeviceQueueFamilyProperties) &&
               loadInst(inst, "vkGetPhysicalDeviceMemoryProperties", getPhysicalDeviceMemoryProperties) &&
               loadInst(inst, "vkCreateDevice", createDevice) && loadInst(inst, "vkDestroyDevice", destroyDevice) &&
               loadInst(inst, "vkGetDeviceQueue", getDeviceQueue) &&
               loadInst(inst, "vkDeviceWaitIdle", deviceWaitIdle) && loadInst(inst, "vkCreateBuffer", createBuffer) &&
               loadInst(inst, "vkDestroyBuffer", destroyBuffer) &&
               loadInst(inst, "vkGetBufferMemoryRequirements", getBufferMemoryRequirements) &&
               loadInst(inst, "vkAllocateMemory", allocateMemory) && loadInst(inst, "vkFreeMemory", freeMemory) &&
               loadInst(inst, "vkBindBufferMemory", bindBufferMemory) && loadInst(inst, "vkMapMemory", mapMemory) &&
               loadInst(inst, "vkUnmapMemory", unmapMemory) &&
               loadInst(inst, "vkCreateDescriptorSetLayout", createDescriptorSetLayout) &&
               loadInst(inst, "vkDestroyDescriptorSetLayout", destroyDescriptorSetLayout) &&
               loadInst(inst, "vkCreatePipelineLayout", createPipelineLayout) &&
               loadInst(inst, "vkDestroyPipelineLayout", destroyPipelineLayout) &&
               loadInst(inst, "vkCreateShaderModule", createShaderModule) &&
               loadInst(inst, "vkDestroyShaderModule", destroyShaderModule) &&
               loadInst(inst, "vkCreateComputePipelines", createComputePipelines) &&
               loadInst(inst, "vkDestroyPipeline", destroyPipeline) &&
               loadInst(inst, "vkCreateDescriptorPool", createDescriptorPool) &&
               loadInst(inst, "vkDestroyDescriptorPool", destroyDescriptorPool) &&
               loadInst(inst, "vkAllocateDescriptorSets", allocateDescriptorSets) &&
               loadInst(inst, "vkUpdateDescriptorSets", updateDescriptorSets) &&
               loadInst(inst, "vkCreateCommandPool", createCommandPool) &&
               loadInst(inst, "vkDestroyCommandPool", destroyCommandPool) &&
               loadInst(inst, "vkAllocateCommandBuffers", allocateCommandBuffers) &&
               loadInst(inst, "vkResetCommandBuffer", resetCommandBuffer) &&
               loadInst(inst, "vkBeginCommandBuffer", beginCommandBuffer) &&
               loadInst(inst, "vkEndCommandBuffer", endCommandBuffer) &&
               loadInst(inst, "vkCmdBindPipeline", cmdBindPipeline) &&
               loadInst(inst, "vkCmdBindDescriptorSets", cmdBindDescriptorSets) &&
               loadInst(inst, "vkCmdPushConstants", cmdPushConstants) && loadInst(inst, "vkCmdDispatch", cmdDispatch) &&
               loadInst(inst, "vkCmdPipelineBarrier", cmdPipelineBarrier) &&
               loadInst(inst, "vkCreateFence", createFence) && loadInst(inst, "vkDestroyFence", destroyFence) &&
               loadInst(inst, "vkResetFences", resetFences) && loadInst(inst, "vkWaitForFences", waitForFences) &&
               loadInst(inst, "vkQueueSubmit", queueSubmit);
    }

    ~VkFns() {
        if (lib)
            dlclose(lib);
    }
};

struct VkBuf {
    VkBuffer buf = VK_NULL_HANDLE;
    VkDeviceMemory mem = VK_NULL_HANDLE;
    void* mapped = nullptr;
    VkDeviceSize size = 0;
};

class VulkanComputeBackend final : public GpuComputeBackend {
  public:
    VulkanComputeBackend() {
        if (!vk_.loadBase())
            return;
        VkApplicationInfo app{};
        app.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO;
        app.pApplicationName = "Wakefield";
        app.apiVersion = VK_API_VERSION_1_1;
        VkInstanceCreateInfo ici{};
        ici.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
        ici.pApplicationInfo = &app;
        if (vk_.createInstance(&ici, nullptr, &inst_) != VK_SUCCESS)
            return;
        if (!vk_.loadAll(inst_))
            return;

        uint32_t devCnt = 0;
        vk_.enumeratePhysicalDevices(inst_, &devCnt, nullptr);
        if (devCnt == 0)
            return;
        std::vector<VkPhysicalDevice> devs(devCnt);
        vk_.enumeratePhysicalDevices(inst_, &devCnt, devs.data());

        int bestScore = -1;
        for (auto d : devs) {
            VkPhysicalDeviceProperties props{};
            vk_.getPhysicalDeviceProperties(d, &props);
            uint32_t qc = 0;
            vk_.getPhysicalDeviceQueueFamilyProperties(d, &qc, nullptr);
            std::vector<VkQueueFamilyProperties> qps(qc);
            vk_.getPhysicalDeviceQueueFamilyProperties(d, &qc, qps.data());
            int qf = -1;
            for (uint32_t i = 0; i < qc; ++i) {
                if (qps[i].queueFlags & VK_QUEUE_COMPUTE_BIT) {
                    qf = static_cast<int>(i);
                    break;
                }
            }
            if (qf < 0)
                continue;
            int sc = 0;
            if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU)
                sc = 300;
            else if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU)
                sc = 200;
            else
                sc = 10; // Prefer real hardware GPUs over llvmpipe software ICD
            if (sc > bestScore) {
                bestScore = sc;
                phys_ = d;
                qFamily_ = static_cast<uint32_t>(qf);
                name_ = props.deviceName;
                hardware_ = (sc >= 200);
            }
        }
        // On software-only Linux CI runners, let CPU reference handle it directly (faster than llvmpipe!).
        if (!phys_ || !hardware_)
            return;

        float prio = 1.0f;
        VkDeviceQueueCreateInfo qci{};
        qci.sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO;
        qci.queueFamilyIndex = qFamily_;
        qci.queueCount = 1;
        qci.pQueuePriorities = &prio;
        VkDeviceCreateInfo dci{};
        dci.sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO;
        dci.queueCreateInfoCount = 1;
        dci.pQueueCreateInfos = &qci;
        if (vk_.createDevice(phys_, &dci, nullptr, &dev_) != VK_SUCCESS)
            return;
        vk_.getDeviceQueue(dev_, qFamily_, 0, &queue_);

        VkDescriptorSetLayoutBinding bindings[6]{};
        for (uint32_t i = 0; i < 6; ++i) {
            bindings[i].binding = i;
            bindings[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            bindings[i].descriptorCount = 1;
            bindings[i].stageFlags = VK_SHADER_STAGE_COMPUTE_BIT;
        }
        VkDescriptorSetLayoutCreateInfo dslci{};
        dslci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO;
        dslci.bindingCount = 6;
        dslci.pBindings = bindings;
        if (vk_.createDescriptorSetLayout(dev_, &dslci, nullptr, &dsl_) != VK_SUCCESS)
            return;

        VkPushConstantRange pcr{VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(DispatchConstants)};
        VkPipelineLayoutCreateInfo plci{};
        plci.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO;
        plci.setLayoutCount = 1;
        plci.pSetLayouts = &dsl_;
        plci.pushConstantRangeCount = 1;
        plci.pPushConstantRanges = &pcr;
        if (vk_.createPipelineLayout(dev_, &plci, nullptr, &pl_) != VK_SUCCESS)
            return;

        VkShaderModuleCreateInfo smci{};
        smci.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO;
        smci.codeSize = sizeof(kWavefieldSpv);
        smci.pCode = kWavefieldSpv;
        if (vk_.createShaderModule(dev_, &smci, nullptr, &sm_) != VK_SUCCESS)
            return;

        VkComputePipelineCreateInfo pci{};
        pci.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO;
        pci.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
        pci.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
        pci.stage.module = sm_;
        pci.stage.pName = "main";
        pci.layout = pl_;
        if (vk_.createComputePipelines(dev_, VK_NULL_HANDLE, 1, &pci, nullptr, &pipe_) != VK_SUCCESS)
            return;

        VkCommandPoolCreateInfo cpci{};
        cpci.sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO;
        cpci.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
        cpci.queueFamilyIndex = qFamily_;
        if (vk_.createCommandPool(dev_, &cpci, nullptr, &cpool_) != VK_SUCCESS)
            return;
        VkCommandBufferAllocateInfo cbai{};
        cbai.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO;
        cbai.commandPool = cpool_;
        cbai.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
        cbai.commandBufferCount = 1;
        if (vk_.allocateCommandBuffers(dev_, &cbai, &cbuf_) != VK_SUCCESS)
            return;

        VkFenceCreateInfo fci{};
        fci.sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO;
        if (vk_.createFence(dev_, &fci, nullptr, &fence_) != VK_SUCCESS)
            return;
        valid_ = true;
    }

    ~VulkanComputeBackend() override {
        if (dev_) {
            vk_.deviceWaitIdle(dev_);
            freeBuffers();
            if (fence_)
                vk_.destroyFence(dev_, fence_, nullptr);
            if (cpool_)
                vk_.destroyCommandPool(dev_, cpool_, nullptr);
            if (pipe_)
                vk_.destroyPipeline(dev_, pipe_, nullptr);
            if (sm_)
                vk_.destroyShaderModule(dev_, sm_, nullptr);
            if (pl_)
                vk_.destroyPipelineLayout(dev_, pl_, nullptr);
            if (dsl_)
                vk_.destroyDescriptorSetLayout(dev_, dsl_, nullptr);
            vk_.destroyDevice(dev_, nullptr);
        }
        if (inst_)
            vk_.destroyInstance(inst_, nullptr);
    }

    bool isValid() const noexcept { return valid_; }

    bool prepare(int gridN, int maxBatch) override {
        if (!valid_)
            return false;
        const int clampedN = std::clamp(gridN, 32, 256);
        const int clampedBatch = std::max(1, maxBatch);
        if (clampedN == gridN_ && clampedBatch <= maxBatch_ && u_[0].buf != VK_NULL_HANDLE) {
            vk_.deviceWaitIdle(dev_);
            clear();
            return true;
        }
        vk_.deviceWaitIdle(dev_);
        freeBuffers();
        gridN_ = clampedN;
        maxBatch_ = clampedBatch;

        const VkMemoryPropertyFlags hostVis =
            VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
        const VkDeviceSize gridBytes =
            static_cast<VkDeviceSize>(gridN_) * static_cast<VkDeviceSize>(gridN_) * sizeof(float);
        for (int i = 0; i < 3; ++i) {
            if (!makeBuf(gridBytes, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostVis, u_[i]))
                return false;
        }
        if (!makeBuf(static_cast<VkDeviceSize>(maxBatch_) * sizeof(StepParams), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT,
                     hostVis, paramsB_) ||
            !makeBuf(static_cast<VkDeviceSize>(maxBatch_) * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostVis,
                     outLB_) ||
            !makeBuf(static_cast<VkDeviceSize>(maxBatch_) * sizeof(float), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, hostVis,
                     outRB_))
            return false;

        VkDescriptorPoolSize dps{VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 6};
        VkDescriptorPoolCreateInfo dpci{};
        dpci.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO;
        dpci.maxSets = 1;
        dpci.poolSizeCount = 1;
        dpci.pPoolSizes = &dps;
        if (vk_.createDescriptorPool(dev_, &dpci, nullptr, &dpool_) != VK_SUCCESS)
            return false;
        VkDescriptorSetAllocateInfo dsai{};
        dsai.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO;
        dsai.descriptorPool = dpool_;
        dsai.descriptorSetCount = 1;
        dsai.pSetLayouts = &dsl_;
        if (vk_.allocateDescriptorSets(dev_, &dsai, &dset_) != VK_SUCCESS)
            return false;

        VkDescriptorBufferInfo dbis[6] = {
            {u_[0].buf, 0, VK_WHOLE_SIZE},    {u_[1].buf, 0, VK_WHOLE_SIZE},  {u_[2].buf, 0, VK_WHOLE_SIZE},
            {paramsB_.buf, 0, VK_WHOLE_SIZE}, {outLB_.buf, 0, VK_WHOLE_SIZE}, {outRB_.buf, 0, VK_WHOLE_SIZE},
        };
        VkWriteDescriptorSet writes[6]{};
        for (uint32_t i = 0; i < 6; ++i) {
            writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
            writes[i].dstSet = dset_;
            writes[i].dstBinding = i;
            writes[i].descriptorCount = 1;
            writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            writes[i].pBufferInfo = &dbis[i];
        }
        vk_.updateDescriptorSets(dev_, 6, writes, 0, nullptr);
        phase_ = 0;
        return true;
    }

    void clear() override {
        if (!valid_ || !u_[0].mapped)
            return;
        for (int i = 0; i < 3; ++i)
            std::memset(u_[i].mapped, 0, static_cast<std::size_t>(u_[i].size));
        phase_ = 0;
    }

    void processBatch(BatchJob& job) override {
        if (!valid_)
            return;
        if (job.gridN != gridN_)
            prepare(job.gridN, std::max(maxBatch_, job.count));
        if (job.clearBefore)
            clear();

        const auto t0 = std::chrono::steady_clock::now();
        const uint32_t count = static_cast<uint32_t>(std::min(job.count, maxBatch_));
        const uint32_t n = static_cast<uint32_t>(gridN_);
        std::memcpy(paramsB_.mapped, job.params.data(), static_cast<std::size_t>(count) * sizeof(StepParams));

        vk_.resetCommandBuffer(cbuf_, 0);
        VkCommandBufferBeginInfo bi{};
        bi.sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO;
        bi.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
        vk_.beginCommandBuffer(cbuf_, &bi);
        vk_.cmdBindPipeline(cbuf_, VK_PIPELINE_BIND_POINT_COMPUTE, pipe_);
        vk_.cmdBindDescriptorSets(cbuf_, VK_PIPELINE_BIND_POINT_COMPUTE, pl_, 0, 1, &dset_, 0, nullptr);

        VkMemoryBarrier mb{};
        mb.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER;
        mb.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        mb.dstAccessMask = VK_ACCESS_SHADER_READ_BIT;

        const uint32_t tg = (n + 15u) / 16u;
        for (uint32_t s = 0; s < count; ++s) {
            DispatchConstants dc{n, s, 1u, phase_ % 3u};
            vk_.cmdPushConstants(cbuf_, pl_, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(dc), &dc);
            vk_.cmdDispatch(cbuf_, tg, tg, 1);
            if (s + 1 < count) {
                vk_.cmdPipelineBarrier(cbuf_, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                                       VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT, 0, 1, &mb, 0, nullptr, 0, nullptr);
            }
            phase_ = (phase_ + 1u) % 3u;
        }
        vk_.endCommandBuffer(cbuf_);

        vk_.resetFences(dev_, 1, &fence_);
        VkSubmitInfo si{};
        si.sType = VK_STRUCTURE_TYPE_SUBMIT_INFO;
        si.commandBufferCount = 1;
        si.pCommandBuffers = &cbuf_;
        vk_.queueSubmit(queue_, 1, &si, fence_);
        vk_.waitForFences(dev_, 1, &fence_, VK_TRUE, UINT64_MAX);

        std::memcpy(job.outL.data(), outLB_.mapped, static_cast<std::size_t>(count) * sizeof(float));
        std::memcpy(job.outR.data(), outRB_.mapped, static_cast<std::size_t>(count) * sizeof(float));

        const float* curr = static_cast<const float*>(u_[(phase_ + 1u) % 3u].mapped);
        downsampleFieldToVis(curr, gridN_, job.visField);
        job.backend = ComputeBackend::vulkan;
        const auto t1 = std::chrono::steady_clock::now();
        job.gpuBlockUs = static_cast<float>(std::chrono::duration<double, std::micro>(t1 - t0).count());
    }

    ComputeBackend kind() const noexcept override { return ComputeBackend::vulkan; }
    std::string deviceName() const override { return name_; }
    bool isHardwareGpu() const noexcept override { return hardware_; }

  private:
    uint32_t findMemType(uint32_t bits, VkMemoryPropertyFlags req) {
        VkPhysicalDeviceMemoryProperties mp{};
        vk_.getPhysicalDeviceMemoryProperties(phys_, &mp);
        for (uint32_t i = 0; i < mp.memoryTypeCount; ++i)
            if ((bits & (1u << i)) && (mp.memoryTypes[i].propertyFlags & req) == req)
                return i;
        return UINT32_MAX;
    }

    bool makeBuf(VkDeviceSize sz, VkBufferUsageFlags usage, VkMemoryPropertyFlags props, VkBuf& out) {
        VkBufferCreateInfo ci{};
        ci.sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO;
        ci.size = sz;
        ci.usage = usage;
        ci.sharingMode = VK_SHARING_MODE_EXCLUSIVE;
        if (vk_.createBuffer(dev_, &ci, nullptr, &out.buf) != VK_SUCCESS)
            return false;
        VkMemoryRequirements mr{};
        vk_.getBufferMemoryRequirements(dev_, out.buf, &mr);
        const uint32_t mt = findMemType(mr.memoryTypeBits, props);
        if (mt == UINT32_MAX)
            return false;
        VkMemoryAllocateInfo ai{};
        ai.sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO;
        ai.allocationSize = mr.size;
        ai.memoryTypeIndex = mt;
        if (vk_.allocateMemory(dev_, &ai, nullptr, &out.mem) != VK_SUCCESS)
            return false;
        if (vk_.bindBufferMemory(dev_, out.buf, out.mem, 0) != VK_SUCCESS)
            return false;
        if (vk_.mapMemory(dev_, out.mem, 0, sz, 0, &out.mapped) != VK_SUCCESS)
            return false;
        out.size = sz;
        std::memset(out.mapped, 0, static_cast<std::size_t>(sz));
        return true;
    }

    void freeBuf(VkBuf& b) {
        if (b.mapped) {
            vk_.unmapMemory(dev_, b.mem);
            b.mapped = nullptr;
        }
        if (b.buf) {
            vk_.destroyBuffer(dev_, b.buf, nullptr);
            b.buf = VK_NULL_HANDLE;
        }
        if (b.mem) {
            vk_.freeMemory(dev_, b.mem, nullptr);
            b.mem = VK_NULL_HANDLE;
        }
        b.size = 0;
    }

    void freeBuffers() {
        if (dpool_) {
            vk_.destroyDescriptorPool(dev_, dpool_, nullptr);
            dpool_ = VK_NULL_HANDLE;
            dset_ = VK_NULL_HANDLE;
        }
        for (int i = 0; i < 3; ++i)
            freeBuf(u_[i]);
        freeBuf(paramsB_);
        freeBuf(outLB_);
        freeBuf(outRB_);
    }

    VkFns vk_;
    VkInstance inst_ = VK_NULL_HANDLE;
    VkPhysicalDevice phys_ = VK_NULL_HANDLE;
    VkDevice dev_ = VK_NULL_HANDLE;
    VkQueue queue_ = VK_NULL_HANDLE;
    uint32_t qFamily_ = 0;
    VkDescriptorSetLayout dsl_ = VK_NULL_HANDLE;
    VkPipelineLayout pl_ = VK_NULL_HANDLE;
    VkShaderModule sm_ = VK_NULL_HANDLE;
    VkPipeline pipe_ = VK_NULL_HANDLE;
    VkDescriptorPool dpool_ = VK_NULL_HANDLE;
    VkDescriptorSet dset_ = VK_NULL_HANDLE;
    VkCommandPool cpool_ = VK_NULL_HANDLE;
    VkCommandBuffer cbuf_ = VK_NULL_HANDLE;
    VkFence fence_ = VK_NULL_HANDLE;
    VkBuf u_[3], paramsB_, outLB_, outRB_;
    int gridN_ = 0;
    int maxBatch_ = kGpuBatchSize;
    uint32_t phase_ = 0;
    std::string name_;
    bool hardware_ = false;
    bool valid_ = false;
};

} // namespace

std::unique_ptr<GpuComputeBackend> createVulkanComputeBackend() {
    auto b = std::make_unique<VulkanComputeBackend>();
    return b->isValid() ? std::move(b) : nullptr;
}

} // namespace wk
