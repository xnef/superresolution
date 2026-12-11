package io.homo.superresolution.common.upscale.algo.d4r;

import org.lwjgl.PointerBuffer;
import org.lwjgl.system.MemoryStack;
import org.lwjgl.vulkan.*;

import java.nio.ByteBuffer;
import java.util.ArrayList;
import java.util.List;

import static org.lwjgl.system.MemoryUtil.memUTF8;
import static org.lwjgl.vulkan.VK10.*;
import static org.lwjgl.vulkan.VK11.*;
import static org.lwjgl.vulkan.VK12.*;
import static org.lwjgl.vulkan.VK13.*;

public final class D4rDevice {
    private static final String DOT = "VK_VALVE_shader_mixed_float_dot_product";
    private static final String BALLOT = "VK_AMD_shader_ballot";
    private static final String DERIVATIVES_KHR = "VK_KHR_compute_shader_derivatives";
    private static final String DERIVATIVES_NV = "VK_NV_compute_shader_derivatives";
    private static boolean ready;
    private static boolean fsr4UpReady;
    private D4rDevice() {}

    private static boolean platform() {
        return System.getProperty("os.name", "").equals("Linux")
                && System.getProperty("os.arch", "").equals("amd64");
    }

    public static boolean ready() { return ready; }
    public static boolean fsr4UpReady() { return fsr4UpReady; }

    public static int apiVersion(int fallback) {
        ready = fsr4UpReady = false;
        return platform() && VK.getInstanceVersionSupported() >= VK_API_VERSION_1_3
                ? VK_API_VERSION_1_3 : fallback;
    }

