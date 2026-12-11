#include "io_homo_superresolution_common_upscale_algo_fsr4up_Fsr4UpNative.h"

#include <vulkan/vulkan.h>
// The donor's public SDK header marks its Windows exports with __declspec.
#define __declspec(x) __attribute__((visibility("default")))
#include "vk/ffx_api_vk.h"
#include "ffx_upscale.h"
#undef __declspec

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <limits>
#include <memory>
#include <mutex>
#include <new>
#include <stdexcept>
#include <unordered_map>

#define FSR4_JNI(name) Java_io_homo_superresolution_common_upscale_algo_fsr4up_Fsr4UpNative_##name

namespace {
struct Context {
    ffxContext ffx = nullptr;
    FfxApiDimensions2D output, maxRender;
    bool poisoned = false;

    Context(FfxApiDimensions2D output, FfxApiDimensions2D maxRender) : output(output), maxRender(maxRender) {}
    ~Context() { if (ffx) ffxDestroyContext(&ffx, nullptr); }
};
// Opaque monotonically increasing tokens. Java owns VkDevice lifetime; do not
// attempt to destroy leaked Vulkan contexts from a library static destructor.
std::mutex contextLock;
std::unordered_map<jlong, Context*> contexts;
jlong lastToken = 0;

void raise(JNIEnv* env, const char* type, const char* message) {
    if (!env->ExceptionCheck()) {
        if (jclass cls = env->FindClass(type)) env->ThrowNew(cls, message);
    }
}
void translate(JNIEnv* env) {
    try { throw; }
    catch (const std::invalid_argument& e) { raise(env, "java/lang/IllegalArgumentException", e.what()); }
    catch (const std::bad_alloc&) { raise(env, "java/lang/OutOfMemoryError", "FSR4Up native allocation failed"); }
    catch (const std::exception& e) { raise(env, "java/lang/IllegalStateException", e.what()); }
    catch (...) { raise(env, "java/lang/IllegalStateException", "Unknown FSR4Up native failure"); }
}

void checkFfx(const char* operation, ffxReturnCode_t result) {
    if (result == FFX_API_RETURN_OK) return;
    char message[192];
    std::snprintf(message, sizeof(message), "FSR4Up %s failed: %sFFX status %u", operation,
                  result == FFX_API_RETURN_NO_PROVIDER ? "NO_PROVIDER; " : "", static_cast<unsigned>(result));
    throw std::runtime_error(message);
}

template <class Handle> Handle vkHandle(jlong handle) {
    return reinterpret_cast<Handle>(static_cast<uintptr_t>(handle));
}
static_assert(sizeof(uintptr_t) == sizeof(jlong), "The FSR4Up bridge targets 64-bit Linux");
}

