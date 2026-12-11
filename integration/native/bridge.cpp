#include "io_homo_superresolution_common_upscale_algo_d4r_D4rNative.h"

#include "game.h"

#include <cmath>
#include <codecvt>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <limits>
#include <locale>
#include <mutex>
#include <stdexcept>
#include <unordered_map>

#define JNI_D4R(name) Java_io_homo_superresolution_common_upscale_algo_d4r_D4rNative_##name

namespace {
constexpr auto bad = "java/lang/IllegalArgumentException";
constexpr auto state = "java/lang/IllegalStateException";
struct JavaPending {};
struct Unsupported : std::runtime_error { using std::runtime_error::runtime_error; };
struct Closed : std::runtime_error { using std::runtime_error::runtime_error; };

void throwJava(JNIEnv* env, const char* type, const char* message) noexcept {
    if (env->ExceptionCheck()) return;
    // JNI ThrowNew requires modified UTF-8. Keep diagnostics valid even for non-ASCII paths.
    char text[1024]{};
    for (size_t i = 0; i + 1 < sizeof(text) && message[i]; ++i) {
        const auto c = static_cast<unsigned char>(message[i]);
        text[i] = c >= 32 && c <= 126 ? char(c) : '?';
    }
    if (jclass cls = env->FindClass(type)) env->ThrowNew(cls, text);
}
void translate(JNIEnv* env) noexcept {
    try { throw; }
    catch (const JavaPending&) {}
    catch (const std::invalid_argument& e) { throwJava(env, bad, e.what()); }
    catch (const Closed& e) { throwJava(env, state, e.what()); }
    catch (const Unsupported& e) { throwJava(env, "java/lang/UnsupportedOperationException", e.what()); }
    catch (const std::bad_alloc&) { throwJava(env, "java/lang/OutOfMemoryError", "allocating D4R bridge resources"); }
    catch (const std::exception& e) { throwJava(env, "java/lang/RuntimeException", e.what()); }
    catch (...) { throwJava(env, "java/lang/RuntimeException", "unknown D4R native exception"); }
}

template<class Handle> Handle vkHandle(jlong value) {
    static_assert(sizeof(Handle) == sizeof(jlong));
    return reinterpret_cast<Handle>(static_cast<uintptr_t>(value));
}

std::string pathString(JNIEnv* env, jstring model) {
    const auto len = env->GetStringLength(model);
    if (!len) throw std::invalid_argument("model directory is empty");
    std::vector<jchar> chars(len);
    env->GetStringRegion(model, 0, len, chars.data());
    if (env->ExceptionCheck()) throw JavaPending{};
    const std::u16string path(chars.begin(), chars.end());
    if (path.find(u'\0') != path.npos) throw std::invalid_argument("model directory contains a NUL");
    std::wstring_convert<std::codecvt_utf8_utf16<char16_t>, char16_t> converter;
    try {
        auto utf8 = converter.to_bytes(path);
        if (converter.converted() == path.size()) return utf8;
    } catch (const std::range_error&) {}
    throw std::invalid_argument("model directory is not valid UTF-16");
}

bool hdrModel(const std::string& path) {
    // Read the fields emitted by compile_k.py. Do not infer the variant from the directory name.
    // This is the donor's generated line-oriented manifest, not an arbitrary JSON API.
    std::ifstream in(path + "/model.json", std::ios::binary | std::ios::ate);
    const auto size = in.tellg();
    if (size <= 0 || size > 1024 * 1024) throw std::invalid_argument("missing or oversized K model.json");
    in.seekg(0);
    bool format = false, variant = false, hdr = false;
    for (std::string line; std::getline(in, line);) {
        if (line.starts_with("  \"format\":")) {
            if (format || line != "  \"format\": \"d4r-k\",") throw std::invalid_argument("model.json is not a D4R K package");
            format = true;
        } else if (line.starts_with("  \"variant\":")) {
            hdr = line == "  \"variant\": \"hdr\",";
            if (variant || (!hdr && line != "  \"variant\": \"ldr\","))
                throw std::invalid_argument("model.json must specify one K model variant (ldr or hdr)");
            variant = true;
        }
    }
    if (!format || !variant) throw std::invalid_argument("model.json is not an unmodified compile_k.py manifest");
    return hdr;
}

void verifyPhysicalDevice(VkPhysicalDevice physical) {
    VkPhysicalDeviceSubgroupSizeControlProperties sub{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SUBGROUP_SIZE_CONTROL_PROPERTIES};
    VkPhysicalDeviceDriverProperties driver{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DRIVER_PROPERTIES, &sub};
    VkPhysicalDeviceProperties2 props{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &driver};
    vkGetPhysicalDeviceProperties2(physical, &props);
    if (props.properties.apiVersion < VK_API_VERSION_1_3 || driver.driverID != VK_DRIVER_ID_MESA_RADV)
        throw Unsupported("D4R K Dot2 requires Vulkan 1.3 on AMD Mesa RADV");
    if (sub.minSubgroupSize > 32 || sub.maxSubgroupSize < 64 || !(sub.requiredSubgroupSizeStages & VK_SHADER_STAGE_COMPUTE_BIT))
        throw Unsupported("D4R K requires 32/64-lane compute subgroups");
    VkPhysicalDeviceVulkan13Features f13{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES};
    VkPhysicalDeviceVulkan12Features f12{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES, &f13};
    VkPhysicalDeviceVulkan11Features f11{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_1_FEATURES, &f12};
    VkPhysicalDeviceFeatures2 f{VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &f11};
    vkGetPhysicalDeviceFeatures2(physical, &f);
    if (!f.features.shaderInt16 || !f.features.shaderStorageImageExtendedFormats || !f11.storageBuffer16BitAccess ||
        !f12.shaderFloat16 || !f12.vulkanMemoryModel || !f13.subgroupSizeControl || !f13.computeFullSubgroups)
        throw Unsupported("physical device lacks features required by D4R K Dot2");
}

struct Context {
    const uint32_t ow, oh, rw, rh;
    const bool hdr;
    d4r::Model model; // outlives upscaler
    d4r::GameUpscaler upscaler;
    bool recorded = false, poisoned = false;
    uint32_t previousW = 0, previousH = 0;
    float previousJitterX = 0, previousJitterY = 0;

