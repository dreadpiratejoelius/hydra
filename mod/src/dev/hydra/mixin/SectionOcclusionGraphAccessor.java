package dev.hydra.mixin;

import it.unimi.dsi.fastutil.longs.LongOpenHashSet;
import net.minecraft.client.renderer.SectionOcclusionGraph;
import org.spongepowered.asm.mixin.Mixin;
import org.spongepowered.asm.mixin.gen.Accessor;

@Mixin(SectionOcclusionGraph.class)
public interface SectionOcclusionGraphAccessor {
    @Accessor("loadedChunks")
    LongOpenHashSet hydra$loadedChunks();

    @Accessor("emptySections")
    LongOpenHashSet hydra$emptySections();
}