JNIEXPORT jlong JNICALL FSR4_JNI(create)(JNIEnv* env, jclass, jlong physical, jlong device,
    jint ow, jint oh, jint rw, jint rh, jboolean hdr, jboolean depthInverted, jboolean motionJittered, jboolean autoExposure) {
    try {
        if (!physical || !device) throw std::invalid_argument("FSR4Up requires non-null Vulkan handles");
        if (ow <= 0 || oh <= 0 || rw <= 0 || rh <= 0 || rw > ow || rh > oh)
            throw std::invalid_argument("Invalid FSR4Up output or render dimensions");
        const auto gpu = vkHandle<VkPhysicalDevice>(physical);
        VkPhysicalDeviceProperties props{};
        vkGetPhysicalDeviceProperties(gpu, &props);
        if (static_cast<uint32_t>(ow) > props.limits.maxImageDimension2D ||
            static_cast<uint32_t>(oh) > props.limits.maxImageDimension2D)
            throw std::invalid_argument("FSR4Up output dimensions exceed Vulkan maxImageDimension2D");
        auto candidate = std::make_unique<Context>(
            FfxApiDimensions2D{static_cast<uint32_t>(ow), static_cast<uint32_t>(oh)},
            FfxApiDimensions2D{static_cast<uint32_t>(rw), static_cast<uint32_t>(rh)});
        ffxCreateBackendVKDesc backend{};
        backend.header.type = FFX_API_CREATE_CONTEXT_DESC_TYPE_BACKEND_VK;
        backend.deviceContext = {vkHandle<VkDevice>(device), gpu, vkGetDeviceProcAddr};
        ffxCreateContextDescUpscaleVersion version{};
        version.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE_VERSION, &backend.header};
        version.version = FFX_UPSCALER_VERSION;
        ffxCreateContextDescUpscale desc{};
        desc.header = {FFX_API_CREATE_CONTEXT_DESC_TYPE_UPSCALE, &version.header};
        if (hdr) desc.flags |= FFX_UPSCALE_ENABLE_HIGH_DYNAMIC_RANGE;
        if (depthInverted) desc.flags |= FFX_UPSCALE_ENABLE_DEPTH_INVERTED;
        if (motionJittered) desc.flags |= FFX_UPSCALE_ENABLE_MOTION_VECTORS_JITTER_CANCELLATION;
        if (autoExposure) desc.flags |= FFX_UPSCALE_ENABLE_AUTO_EXPOSURE;
        desc.maxRenderSize = candidate->maxRender;
        desc.maxUpscaleSize = candidate->output;
        checkFfx("create", ffxCreateContext(&candidate->ffx, &desc.header, nullptr));
        if (!candidate->ffx) throw std::runtime_error("FSR4Up returned a null context");
        std::scoped_lock lock(contextLock);
        if (lastToken == std::numeric_limits<jlong>::max()) throw std::runtime_error("FSR4Up context token space exhausted");
        const auto token = lastToken + 1;
        contexts.emplace(token, candidate.get());
        candidate.release();
        return lastToken = token;
    } catch (...) { translate(env); return 0; }
}

namespace {
constexpr unsigned tupleSize = 5, tupleCount = 5, arraySize = tupleSize * tupleCount;
constexpr auto rgba16 = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat formats[] = {rgba16, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R16G16_SFLOAT, rgba16, VK_FORMAT_R32_SFLOAT};
constexpr const char* names[] = {"color", "depth", "motion", "output", "exposure"};

FfxApiResource makeResource(const jlong* tuple, unsigned slot, FfxApiDimensions2D size) {
    const bool output = slot == 3;
    if (slot == 4 && !tuple[0] && !tuple[1] && !tuple[2] && !tuple[3] && !tuple[4]) return {};
    // The pinned provider makes its own views from raw VkImages, not the Java VkImageView.
    if (!tuple[0] || !tuple[1] || tuple[2] != formats[slot] || tuple[4] != VK_IMAGE_ASPECT_COLOR_BIT ||
        tuple[3] != (output ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL)) {
        char message[192];
        std::snprintf(message, sizeof(message), "Invalid FSR4Up %s image/view, format, aspect or layout", names[slot]);
        throw std::invalid_argument(message);
    }
    FfxApiResourceDescription description{};
    description.type = FFX_API_RESOURCE_TYPE_TEXTURE2D;
    description.format = ffxApiGetSurfaceFormatVK(formats[slot]);
    description.width = size.width;
    description.height = size.height;
    description.depth = description.mipCount = 1;
    description.usage = output ? FFX_API_RESOURCE_USAGE_UAV : FFX_API_RESOURCE_USAGE_READ_ONLY;
    // COMPUTE_READ tells this provider the incoming sampled layout. It transitions
    // to GENERAL for the passes and restores SHADER_READ_ONLY_OPTIMAL before return.
    // UNORDERED_ACCESS is already GENERAL; the output stays there.
    return ffxApiGetResourceVK(vkHandle<void*>(tuple[0]), description,
                               output ? FFX_API_RESOURCE_STATE_UNORDERED_ACCESS : FFX_API_RESOURCE_STATE_COMPUTE_READ);
}
}

