package io.homo.superresolution.common.upscale.algo.fsr4up;

import java.util.Arrays;

public final class Fsr4UpNative {
    static native long create(long physical, long device, int outWidth, int outHeight,
        int maxRenderWidth, int maxRenderHeight, boolean hdr, boolean depthInverted,
        boolean motionJittered, boolean autoExposure);
    static native void record(long ctx, long cmd, long[] images, int renderWidth, int renderHeight,
        float jitterX, float jitterY, float motionX, float motionY, float frameTimeMillis,
        float nearPlane, float farPlane, float verticalFovRadians, float preExposure, float sharpness,
        boolean reset);
    static native void destroy(long ctx);

    private static void invalid(Runnable operation, String message) {
        try {
            operation.run();
        } catch (IllegalArgumentException ex) {
            if (ex.getMessage().contains(message)) return;
            throw new AssertionError("Expected " + message + ", got " + ex.getMessage(), ex);
        }
        throw new AssertionError("Expected IllegalArgumentException: " + message);
    }

    private static native long[] openGpu();
    private static native void beginFrame();
    private static native void readFrame();
    private static native void closeGpu();

    private static void gpu(String mode, String fixture) {
        System.load(fixture);
        long[] vk = openGpu();
        long ctx = 0;
        try {
            if (mode.equals("gpu-no-provider")) {
                try {
                    ctx = create(vk[0], vk[1], 512, 512, 256, 256, false, false, false, false);
                } catch (IllegalStateException ex) {
                    if (ex.getMessage().contains("NO_PROVIDER")) return;
                    throw ex;
                }
                throw new AssertionError("Expected a NO_PROVIDER diagnostic");
            }
            boolean auto = mode.equals("gpu-auto-exposure");
            ctx = create(vk[0], vk[1], 512, 512, 256, 256, auto, auto, auto, auto);
            if (ctx == 0) throw new AssertionError("Expected a real FSR4Up Vulkan context");
            if (mode.equals("gpu-create")) return;
            long[] images = Arrays.copyOfRange(vk, 3, 28);
            final long context = ctx;
            final long command = vk[2];
            if (mode.equals("gpu-null-array")) { invalid(() -> frame(context, command, null, 256, 1, 0, true), "25"); return; }
            if (mode.equals("gpu-render-size")) { invalid(() -> frame(context, command, images, 257, 1, 0, true), "dimensions"); return; }
            if (mode.equals("gpu-pre-exposure")) { invalid(() -> frame(context, command, images, 256, 0, 0, true), "preExposure"); return; }
            long[] bad = images.clone();
            switch (mode) {
                case "gpu-bad-exposure" -> { bad[22] = 0; invalid(() -> frame(context, command, bad, 256, 1, 0, true), "exposure"); return; }
                case "gpu-bad-output" -> { bad[18] = images[3]; invalid(() -> frame(context, command, bad, 256, 1, 0, true), "output"); return; }
                case "gpu-alias" -> { bad[0] = images[15]; invalid(() -> frame(context, command, bad, 256, 1, 0, true), "alias"); return; }
                case "gpu-closed" -> {
                    destroy(ctx);
                    ctx = 0;
                    destroy(context);
                    try { frame(context, command, images, 256, 1, 0, true); }
                    catch (IllegalStateException ex) { if (ex.getMessage().contains("closed")) return; throw ex; }
                    throw new AssertionError("Expected a closed-context diagnostic");
                }
                case "gpu-no-cmd" -> { invalid(() -> frame(context, 0, images, 256, 1, 0, true), "command"); return; }
            }
            // Optional explicit exposure on alternating ordinary frames. Auto exposure uses no texture.
            long[] absent = images.clone();
            Arrays.fill(absent, 20, 25, 0L);
            final int count = auto ? 2 : 17; // exercise descriptor/view ring wrap (16 slots)
            for (int i = 0; i < count; ++i) {
                beginFrame();
                frame(context, command, auto || i % 2 == 0 ? absent : images,
                        256, 1, i % 2 == 0 ? 0 : 0.25f, i == 0 || i == 11);
                readFrame();
            }
        } finally {
            if (ctx != 0) destroy(ctx);
            closeGpu();
        }
    }

    private static void frame(long ctx, long cmd, long[] images, int renderWidth, float preExposure, float sharpness, boolean reset) {
        record(ctx, cmd, images, renderWidth, 256, 0.125f, -0.25f, renderWidth, 256,
                16.6667f, 0.05f, 1024, 1.22f, preExposure, sharpness, reset);
    }

    public static void main(String[] args) {
        System.load(args[0]);
        switch (args[1]) {
            case "null-create" -> invalid(() -> create(0, 0, 512, 512, 256, 256, false, false, false, false), "Vulkan handles");
            case "gpu-create", "gpu-no-provider", "gpu-record", "gpu-auto-exposure", "gpu-null-array",
                 "gpu-render-size", "gpu-pre-exposure", "gpu-bad-exposure", "gpu-bad-output", "gpu-alias",
                 "gpu-closed", "gpu-no-cmd" -> gpu(args[1], args[2]);
            case "invalid-size" -> invalid(() -> create(1, 1, 512, 512, -1, 256, false, false, false, false), "dimensions");
            default -> throw new AssertionError("Unknown test: " + Arrays.toString(args));
        }
        System.out.println("PASS " + args[1]);
    }
}
