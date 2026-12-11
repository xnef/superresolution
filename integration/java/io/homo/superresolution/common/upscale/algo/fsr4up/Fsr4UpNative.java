package io.homo.superresolution.common.upscale.algo.fsr4up;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;

final class Fsr4UpNative {
    private static final String DIR = "/assets/super_resolution/fsr4up/";
    private static final String DONOR = "amd_fidelityfx_upscaler_vk.so";
    private static final String BRIDGE = "libsr_fsr4up.so";
    private static boolean loaded;
    private Fsr4UpNative() {}

    static boolean bundled() {
        return Fsr4UpNative.class.getResource(DIR + BRIDGE) != null
                && Fsr4UpNative.class.getResource(DIR + DONOR) != null;
    }

    static synchronized void load() {
        if (loaded) return;
        try {
            Path dir = Files.createTempDirectory("sr-fsr4up-");
            dir.toFile().deleteOnExit();
            extract(dir, DONOR);
            System.load(extract(dir, BRIDGE).toAbsolutePath().toString());
            loaded = true;
        } catch (IOException e) {
            throw new IllegalStateException("Cannot unpack native FSR 4 for Vulkan", e);
        }
    }

    private static Path extract(Path dir, String name) throws IOException {
        try (var in = Fsr4UpNative.class.getResourceAsStream(DIR + name)) {
            if (in == null) throw new IOException("Missing FSR4Up dependency: " + name);
            Path target = dir.resolve(name);
            Files.copy(in, target);
            target.toFile().deleteOnExit();
            return target;
        }
    }

    static native long create(long physical, long device, int outWidth, int outHeight,
                              int maxRenderWidth, int maxRenderHeight, boolean hdr, boolean depthInverted,
                              boolean motionJittered, boolean autoExposure);
    static native void record(long ctx, long cmd, long[] images, int renderWidth, int renderHeight,
                              float jitterX, float jitterY, float motionX, float motionY, float frameTimeMillis,
                              float nearPlane, float farPlane, float verticalFovRadians, float preExposure,
                              float sharpness, boolean reset);
    static native void destroy(long ctx);
}