JNIEXPORT void JNICALL FSR4_JNI(record)(JNIEnv* env, jclass, jlong token, jlong command, jlongArray images,
    jint rw, jint rh, jfloat jitterX, jfloat jitterY, jfloat motionX, jfloat motionY,
    jfloat frameTimeMillis, jfloat nearPlane, jfloat farPlane, jfloat verticalFovRadians,
    jfloat preExposure, jfloat sharpness, jboolean reset) {
    try {
        std::scoped_lock lock(contextLock);
        const auto it = contexts.find(token);
        if (it == contexts.end()) throw std::runtime_error("FSR4Up context is closed or unknown");
        auto& ctx = *it->second;
        if (ctx.poisoned) throw std::runtime_error("FSR4Up context must be recreated after a dispatch failure");
        if (!command) throw std::invalid_argument("FSR4Up requires a Vulkan command buffer");
        if (rw <= 0 || rh <= 0 || static_cast<uint32_t>(rw) > ctx.maxRender.width || static_cast<uint32_t>(rh) > ctx.maxRender.height)
            throw std::invalid_argument("FSR4Up render dimensions exceed context capacity");
        if (!std::isfinite(preExposure) || preExposure <= 0)
            throw std::invalid_argument("FSR4Up preExposure must be finite and positive");
        if (!std::isfinite(jitterX) || !std::isfinite(jitterY) || !std::isfinite(motionX) || !std::isfinite(motionY) ||
            !std::isfinite(frameTimeMillis) || frameTimeMillis < 0 || !std::isfinite(nearPlane) ||
            !std::isfinite(farPlane) || !std::isfinite(verticalFovRadians) || !std::isfinite(sharpness) ||
            sharpness < 0 || sharpness > 1)
            throw std::invalid_argument("Invalid FSR4Up frame parameters");
        if (!images || env->GetArrayLength(images) != arraySize)
            throw std::invalid_argument("FSR4Up requires 25 image fields");
        jlong fields[arraySize];
        env->GetLongArrayRegion(images, 0, arraySize, fields);
        if (env->ExceptionCheck()) return;

        ffxDispatchDescUpscale desc{};
        desc.header.type = FFX_API_DISPATCH_DESC_TYPE_UPSCALE;
        desc.commandList = vkHandle<void*>(command);
        FfxApiResource* slots[] = {&desc.color, &desc.depth, &desc.motionVectors, &desc.output, &desc.exposure};
        for (unsigned i = 0; i < tupleCount; ++i) {
            const auto* tuple = fields + i * tupleSize;
            *slots[i] = makeResource(tuple, i, i == 3 ? ctx.output : i == 4 ? FfxApiDimensions2D{1, 1} : ctx.maxRender);
            if (!tuple[0]) continue;
            for (unsigned previous = 0; previous < i; ++previous) {
                const auto* other = fields + previous * tupleSize;
                if (tuple[0] == other[0] || tuple[1] == other[1])
                    throw std::invalid_argument("FSR4Up frame images must not alias");
            }
        }
        desc.jitterOffset = {jitterX, jitterY};
        desc.motionVectorScale = {motionX, motionY};
        desc.renderSize = {static_cast<uint32_t>(rw), static_cast<uint32_t>(rh)};
        desc.upscaleSize = ctx.output;
        desc.enableSharpening = sharpness > 0;
        desc.sharpness = sharpness;
        desc.frameTimeDelta = frameTimeMillis;
        desc.preExposure = preExposure;
        desc.reset = reset != JNI_FALSE;
        desc.cameraNear = nearPlane;
        desc.cameraFar = farPlane;
        desc.cameraFovAngleVertical = verticalFovRadians;
        desc.viewSpaceToMetersFactor = 1.f;
        // A provider error can leave partial commands or CPU history; never resume it.
        ctx.poisoned = true;
        checkFfx("dispatch", ffxDispatch(&ctx.ffx, &desc.header));
        ctx.poisoned = false;
    } catch (...) { translate(env); }
}

JNIEXPORT void JNICALL FSR4_JNI(destroy)(JNIEnv* env, jclass, jlong token) {
    try {
        std::scoped_lock lock(contextLock);
        const auto it = contexts.find(token);
        if (it == contexts.end()) return;
        auto* ctx = it->second;
        contexts.erase(it);
        // The host must have drained the GPU. The bridge never waits/submits.
        delete ctx;
    } catch (...) { translate(env); }
}
