// Reuse the donor's Vulkan device and test image fixtures, without modifying its tree.
#include "test_game.cpp"
#include "io_homo_superresolution_common_upscale_algo_d4r_D4rNative.h"

namespace {
struct Fixture {
    Context vk;
    std::array<std::unique_ptr<TestImage>, 4> images;
    std::unique_ptr<Buffer> result;
};
std::unique_ptr<Fixture> fixture;
constexpr auto sampled = VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
constexpr auto general = VK_IMAGE_LAYOUT_GENERAL;

void fail(JNIEnv* env, const char* message) {
    if (!env->ExceptionCheck()) env->ThrowNew(env->FindClass("java/lang/AssertionError"), message);
}
}

#define JNI_D4R(name) Java_io_homo_superresolution_common_upscale_algo_d4r_D4rNative_##name
extern "C" JNIEXPORT jlongArray JNICALL JNI_D4R(openGpu)(JNIEnv* env, jclass) {
    try {
        fixture = std::make_unique<Fixture>();
        auto& f = *fixture;
        auto& vk = f.vk;
        vk.create();
        f.images[0] = std::make_unique<TestImage>(vk, VK_FORMAT_R16G16B16A16_SFLOAT, 256, 256, 4, 16);
        f.images[1] = std::make_unique<TestImage>(vk, VK_FORMAT_R32_SFLOAT, 256, 256, 1, 32);
        f.images[2] = std::make_unique<TestImage>(vk, VK_FORMAT_R16G16_SFLOAT, 256, 256, 2, 16);
        f.images[3] = std::make_unique<TestImage>(vk, VK_FORMAT_R16G16B16A16_SFLOAT, 512, 512, 4, 16);
        f.result = std::make_unique<Buffer>(vk, f.images[3]->upload.size);
        for (auto& i : f.images) std::memset(i->upload.map, 0, i->upload.size);
        for (uint32_t y = 0; y < 256; ++y) for (uint32_t x = 0; x < 256; ++x) {
            f.images[0]->put(x, y, 0, .35f);
            f.images[0]->put(x, y, 1, .2f + float(x) / 1024.f);
            f.images[0]->put(x, y, 2, .15f + float(y) / 1024.f);
            f.images[0]->put(x, y, 3, 1.f);
            f.images[1]->put(x, y, 0, .5f);
        }
        vk.begin();
        for (unsigned i = 0; i < 4; ++i) f.images[i]->initialize(i < 3 ? sampled : general);
        vk.submit();
        vk.begin();
        jlong fields[23] = {reinterpret_cast<jlong>(vk.physical), reinterpret_cast<jlong>(vk.device),
                            reinterpret_cast<jlong>(vk.command)};
        for (unsigned i = 0; i < 4; ++i) {
            const auto& image = *f.images[i];
            jlong* a = fields + 3 + i * 5;
            a[0] = reinterpret_cast<jlong>(image.image);
            a[1] = reinterpret_cast<jlong>(image.view);
            a[2] = image.format;
            a[3] = i < 3 ? sampled : general;
            a[4] = image.aspect;
        }
        auto result = env->NewLongArray(23);
        if (result) env->SetLongArrayRegion(result, 0, 23, fields);
        return result;
    } catch (const std::exception& e) { fixture.reset(); fail(env, e.what()); return nullptr; }
}
extern "C" JNIEXPORT void JNICALL JNI_D4R(readGpu)(JNIEnv* env, jclass) {
    try {
        auto& f = *fixture;
        auto& vk = f.vk;
        const auto copy = region(512, 512);
        vkCmdCopyImageToBuffer(vk.command, f.images[3]->image, general, f.result->handle, 1, &copy);
        vk.submit();
        const auto* pixels = static_cast<const _Float16*>(f.result->map);
        unsigned changed = 0;
        for (unsigned i = 0; i < 512 * 512 * 4; i += 4) {
            for (unsigned c = 0; c < 4; ++c)
                if (!std::isfinite(static_cast<float>(pixels[i + c]))) throw std::runtime_error("nonfinite GPU output");
            if (pixels[i] != 0 || pixels[i + 1] != 0 || pixels[i + 2] != 0) ++changed;
        }
        if (changed < 512 * 512 / 2) throw std::runtime_error("GPU output unchanged over most pixels");
        std::cout << "GPU readback: " << changed << " nonzero RGB pixels / 262144; all components finite" << std::endl;
    } catch (const std::exception& e) { fail(env, e.what()); }
}
extern "C" JNIEXPORT void JNICALL JNI_D4R(closeGpu)(JNIEnv*, jclass) {
    if (fixture) vkDeviceWaitIdle(fixture->vk.device);
    fixture.reset();
}