    Context(VkPhysicalDevice physical, VkDevice device, const std::string& path,
            uint32_t outW, uint32_t outH, uint32_t renderW, uint32_t renderH, bool highRange)
        : ow(outW), oh(outH), rw(renderW), rh(renderH), hdr(highRange),
          model(physical, device, path, VK_NULL_HANDLE, d4r::KNetwork::Dot2),
          upscaler(model, physical, device, ow, oh, rw, rh) {
        if (hdr && !model.hasAutoExposure()) throw Unsupported("K HDR model lacks auto-exposure shaders");
    }
};
std::mutex contextLock;
// Java owns device lifetime; never destroy leaked Vulkan contexts in ELF static teardown.
std::unordered_map<jlong, Context*> contexts;
jlong lastToken = 0;
}

extern "C" JNIEXPORT jlong JNICALL JNI_D4R(create)(JNIEnv* env, jclass, jlong physical, jlong device,
    jstring model, jint ow, jint oh, jint rw, jint rh) {
    try {
        if (!model) throw std::invalid_argument("model directory is null");
        if (ow < 256 || ow > 8192 || oh < 256 || oh > 8192 || rw < 1 || rh < 1 || rw > ow || rh > oh)
            throw std::invalid_argument("invalid K output or render dimensions");
        if (!physical || !device) throw std::invalid_argument("null Vulkan physical or logical device");
        const auto path = pathString(env, model);
        const auto hdr = hdrModel(path);
        // Upstream honors an environment override even with Dot2 selected explicitly.
        if (const char* forced = std::getenv("D4R_ENGINE_K_NETWORK"); forced && std::strcmp(forced, "matrix") == 0)
            throw Unsupported("D4R_ENGINE_K_NETWORK=matrix conflicts with this Dot2-only bridge");
        const auto gpu = vkHandle<VkPhysicalDevice>(physical);
        verifyPhysicalDevice(gpu);
        auto ctx = std::make_unique<Context>(gpu, vkHandle<VkDevice>(device), path, ow, oh, rw, rh, hdr);
        std::scoped_lock lock(contextLock);
        if (lastToken == std::numeric_limits<jlong>::max()) throw std::runtime_error("D4R context token space exhausted");
        contexts.emplace(++lastToken, ctx.get());
        ctx.release();
        return lastToken;
    } catch (...) {
        translate(env);
        return 0;
    }
}

namespace {
constexpr size_t imageFields = 5, frameFields = 4 * imageFields;
constexpr auto rgba16 = VK_FORMAT_R16G16B16A16_SFLOAT;
constexpr VkFormat formats[] = {rgba16, VK_FORMAT_R32_SFLOAT, VK_FORMAT_R16G16_SFLOAT, rgba16};
constexpr const char* names[] = {"color", "depth", "motion", "output"};

d4r::GameImage imageFromTuple(const jlong* a, unsigned slot) {
    const auto fail = [&](const char* reason) {
        throw std::invalid_argument(std::string("D4R ") + names[slot] + ' ' + reason);
    };
    if (!a[0] || !a[1]) fail("requires a Vulkan image and compatible image view");
    if (a[2] != formats[slot]) fail("format is unsupported");
    // Depth is a sampled float COLOR plane, not a VkImage's depth/stencil plane.
    if (a[4] != VK_IMAGE_ASPECT_COLOR_BIT) fail("aspect must be COLOR");
    if (a[3] != VK_IMAGE_LAYOUT_GENERAL && (slot == 3 || a[3] != VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL))
        fail(slot == 3 ? "layout must be GENERAL" : "layout must be GENERAL or SHADER_READ_ONLY_OPTIMAL");
    return {vkHandle<VkImage>(a[0]), formats[slot], static_cast<VkImageLayout>(a[3]),
            VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, vkHandle<VkImageView>(a[1])};
}
}