    public static VkDeviceCreateInfo prepare(VkDeviceCreateInfo info, VkPhysicalDevice physical) {
        ready = fsr4UpReady = false;
        if (!platform() || VK.getInstanceVersionSupported() < VK_API_VERSION_1_3) return info;
        // All structures borrowed by info must remain live until the upstream vkCreateDevice call.
        MemoryStack stack = MemoryStack.stackGet();
        var props = VkPhysicalDeviceProperties.calloc(stack);
        vkGetPhysicalDeviceProperties(physical, props);
        if (props.vendorID() != 0x1002 || props.apiVersion() < VK_API_VERSION_1_3) return info;

        var subgroup = VkPhysicalDeviceSubgroupSizeControlProperties.calloc(stack).sType$Default();
        var props2 = VkPhysicalDeviceProperties2.calloc(stack).sType$Default().pNext(subgroup.address());
        vkGetPhysicalDeviceProperties2(physical, props2);
        if (subgroup.minSubgroupSize() > 32 || subgroup.maxSubgroupSize() < 64
                || (subgroup.requiredSubgroupSizeStages() & VK_SHADER_STAGE_COMPUTE_BIT) == 0) return info;

        var f13 = VkPhysicalDeviceVulkan13Features.calloc(stack).sType$Default();
        var f12 = VkPhysicalDeviceVulkan12Features.calloc(stack).sType$Default().pNext(f13.address());
        var f11 = VkPhysicalDeviceVulkan11Features.calloc(stack).sType$Default().pNext(f12.address());
        var query = VkPhysicalDeviceFeatures2.calloc(stack).sType$Default().pNext(f11.address());
        vkGetPhysicalDeviceFeatures2(physical, query);
        if (!f12.shaderFloat16() || !f13.subgroupSizeControl() || !f13.maintenance4()
                || !query.features().shaderStorageImageExtendedFormats()) return info;

        var count = stack.ints(0);
        if (vkEnumerateDeviceExtensionProperties(physical, (ByteBuffer) null, count, null) != VK_SUCCESS) return info;
        List<String> supported = new ArrayList<>();
        // RADV advertises hundreds of extensions; the result list exceeds LWJGL's default stack.
        try (var extensions = VkExtensionProperties.calloc(count.get(0))) {
            if (vkEnumerateDeviceExtensionProperties(physical, (ByteBuffer) null, count, extensions) != VK_SUCCESS) return info;
            for (int i = 0; i < count.get(0); i++) supported.add(extensions.get(i).extensionNameString());
        }
        boolean d4r = supported.contains(DOT) && supported.contains(BALLOT)
                && f11.storageBuffer16BitAccess() && f12.vulkanMemoryModel()
                && f13.computeFullSubgroups() && query.features().shaderInt16();
        String derivativeExt = supported.contains(DERIVATIVES_KHR) ? DERIVATIVES_KHR
                : supported.contains(DERIVATIVES_NV) ? DERIVATIVES_NV : null;
        // The NV and KHR feature structs are ABI aliases; LWJGL 3.3.4 exposes the NV name.
        var derivativeFeatures = VkPhysicalDeviceComputeShaderDerivativesFeaturesNV.calloc(stack).sType$Default();
        if (derivativeExt != null) {
            f13.pNext(derivativeFeatures.address());
            vkGetPhysicalDeviceFeatures2(physical, query);
        }
        boolean fsr4 = derivativeExt != null && derivativeFeatures.computeDerivativeGroupLinear()
                && f13.shaderIntegerDotProduct() && f12.shaderInt8()
                && query.features().shaderStorageImageWriteWithoutFormat();
        if (!d4r && !fsr4) return info;

        // The pinned upstream binary places Features2 and Vulkan12Features at the head of this chain.
        var root = VkPhysicalDeviceFeatures2.createSafe(info.pNext());
        if (root == null || root.sType() != VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2) return info;
        var core12 = VkPhysicalDeviceVulkan12Features.createSafe(root.pNext());
        if (core12 == null || core12.sType() != VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_2_FEATURES) return info;
        // Use the individual structs: Vulkan13Features may not coexist with the upstream
        // synchronization2 / dynamic-rendering feature structs already on this device chain.
        long tail = core12.pNext();
        if (fsr4) {
            VkBaseOutStructure chain = VkBaseOutStructure.createSafe(tail);
            while (chain != null && chain.sType() != VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_SHADER_INTEGER_DOT_PRODUCT_FEATURES)
                chain = chain.pNext();
            if (chain == null) {
                tail = VkPhysicalDeviceShaderIntegerDotProductFeatures.calloc(stack).sType$Default()
                        .pNext(tail).shaderIntegerDotProduct(true).address();
            } else {
                VkPhysicalDeviceShaderIntegerDotProductFeatures.create(chain.address()).shaderIntegerDotProduct(true);
            }
            tail = VkPhysicalDeviceComputeShaderDerivativesFeaturesNV.calloc(stack).sType$Default()
                    .pNext(tail).computeDerivativeGroupLinear(true).address();
            core12.shaderInt8(true);
            root.features().shaderStorageImageWriteWithoutFormat(true);
        }
        var maintenance = VkPhysicalDeviceMaintenance4Features.calloc(stack).sType$Default()
                .pNext(tail).maintenance4(true);
        var subgroupFeatures = VkPhysicalDeviceSubgroupSizeControlFeatures.calloc(stack).sType$Default()
                .pNext(maintenance.address()).subgroupSizeControl(true).computeFullSubgroups(f13.computeFullSubgroups());
        tail = subgroupFeatures.address();
        if (d4r) {
            tail = VkPhysicalDevice16BitStorageFeatures.calloc(stack).sType$Default()
                    .pNext(tail).storageBuffer16BitAccess(true).address();
            core12.vulkanMemoryModel(true).vulkanMemoryModelDeviceScope(f12.vulkanMemoryModelDeviceScope());
            root.features().shaderInt16(true);
        }
        core12.pNext(tail).shaderFloat16(true);
        root.features().shaderStorageImageExtendedFormats(true);

        PointerBuffer previous = info.ppEnabledExtensionNames();
        int originalCount = previous == null ? 0 : previous.remaining();
        List<String> needed = new ArrayList<>();
        if (d4r) needed.addAll(List.of(DOT, BALLOT));
        if (fsr4) needed.add(derivativeExt);
        for (int i = 0; i < originalCount; i++) needed.remove(memUTF8(previous.get(previous.position() + i)));
        PointerBuffer result = stack.mallocPointer(originalCount + needed.size());
        for (int i = 0; i < originalCount; i++) result.put(previous.get(previous.position() + i));
        for (String extension : needed) result.put(stack.UTF8(extension));
        info.ppEnabledExtensionNames(result.flip());
        ready = d4r;
        fsr4UpReady = fsr4;
        return info;
    }
}
