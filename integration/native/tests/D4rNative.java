package io.homo.superresolution.common.upscale.algo.d4r;

public final class D4rNative {
    static native long create(long physical, long device, String model, int outWidth, int outHeight,
                              int maxRenderWidth, int maxRenderHeight);
    static native void record(long ctx, long cmd, long[] images, int renderWidth, int renderHeight,
                              float jitterX, float jitterY, float motionX, float motionY,
                              boolean reset, boolean depthInverted, boolean motionJittered, boolean hdr);
    static native void destroy(long ctx);

    static void reject(Class<? extends RuntimeException> type, String message, Runnable call) {
        try {
            call.run();
        } catch (RuntimeException e) {
            if (type.isInstance(e) && e.getMessage().contains(message)) return;
            throw new AssertionError("Expected " + type.getSimpleName() + ": " + message, e);
        }
        throw new AssertionError("Expected " + type.getSimpleName() + ": " + message);
    }

    static native long[] openGpu(); // physical, device, recording command, then 20 image fields
    static native void readGpu();  // submit and assert finite, changed output; includes fence wait
    static native void closeGpu();

    static void gpu(String[] args) {
        System.load(args[2]);
        long[] fixture = openGpu();
        long ctx = 0;
        try {
            ctx = create(fixture[0], fixture[1], args[3], 512, 512, 256, 256);
            if (ctx == 0) throw new AssertionError("Expected a live K context");
            if (args[1].equals("gpu-create")) return;
            long[] images = java.util.Arrays.copyOfRange(fixture, 3, 23);
            boolean hdr = Boolean.parseBoolean(args[4]);
            final long context = ctx;
            String mode = args[1];
            if (mode.equals("gpu-record") || mode.equals("gpu-invalid")) {
                reject(IllegalArgumentException.class, "model variant", () -> record(context, fixture[2], images,
                        256, 256, 0, 0, 256, 256, true, false, false, !hdr));
                long[] invalid = images.clone();
                invalid[9] |= 4; // add stencil to the valid color aspect of the R32F depth plane
                reject(IllegalArgumentException.class, "depth aspect", () -> record(context, fixture[2], invalid,
                        256, 256, 0, 0, 256, 256, true, false, false, hdr));
                invalid[9] = images[9];
                invalid[17] = 50; // VK_FORMAT_B8G8R8A8_SRGB; driver must never see it
                reject(IllegalArgumentException.class, "output format", () -> record(context, fixture[2], invalid,
                        256, 256, 0, 0, 256, 256, true, false, false, hdr));
            }
            if (!mode.equals("gpu-invalid") && !mode.equals("gpu-destroy")) {
                record(ctx, fixture[2], images, 256, 256, -.125f, .25f, 256, 256, true, false, true, hdr);
                record(ctx, fixture[2], images, 256, 256, .25f, -.125f, 256, 256, false, false, true, hdr);
                readGpu();
            }
        } finally {
            try {
                if (ctx != 0) destroy(ctx);
            } finally {
                closeGpu();
            }
        }
        if (ctx != 0) {
            final long stale = ctx;
            reject(IllegalStateException.class, "context", () -> record(stale, 1, new long[20],
                    256, 256, 0, 0, 0, 0, false, true, false, false));
            destroy(stale); // deliberately idempotent
        }
    }

    public static void main(String[] args) {
        System.load(args[0]);
        switch (args[1]) {
            case "null-model" -> reject(IllegalArgumentException.class, "model", () -> create(1, 1, null, 512, 512, 256, 256));
            case "invalid-size" -> reject(IllegalArgumentException.class, "dimensions", () -> create(1, 1, "unused", 255, 512, 256, 256));
            case "null-vk" -> reject(IllegalArgumentException.class, "Vulkan", () -> create(0, 0, "unused", 512, 512, 256, 256));
            case "gpu-create", "gpu-draw", "gpu-record", "gpu-invalid", "gpu-destroy" -> gpu(args);
            default -> throw new AssertionError("Unknown probe " + args[1]);
        }
        System.out.println("PASS " + args[1]);
    }
}
