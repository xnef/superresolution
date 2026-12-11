package io.homo.superresolution.common.upscale.algo.d4r;

import java.nio.file.Path;

public final class D4rModelProbe {
    public static void main(String[] args) throws Exception {
        if (System.getProperty("sr.d4r.k-ldr") != null) throw new AssertionError("Expected no explicit JVM argument");
        var expected = Path.of(args[0]).toRealPath();
        var actual = D4rModelPaths.resolve(false);
        if (!D4rModelPaths.complete(actual) || !actual.toRealPath().equals(expected))
            throw new AssertionError("Shared model not found: " + actual);
        D4rNative.load();
        System.out.println("Bundled JNI loaded; real K-LDR found with no JVM argument: " + actual);
    }
}
