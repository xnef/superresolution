package io.homo.superresolution.common.upscale.algo.d4r;

import io.homo.superresolution.api.interop.InteropResourceRequirement;
import io.homo.superresolution.api.registry.AlgorithmDescription;
import io.homo.superresolution.api.registry.AlgorithmRegistry;
import io.homo.superresolution.api.utils.Requirement;
import io.homo.superresolution.common.upscale.AlgorithmDescriptions;
import io.homo.superresolution.common.upscale.interoplayer.*;
import io.homo.superresolution.core.graphics.impl.texture.TextureFormat;
import io.homo.superresolution.core.graphics.vulkan.VulkanDevice;
import io.homo.superresolution.core.graphics.vulkan.VulkanTexture;

import java.nio.file.Files;
import java.nio.file.Path;
import java.util.List;

import static io.homo.superresolution.api.interop.InteropResourceRequirement.Presence.Required;
import static io.homo.superresolution.api.interop.InteropResourceRequirement.SizeSource.*;
import static io.homo.superresolution.api.interop.InteropResourceRequirement.FormatSource.Fixed;
import static io.homo.superresolution.api.interop.InteropResourceType.*;
import static io.homo.superresolution.srapi.SRRenderApiType.*;
import static org.lwjgl.vulkan.VK10.*;

public final class D4rAlgorithm extends VulkanInteropAlgorithm {
    private long context;
    private VulkanDevice device;
    private final long[] images = new long[20];

    public static void destroyPrevious(io.homo.superresolution.api.AbstractAlgorithm previous) {
        if (previous != null) previous.destroy();
    }

    public static void register() {
        AlgorithmRegistry.registry(AlgorithmDescription.builder(D4rAlgorithm.class)
                .codeName("d4r").briefName("D4R").displayName("D4R (DLSS for Radeon)")
                .graphicsPath(OPENGL, VULKAN)
                .requirement(Requirement.nothing().requireVulkan(true)
                        .requiredGlExtension("GL_EXT_memory_object_fd")
                        .requiredGlExtension("GL_EXT_semaphore_fd")
                        .isTrue(() -> D4rDevice.ready() && D4rModelPaths.complete(D4rModelPaths.resolve(false))))
                .supportJitter(true)
                .qualityPresets(AlgorithmDescriptions.DLSS.qualityPresets.stream()
                        .filter(preset -> preset.getUpscaleRatio() <= 2.0f).toList())
                .customUpscaleRatio(false).build());
    }

    @Override protected List<InteropResourceRequirement> getInteropResourceRequirements() {
        return List.of(
                InteropResourceRequirement.input(Color, Required, RenderSize, Fixed, TextureFormat.RGBA16F),
                InteropResourceRequirement.input(Depth, Required, RenderSize, Fixed, TextureFormat.R32F),
                InteropResourceRequirement.input(MotionVectors, Required, RenderSize, Fixed, TextureFormat.RG16F),
                InteropResourceRequirement.output(OutputColor, OutputSize, Fixed, TextureFormat.RGBA16F));
    }

    @Override protected void createAlgorithmContext(InteropResourceAccess resources) {
        if (!D4rDevice.ready()) throw new IllegalStateException("D4R requires supported AMD RADV / Vulkan 1.3");
        Path path = D4rModelPaths.resolve(initDesc.isHdrInput());
        if (!D4rModelPaths.complete(path)) throw new IllegalStateException("D4R preset K model is missing: " + path);
        VulkanTexture color = (VulkanTexture) resources.executionTexture(Color);
        VulkanTexture output = (VulkanTexture) resources.outputTexture();
        device = output.getDevice();
        D4rNative.load();
        context = D4rNative.create(device.getPhysicalDevice().address(), device.getVkDevice().address(),
                path.toString(), output.getWidth(), output.getHeight(), color.getWidth(), color.getHeight());
    }

    @Override protected void destroyAlgorithmContext() {
        // InteropAlgorithm has already drained users before destroying its textures.
        if (context != 0) {
            D4rNative.destroy(context);
            context = 0;
        }
        device = null;
    }

    @Override protected boolean dispatchAlgorithm(InteropDispatchResource<VulkanCommandContext> frame) {
        if (context == 0) return false;
        var f = frame.frameData();
        encode((VulkanTexture) frame.texture(Color), 0, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        encode((VulkanTexture) frame.texture(Depth), 5, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        encode((VulkanTexture) frame.texture(MotionVectors), 10, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        encode((VulkanTexture) frame.outputTexture(), 15, VK_IMAGE_LAYOUT_GENERAL);
        // OpenGLToVulkanInterop signals the exported inputs in SHADER_READ_ONLY and output in GENERAL.
        D4rNative.record(context, frame.commandContext().nativeHandle(), images,
                f.renderWidth(), f.renderHeight(), f.jitterOffset().x, f.jitterOffset().y,
                f.renderWidth(), f.renderHeight(), consumeHistoryReset(), initDesc.isDepthInverted(),
                initDesc.isMotionJittered(), initDesc.isHdrInput());
        return true;
    }

    private void encode(VulkanTexture texture, int index, int layout) {
        images[index] = texture.handle();
        images[index + 1] = texture.getImageView();
        images[index + 2] = texture.getTextureFormat().vk();
        images[index + 3] = layout;
        images[index + 4] = texture.getAspectMask();
    }
}
