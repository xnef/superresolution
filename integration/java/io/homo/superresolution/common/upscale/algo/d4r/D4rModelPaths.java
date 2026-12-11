package io.homo.superresolution.common.upscale.algo.d4r;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

final class D4rModelPaths {
    private D4rModelPaths() {}

    static Path resolve(boolean hdr) {
        String profile = hdr ? "k" : "k-ldr";
        String override = System.getProperty("sr.d4r." + profile, "");
        if (!override.isBlank()) return Path.of(override).toAbsolutePath().normalize();
        Path local = Path.of("d4r", "engine", profile).toAbsolutePath().normalize();
        if (complete(local)) return local;
        String xdg = System.getenv("XDG_DATA_HOME");
        Path data = xdg == null || xdg.isBlank() || !Path.of(xdg).isAbsolute()
                ? Path.of(System.getProperty("user.home"), ".local", "share") : Path.of(xdg);
        return data.resolve(Path.of("super-resolution", "d4r", "engine", profile)).normalize();
    }

    static boolean complete(Path path) {
        return List.of("model.json", "weights.bin", "offsets.bin", "lut.bin", "input_k.spv", "output_k.spv", "enc0_dot2.spv")
                .stream().allMatch(name -> Files.isRegularFile(path.resolve(name)));
    }
}
