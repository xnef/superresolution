package io.homo.superresolution.common.upscale.algo.d4r;

public final class D4rPackagedProbe {
    public static void main(String[] args) {
        D4rNative.load();
        try {
            D4rNative.create(0, 0, null, 512, 512, 256, 256);
            throw new AssertionError("JNI create accepted a null model");
        } catch (IllegalArgumentException expected) {
            System.out.println("Packaged JNI + bundled D4R engine loaded; native validation exercised.");
        }
        D4rNative.destroy(0);
    }
}
