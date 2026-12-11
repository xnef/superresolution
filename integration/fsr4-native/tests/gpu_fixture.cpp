// D4R's existing buffer/image helpers are enough; use an FSR4-specific VkDevice.
#include "test_game.cpp"
#include "io_homo_superresolution_common_upscale_algo_fsr4up_Fsr4UpNative.h"

namespace {
constexpr unsigned rw = 256, rh = 256, ow = 512, oh = 512;
constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr auto general = VK_IMAGE_LAYOUT_GENERAL;
struct Fixture {
    Context vk;
    std::array<std::unique_ptr<TestImage>, 5> image;
    std::unique_ptr<Buffer> result;
};
std::unique_ptr<Fixture> fixture;

void createDevice(Context& vk) {
    VkApplicationInfo app{VK_STRUCTURE_TYPE_APPLICATION_INFO};
    app.pApplicationName = "Super Resolution FSR4Up JNI probe";
    app.apiVersion = VK_API_VERSION_1_3;
    VkInstanceCreateInfo instance{VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO};
    instance.pApplicationInfo = &app;
    CK(vkCreateInstance(&instance, nullptr, &vk.instance));
    uint32_t count = 0;
    CK(vkEnumeratePhysicalDevices(vk.instance, &count, nullptr));
    std::vector<VkPhysicalDevice> devices(count);
    CK(vkEnumeratePhysicalDevices(vk.instance, &count, devices.data()));
    const char* match = std::getenv("FSR4UP_TEST_GPU");
    for (auto gpu : devices) {
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(gpu, &props);
        if ((!match || std::strstr(props.deviceName, match)) && props.apiVersion >= VK_API_VERSION_1_3) {
            vk.physical = gpu;
            vk.properties = props;
            break;
        }
    }
    if (!vk.physical) throw std::runtime_error("no matching Vulkan 1.3 GPU");
    vkGetPhysicalDeviceMemoryProperties(vk.physical, &vk.memory);
    CK(vkEnumerateDeviceExtensionProperties(vk.physical, nullptr, &count, nullptr));
    std::vector<VkExtensionProperties> extensions(count);
    CK(vkEnumerateDeviceExtensionProperties(vk.physical, nullptr, &count, extensions.data()));
    auto supports = [&](const char* name) {
        return std::any_of(extensions.begin(), extensions.end(), [&](const auto& e) { return !std::strcmp(e.extensionName, name); });
    };
    const char* derivatives = supports(VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME)
        ? VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME : VK_NV_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME;
    if (!supports(derivatives)) throw std::runtime_error("compute shader derivatives extension unavailable");
    VkPhysicalDeviceComputeShaderDerivativesFeaturesNV fd{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_NV};
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &fd};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f12};
    vkGetPhysicalDeviceFeatures2(vk.physical, &f);
    if (!fd.computeDerivativeGroupLinear || !f13.shaderIntegerDotProduct || !f13.subgroupSizeControl ||
        !f13.maintenance4 || !f12.shaderFloat16 || !f12.shaderInt8 || !f.features.shaderStorageImageWriteWithoutFormat ||
        !f.features.shaderStorageImageExtendedFormats) throw std::runtime_error("FSR4Up INT8 Vulkan features unavailable");
    f.features = {};
    f.features.shaderStorageImageWriteWithoutFormat = f.features.shaderStorageImageExtendedFormats = VK_TRUE;
    f12 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    f12.shaderFloat16 = f12.shaderInt8 = VK_TRUE;
    f13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, &fd};
    f13.shaderIntegerDotProduct = f13.subgroupSizeControl = f13.maintenance4 = VK_TRUE;
    fd = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_COMPUTE_SHADER_DERIVATIVES_FEATURES_NV};
    fd.computeDerivativeGroupLinear = VK_TRUE;
    vkGetPhysicalDeviceQueueFamilyProperties(vk.physical, &count, nullptr);
    std::vector<VkQueueFamilyProperties> families(count);
    vkGetPhysicalDeviceQueueFamilyProperties(vk.physical, &count, families.data());
    uint32_t family = 0;
    while (family < count && !(families[family].queueFlags & VK_QUEUE_COMPUTE_BIT)) ++family;
    if (family == count) throw std::runtime_error("no compute queue");
    const float priority = 1;
    VkDeviceQueueCreateInfo qi{VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO};
    qi.queueFamilyIndex = family;
    qi.queueCount = 1;
    qi.pQueuePriorities = &priority;
    VkDeviceCreateInfo device{VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO, &f};
    device.queueCreateInfoCount = 1;
    device.pQueueCreateInfos = &qi;
    device.enabledExtensionCount = 1;
    device.ppEnabledExtensionNames = &derivatives;
    CK(vkCreateDevice(vk.physical, &device, nullptr, &vk.device));
    vkGetDeviceQueue(vk.device, family, 0, &vk.queue);
    VkCommandPoolCreateInfo pool{VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pool.queueFamilyIndex = family;
    pool.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT;
    CK(vkCreateCommandPool(vk.device, &pool, nullptr, &vk.pool));
    VkCommandBufferAllocateInfo cb{VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO};
    cb.commandPool = vk.pool;
    cb.commandBufferCount = 1;
    CK(vkAllocateCommandBuffers(vk.device, &cb, &vk.command));
    VkFenceCreateInfo fence{VK_STRUCTURE_TYPE_FENCE_CREATE_INFO};
    CK(vkCreateFence(vk.device, &fence, nullptr, &vk.fence));
    std::cout << "GPU: " << vk.properties.deviceName << "; " << derivatives << std::endl;
}

