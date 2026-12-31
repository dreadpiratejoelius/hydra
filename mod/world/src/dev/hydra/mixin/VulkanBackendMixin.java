package dev.hydra.mixin;

import dev.hydra.Headless;
import org.lwjgl.util.vma.VmaAllocatorCreateInfo;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.Pseudo;
import org.spongepowered.asm.mixin.Unique;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.ModifyArg;

/** The class changed package in 26.3, so it is named here for both. */
@Pseudo
@Mixin(targets = {
    "com.mojang.blaze3d.vulkan.VulkanBackend",
    "com.mojang.renderpearl.backend.vulkan.VulkanBackend"
})
abstract class VulkanBackendMixin {
    @Unique private static final long hydra$BLOCK_SIZE = 16L << 20;

    /** Graphics memory is reserved in blocks of up to 256 MB by default, which mostly stay empty in a hidden game. */
    @ModifyArg(
            method = "*",
            at = @At(value = "INVOKE", target = "Lorg/lwjgl/util/vma/Vma;vmaCreateAllocator(Lorg/lwjgl/util/vma/VmaAllocatorCreateInfo;Lorg/lwjgl/PointerBuffer;)I"),
            index = 0)
    private static VmaAllocatorCreateInfo hydra$smallBlocks(VmaAllocatorCreateInfo info) {
        return Headless.MANAGED ? info.preferredLargeHeapBlockSize(hydra$BLOCK_SIZE) : info;
    }
}