extern "C" JNIEXPORT void JNICALL JNI_D4R(record)(JNIEnv* env, jclass, jlong token, jlong command, jlongArray images,
    jint rw, jint rh, jfloat jitterX, jfloat jitterY, jfloat motionX, jfloat motionY, jboolean reset,
    jboolean depthInverted, jboolean motionJittered, jboolean hdr) {
    try {
        std::scoped_lock lock(contextLock);
        const auto it = contexts.find(token);
        if (it == contexts.end()) throw Closed("D4R context is closed or unknown");
        auto& ctx = *it->second;
        if (ctx.poisoned) throw Closed("D4R context must be recreated after a recording failure");
        if ((hdr != JNI_FALSE) != ctx.hdr) throw std::invalid_argument("HDR flag does not match the K model variant");
        if (!command) throw std::invalid_argument("null Vulkan command buffer");
        if (rw <= 0 || rh <= 0 || uint32_t(rw) > ctx.rw || uint32_t(rh) > ctx.rh)
            throw std::invalid_argument("render dimensions exceed the D4R context capacity");
        if (depthInverted == JNI_FALSE && !ctx.model.hasRegularDepth())
            throw Unsupported("regular depth requires a current K model package");
        if (!std::isfinite(jitterX) || !std::isfinite(jitterY) || std::abs(jitterX) > 1 || std::abs(jitterY) > 1 ||
            !std::isfinite(motionX) || !std::isfinite(motionY) || (motionX == 0) != (motionY == 0))
            throw std::invalid_argument("invalid subpixel jitter or NGX motion scale");
        if (!images || env->GetArrayLength(images) != frameFields)
            throw std::invalid_argument("expected four groups of five image fields");
        jlong fields[frameFields];
        env->GetLongArrayRegion(images, 0, frameFields, fields);
        if (env->ExceptionCheck()) throw JavaPending{};

        d4r::GameFrame frame{};
        frame.color = imageFromTuple(fields, 0);
        frame.depth = imageFromTuple(fields + imageFields, 1);
        frame.motion = imageFromTuple(fields + imageFields * 2, 2);
        frame.output = imageFromTuple(fields + imageFields * 3, 3);
        for (auto input : {frame.color, frame.depth, frame.motion}) {
            if (frame.output.image == input.image || frame.output.view == input.view)
                throw std::invalid_argument("D4R output must not alias an input");
        }

        auto& s = frame.settings;
        s.renderWidth = rw; s.renderHeight = rh;
        s.jitter[0] = jitterX; s.jitter[1] = jitterY;
        s.reset = reset != JNI_FALSE || !ctx.recorded || ctx.previousW != uint32_t(rw) || ctx.previousH != uint32_t(rh);
        s.depthInverted = depthInverted != JNI_FALSE;
        s.autoExposure = ctx.hdr;
        s.canonicalColor = s.canonicalMotion = false; // supplied views are already binary16
        // The NGX-style arguments convert inputs to render pixels, then the engine needs output pixels.
        s.motionScale[0] = motionX * (float(ctx.ow) / float(rw));
        s.motionScale[1] = motionY * (float(ctx.oh) / float(rh));
        // Both 0 follows D4R defaults (input motion is already in render pixels), so the divisor is 1.
        if (motionJittered != JNI_FALSE && !s.reset) {
            s.motionOffset[0] = (jitterX - ctx.previousJitterX) / (motionX == 0 ? 1.f : motionX);
            s.motionOffset[1] = (jitterY - ctx.previousJitterY) / (motionY == 0 ? 1.f : motionY);
        }
        if (!std::isfinite(s.motionScale[0]) || !std::isfinite(s.motionScale[1]) ||
            !std::isfinite(s.motionOffset[0]) || !std::isfinite(s.motionOffset[1]))
            throw std::invalid_argument("D4R motion scale or offset overflows");

        try {
            // GameUpscaler records its first model upload and initialization before inference in this same buffer.
            // Direct views avoid conversion copies and leave all four layouts unchanged.
            ctx.upscaler.record(vkHandle<VkCommandBuffer>(command), frame);
        } catch (...) {
            ctx.poisoned = true; // Donor may have recorded work and advanced history; do not retry.
            throw;
        }
        ctx.recorded = true;
        ctx.previousW = rw; ctx.previousH = rh;
        ctx.previousJitterX = jitterX; ctx.previousJitterY = jitterY;
    } catch (...) { translate(env); }
}

extern "C" JNIEXPORT void JNICALL JNI_D4R(destroy)(JNIEnv* env, jclass, jlong token) {
    try {
        std::scoped_lock lock(contextLock);
        const auto it = contexts.find(token);
        if (it == contexts.end()) return;
        const std::unique_ptr<Context> context(it->second);
        contexts.erase(it);
        // Java must have quiesced the device; destroying resources here does not wait or submit.
    } catch (...) { translate(env); }
}
