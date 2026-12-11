import io.homo.superresolution.common.upscale.algo.d4r.D4rDevice;
import org.lwjgl.system.MemoryStack;
import org.lwjgl.vulkan.*;
import static org.lwjgl.vulkan.VK10.*;
import static org.lwjgl.vulkan.VK12.*;
import static org.lwjgl.vulkan.VK13.*;

public final class D4rDeviceProbe {
    private static void ok(int result) { if (result != VK_SUCCESS) throw new IllegalStateException("VkResult " + result); }
    public static void main(String[] args) {
        try (var stack = MemoryStack.stackPush()) {
            var application = VkApplicationInfo.calloc(stack).sType$Default().apiVersion(D4rDevice.apiVersion(VK_API_VERSION_1_2));
            if (application.apiVersion() != VK_API_VERSION_1_3) throw new IllegalStateException("expected Vulkan 1.3");
            var instanceInfo = VkInstanceCreateInfo.calloc(stack).sType$Default().pApplicationInfo(application);
            var out = stack.mallocPointer(1);
            ok(vkCreateInstance(instanceInfo, null, out));
            var instance = new VkInstance(out.get(0), instanceInfo);
            try {
                var count = stack.ints(0);
                ok(vkEnumeratePhysicalDevices(instance, count, null));
                var adapters = stack.mallocPointer(count.get(0));
                ok(vkEnumeratePhysicalDevices(instance, count, adapters));
                for (int i = 0; i < count.get(0); i++) {
                    var physical = new VkPhysicalDevice(adapters.get(i), instance);
                    var properties = VkPhysicalDeviceProperties.calloc(stack);
                    vkGetPhysicalDeviceProperties(physical, properties);
                    if (properties.vendorID() != 0x1002) continue;
                    var familyCount = stack.ints(0);
                    vkGetPhysicalDeviceQueueFamilyProperties(physical, familyCount, null);
                    var families = VkQueueFamilyProperties.calloc(familyCount.get(0), stack);
                    vkGetPhysicalDeviceQueueFamilyProperties(physical, familyCount, families);
                    for (int n = 0; n < familyCount.get(0); n++) {
                        if ((families.get(n).queueFlags() & VK_QUEUE_COMPUTE_BIT) == 0) continue;
                        var queue = VkDeviceQueueCreateInfo.calloc(1, stack).sType$Default()
                                .queueFamilyIndex(n).pQueuePriorities(stack.floats(1.0f));
                        var twelve = VkPhysicalDeviceVulkan12Features.calloc(stack).sType$Default();
                        var features = VkPhysicalDeviceFeatures2.calloc(stack).sType$Default().pNext(twelve.address());
                        var info = VkDeviceCreateInfo.calloc(stack).sType$Default().pQueueCreateInfos(queue).pNext(features.address());
                        D4rDevice.prepare(info, physical);
                        if (!D4rDevice.ready()) throw new IllegalStateException("D4R device flags were not enabled");
                        if (args.length > 0 && args[0].equals("fsr4up") && !D4rDevice.fsr4UpReady())
                            throw new IllegalStateException("FSR4Up device flags were not enabled");
                        ok(vkCreateDevice(physical, info, null, out));
                        var device = new VkDevice(out.get(0), physical, info);
                        vkDestroyDevice(device, null);
                        System.out.println("D4R device feature chain accepted: " + properties.deviceNameString());
                        return;
                    }
                }
                throw new IllegalStateException("no AMD compute device");
            } finally { vkDestroyInstance(instance, null); }
        }
    }
}
