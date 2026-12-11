package io.homo.superresolution.common.upscale.algo.d4r;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;

final class D4rNative {
    private static boolean loaded;
    private D4rNative() {}

    static synchronized void load() {
        if (loaded) return;
        String override = System.getProperty("sr.d4r.library", "");
        if (!override.isBlank()) {
            System.load(Path.of(override).toAbsolutePath().normalize().toString());
        } else {
            try {
                // The bridge uses $ORIGIN to resolve the matching engine packaged next to it.
                Path dir = Files.createTempDirectory("sr-d4r-");
                dir.toFile().deleteOnExit();
                extract(dir, "libd4r_engine.so");
                Path bridge = extract(dir, "libsr_d4r.so");
                System.load(bridge.toAbsolutePath().toString());
            } catch (IOException e) {
                throw new IllegalStateException("Cannot unpack D4R JNI library", e);
            }
        }
        loaded = true;
    }

    private static Path extract(Path dir, String name) throws IOException {
        try (var in = D4rNative.class.getResourceAsStream("/assets/super_resolution/d4r/" + name)) {
            if (in == null) throw new IOException("Missing packaged D4R dependency: " + name);
            Path file = dir.resolve(name);
            Files.copy(in, file);
            file.toFile().deleteOnExit();
            return file;
        }
    }

    static native long create(long physical, long device, String model, int outWidth, int outHeight,
                              int maxRenderWidth, int maxRenderHeight);
    static native void record(long ctx, long cmd, long[] images, int renderWidth, int renderHeight,
                              float jitterX, float jitterY, float motionX, float motionY,
                              boolean reset, boolean depthInverted, boolean motionJittered, boolean hdr);
    static native void destroy(long ctx);
}
