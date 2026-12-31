package dev.hydra.mixin;

import com.mojang.blaze3d.platform.Window;
import dev.hydra.Headless;
import net.minecraft.client.Minecraft;
import org.lwjgl.sdl.SDLVideo;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.injection.At;
import org.spongepowered.asm.mixin.injection.Inject;
import org.spongepowered.asm.mixin.injection.ModifyArg;
import org.spongepowered.asm.mixin.injection.callback.CallbackInfo;

@Mixin(Window.class)
abstract class WindowMixin {
    @ModifyArg(method = "createWindow", index = 3, at = @At(value = "INVOKE",
            target = "Lcom/mojang/renderpearl/api/device/GpuBackend;createWindow(Ljava/lang/String;IIJ)J"))
    private long hydra$startHidden(long flags) {
        return Headless.active() ? flags | SDLVideo.SDL_WINDOW_HIDDEN : flags;
    }

    /** Closing a managed window sends the account back to the background; the launcher's Stop button quits. */
    @Inject(method = "requestClose", at = @At("HEAD"), cancellable = true)
    private void hydra$closeMeansHide(CallbackInfo ci) {
        if (Headless.MANAGED) {
            Headless.hide(Minecraft.getInstance());
            ci.cancel();
        }
    }
}
