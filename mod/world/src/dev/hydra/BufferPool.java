package dev.hydra;

/** Added to the game's pool of chunk building buffers. */
public interface BufferPool {
    /** True when no thread is building a chunk. */
    boolean hydra$idle();

    void hydra$freeUnused();
}
