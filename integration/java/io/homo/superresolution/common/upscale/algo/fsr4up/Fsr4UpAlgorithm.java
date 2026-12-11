package io.homo.superresolution.common.upscale.algo.fsr4up;

import io.homo.superresolution.api.interop.InteropResourceRequirement;
import io.homo.superresolution.api.registry.AlgorithmDescription;
import io.homo.superresolution.api.registry.AlgorithmRegistry;
import io.homo.superresolution.api.utils.Requirement;
import io.homo.superresolution.common.config.SuperResolutionConfig;
import io.homo.superresolution.common.upscale.AlgorithmDescriptions;
import io.homo.superresolution.common.upscale.algo.d4r.D4rDevice;
import io.homo.superresolution.common.upscale.interoplayer.*;
import io.homo.superresolution.core.graphics.impl.texture.TextureFormat;
import io.homo.superresolution.core.graphics.vulkan.VulkanTexture;

import java.util.Arrays;
import java.util.List;

import static io.homo.superresolution.api.interop.InteropResourceRequirement.Presence.*;
import static io.homo.superresolution.api.interop.InteropResourceRequirement.SizeSource.*;
import static io.homo.superresolution.api.interop.InteropResourceRequirement.FormatSource.Fixed;
import static io.homo.superresolution.api.interop.InteropResourceType.*;
import static io.homo.superresolution.srapi.SRRenderApiType.*;
import static org.lwjgl.vulkan.VK10.*;

public final class Fsr4UpAlgorithm extends VulkanInteropAlgorithm {
    private long context;
    private final long[] images = new long[25];

    public static void register() {
        if (!Fsr4UpNative.bundled()) return;
        AlgorithmRegistry.registry(AlgorithmDescription.builder(Fsr4UpAlgorithm.class)
                .codeName("fsr4up_vk").briefName("FSR 4 (Vulkan Linux)")
                .displayName("AMD FSR 4.1.2 — fsr4up-vk (Linux INT8)")
                .graphicsPath(OPENGL, VULKAN)
                .requirement(Requirement.nothing().requireVulkan(true)
                        .requiredGlExtension("GL_EXT_memory_object_fd")
                        .requiredGlExtension("GL_EXT_semaphore_fd")
                        .isTrue(D4rDevice::fsr4UpReady))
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
                InteropResourceRequirement.input(Exposure, Optional, OneByOne, Fixed, TextureFormat.R32F),
                InteropResourceRequirement.output(OutputColor, OutputSize, Fixed, TextureFormat.RGBA16F));
    }

    @Override protected void createAlgorithmContext(InteropResourceAccess resources) {
        if (!D4rDevice.fsr4UpReady()) throw new IllegalStateException("FSR 4 INT8 requires supported AMD RADV / Vulkan 1.3");
        VulkanTexture color = (VulkanTexture) resources.executionTexture(Color);
        VulkanTexture output = (VulkanTexture) resources.outputTexture();
        var device = output.getDevice();
        Fsr4UpNative.load();
        context = Fsr4UpNative.create(device.getPhysicalDevice().address(), device.getVkDevice().address(),
                output.getWidth(), output.getHeight(), color.getWidth(), color.getHeight(),
                initDesc.isHdrInput(), initDesc.isDepthInverted(), initDesc.isMotionJittered(), initDesc.isAutoExposure());
    }

    @Override protected void destroyAlgorithmContext() {
        // InteropAlgorithm has waited for this provider's Vulkan and OpenGL users.
        if (context == 0) return;
        Fsr4UpNative.destroy(context);
        context = 0;
    }

    @Override protected boolean dispatchAlgorithm(InteropDispatchResource<VulkanCommandContext> frame) {
        if (context == 0) return false;
        var f = frame.frameData();
        encode((VulkanTexture) frame.texture(Color), 0, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        encode((VulkanTexture) frame.texture(Depth), 5, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        encode((VulkanTexture) frame.texture(MotionVectors), 10, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        encode((VulkanTexture) frame.outputTexture(), 15, VK_IMAGE_LAYOUT_GENERAL);
        if (frame.has(Exposure)) encode((VulkanTexture) frame.texture(Exposure), 20, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        else Arrays.fill(images, 20, 25, 0L);
        Fsr4UpNative.record(context, frame.commandContext().nativeHandle(), images,
                f.renderWidth(), f.renderHeight(), f.jitterOffset().x, f.jitterOffset().y,
                f.renderWidth(), f.renderHeight(), f.frameTimeDelta(), f.cameraNear(), f.cameraFar(),
                (float) Math.toRadians(f.verticalFov()), f.preExposure(), SuperResolutionConfig.getSharpness(),
                consumeHistoryReset());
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