void fail(JNIEnv* env, const char* message) {
    if (!env->ExceptionCheck()) {
        if (jclass cls = env->FindClass("java/lang/AssertionError")) env->ThrowNew(cls, message);
    }
}
} // namespace

#define FSR4_JNI(name) Java_io_homo_superresolution_common_upscale_algo_fsr4up_Fsr4UpNative_##name
extern "C" JNIEXPORT jlongArray JNICALL FSR4_JNI(openGpu)(JNIEnv* env, jclass) {
    try {
        fixture = std::make_unique<Fixture>();
        auto& f = *fixture;
        auto& vk = f.vk;
        createDevice(vk);
        f.image[0] = std::make_unique<TestImage>(vk, VK_FORMAT_R16G16B16A16_SFLOAT, rw, rh, 4, 16);
        f.image[1] = std::make_unique<TestImage>(vk, VK_FORMAT_R32_SFLOAT, rw, rh, 1, 32);
        f.image[2] = std::make_unique<TestImage>(vk, VK_FORMAT_R16G16_SFLOAT, rw, rh, 2, 16);
        f.image[3] = std::make_unique<TestImage>(vk, VK_FORMAT_R16G16B16A16_SFLOAT, ow, oh, 4, 16);
        f.image[4] = std::make_unique<TestImage>(vk, VK_FORMAT_R32_SFLOAT, 1, 1, 1, 32);
        f.result = std::make_unique<Buffer>(vk, f.image[3]->upload.size);
        for (auto& i : f.image) std::memset(i->upload.map, 0, i->upload.size);
        for (unsigned y = 0; y < rh; ++y) for (unsigned x = 0; x < rw; ++x) {
            f.image[0]->put(x, y, 0, .35f);
            f.image[0]->put(x, y, 1, .2f + float(x) / 1024.f);
            f.image[0]->put(x, y, 2, .15f + float(y) / 1024.f);
            f.image[0]->put(x, y, 3, 1.f);
            f.image[1]->put(x, y, 0, .5f);
        }
        f.image[4]->put(0, 0, 0, 1.f);
        vk.begin();
        for (unsigned i = 0; i < f.image.size(); ++i) f.image[i]->initialize(i == 3 ? general : sampled);
        vk.submit();
        jlong fields[28] = {reinterpret_cast<jlong>(vk.physical), reinterpret_cast<jlong>(vk.device),
                            reinterpret_cast<jlong>(vk.command)};
        for (unsigned i = 0; i < f.image.size(); ++i) {
            const auto& image = *f.image[i];
            jlong* a = fields + 3 + i * 5;
            a[0] = reinterpret_cast<jlong>(image.image);
            a[1] = reinterpret_cast<jlong>(image.view);
            a[2] = image.format;
            a[3] = i == 3 ? general : sampled;
            a[4] = image.aspect;
        }
        auto result = env->NewLongArray(28);
        if (result) env->SetLongArrayRegion(result, 0, 28, fields);
        return result;
    } catch (const std::exception& e) { fixture.reset(); fail(env, e.what()); return nullptr; }
}
extern "C" JNIEXPORT void JNICALL FSR4_JNI(beginFrame)(JNIEnv* env, jclass) {
    try {
        auto& f = *fixture;
        f.vk.begin();
        const VkClearColorValue zero{};
        const VkImageSubresourceRange range{VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(f.vk.command, f.image[3]->image, general, &zero, 1, &range);
        VkMemoryBarrier barrier{VK_STRUCTURE_TYPE_MEMORY_BARRIER};
        barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
        barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT | VK_ACCESS_SHADER_WRITE_BIT;
        vkCmdPipelineBarrier(f.vk.command, VK_PIPELINE_STAGE_TRANSFER_BIT,
                             VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_TRANSFER_BIT,
                             0, 1, &barrier, 0, nullptr, 0, nullptr);
    } catch (const std::exception& e) { fail(env, e.what()); }
}
extern "C" JNIEXPORT void JNICALL FSR4_JNI(readFrame)(JNIEnv* env, jclass) {
    try {
        auto& f = *fixture;
        const auto copy = region(ow, oh);
        vkCmdCopyImageToBuffer(f.vk.command, f.image[3]->image, general, f.result->handle, 1, &copy);
        f.vk.submit();
        const auto* pixels = static_cast<const _Float16*>(f.result->map);
        unsigned changed = 0;
        for (unsigned i = 0; i < ow * oh * 4; i += 4) {
            for (unsigned c = 0; c < 4; ++c)
                if (!std::isfinite(static_cast<float>(pixels[i + c]))) throw std::runtime_error("nonfinite GPU output");
            if (pixels[i] != 0 || pixels[i + 1] != 0 || pixels[i + 2] != 0) ++changed;
        }
        std::cout << "GPU readback: " << changed << " nonzero RGB pixels / " << ow * oh << std::endl;
        if (changed < ow * oh / 2) throw std::runtime_error("GPU output unchanged over most pixels");
    } catch (const std::exception& e) { fail(env, e.what()); }
}
extern "C" JNIEXPORT void JNICALL FSR4_JNI(closeGpu)(JNIEnv*, jclass) { fixture.reset(); }
