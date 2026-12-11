package io.homo.superresolution.common.upscale.algo.fsr4up;

public final class Fsr4UpPackagedProbe {
    public static void main(String[] args) {
        if (!Fsr4UpNative.bundled()) throw new AssertionError("FSR4Up libraries not bundled");
        Fsr4UpNative.load();
        try {
            Fsr4UpNative.create(0, 0, 640, 360, 426, 240, false, false, false, false);
            throw new AssertionError("Invalid Vulkan handles were accepted");
        } catch (IllegalArgumentException | IllegalStateException expected) {
            System.out.println("Bundled FSR4Up JNI/provider loaded and rejected invalid Vulkan handles: " + expected.getMessage());
        }
        Fsr4UpNative.destroy(0);
    }
}
