import jdk.internal.org.objectweb.asm.*;
import java.nio.file.*;
import java.util.zip.ZipFile;
import static jdk.internal.org.objectweb.asm.Opcodes.*;

// Keep the published NeoForge mappings, mixins, and bundled dependencies unchanged.
// This transformer accepts exactly one pinned upstream JAR (checked in build.py).
public final class PatchJar {
    private static final String BASE = "io/homo/superresolution/";
    private static final String D4R = BASE + "common/upscale/algo/d4r/";
    private static final String REG = BASE + "common/upscale/AlgorithmDescriptions";
    private static final String VK = BASE + "core/graphics/vulkan/VkRenderSystem";
    private static final String APP = BASE + "common/SuperResolution";
    private static final String ALGO = BASE + "api/AbstractAlgorithm";

    public static void main(String[] args) throws Exception {
        try (ZipFile jar = new ZipFile(args[0])) {
            for (String name : new String[]{REG, VK, APP}) {
                byte[] original;
                try (var in = jar.getInputStream(jar.getEntry(name + ".class"))) { original = in.readAllBytes(); }
                int[] hits = new int[4];
                var reader = new ClassReader(original);
                var writer = new ClassWriter(reader, ClassWriter.COMPUTE_MAXS);
                reader.accept(new ClassVisitor(ASM8, writer) {
                    @Override public MethodVisitor visitMethod(int access, String mn, String md, String signature, String[] ex) {
                        var method = super.visitMethod(access, mn, md, signature, ex);
                        return new MethodVisitor(ASM8, method) {
                            @Override public void visitInsn(int opcode) {
                                if (name.equals(REG) && mn.equals("registryAlgorithms") && md.equals("()V") && opcode == RETURN) {
                                    super.visitMethodInsn(INVOKESTATIC, D4R + "D4rAlgorithm", "register", "()V", false);
                                    super.visitMethodInsn(INVOKESTATIC, BASE + "common/upscale/algo/fsr4up/Fsr4UpAlgorithm", "register", "()V", false);
                                    hits[0]++;
                                }
                                super.visitInsn(opcode);
                            }
                            @Override public void visitMethodInsn(int opcode, String owner, String call, String descriptor, boolean itf) {
                                if (name.equals(VK) && mn.equals("createInstance") && owner.equals("org/lwjgl/vulkan/VkApplicationInfo")
                                        && call.equals("apiVersion") && descriptor.equals("(I)Lorg/lwjgl/vulkan/VkApplicationInfo;")) {
                                    super.visitMethodInsn(INVOKESTATIC, D4R + "D4rDevice", "apiVersion", "(I)I", false);
                                    hits[1]++;
                                }
                                if (name.equals(APP) && mn.equals("createAlgorithm") && opcode == INVOKEVIRTUAL
                                        && owner.equals(ALGO) && call.equals("destroy") && descriptor.equals("()V")
                                        && ++hits[3] == 2) {
                                    super.visitMethodInsn(INVOKESTATIC, D4R + "D4rAlgorithm", "destroyPrevious", "(L" + ALGO + ";)V", false);
                                    return;
                                }
                                super.visitMethodInsn(opcode, owner, call, descriptor, itf);
                                if (name.equals(VK) && mn.equals("createLogicalDeviceWithCapabilities")
                                        && md.startsWith("(Lorg/lwjgl/vulkan/VkPhysicalDevice;)")
                                        && owner.equals("org/lwjgl/vulkan/VkDeviceCreateInfo") && call.equals("pEnabledFeatures")
                                        && descriptor.equals("(Lorg/lwjgl/vulkan/VkPhysicalDeviceFeatures;)Lorg/lwjgl/vulkan/VkDeviceCreateInfo;")) {
                                    super.visitVarInsn(ALOAD, 1);
                                    super.visitMethodInsn(INVOKESTATIC, D4R + "D4rDevice", "prepare",
                                            "(Lorg/lwjgl/vulkan/VkDeviceCreateInfo;Lorg/lwjgl/vulkan/VkPhysicalDevice;)Lorg/lwjgl/vulkan/VkDeviceCreateInfo;", false);
                                    hits[2]++;
                                }
                            }
                        };
                    }
                }, 0);
                if (name.equals(REG) ? hits[0] != 1 : name.equals(VK) ? hits[1] != 1 || hits[2] != 1 : hits[3] != 2)
                    throw new IllegalStateException("Expected exactly one of each injection site in " + name);
                var out = Path.of(args[1], name + ".class");
                Files.createDirectories(out.getParent());
                Files.write(out, writer.toByteArray());
            }
        }
    }
}
