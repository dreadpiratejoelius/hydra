package dev.hydra;

import java.io.IOException;
import java.nio.file.Files;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.nio.file.StandardCopyOption;

/**
 * A picture of the game for the launcher's grid: the last frame when it is hidden, and later ones on request. For those
 * the game draws unseen until the world is complete again. Game thread only.
 */
public final class Picture {
    private static final Path FILE = Paths.get("hydra-picture.png");
    private static final int MIN_FRAMES = 20;
    private static final int SETTLED_FRAMES = 5;
    private static final long MAX_DRAW_NANOS = 4_000_000_000L;
    private static final long MAX_READ_NANOS = 3_000_000_000L;

    private enum State { IDLE, DRAWING, READING }

    private static State state = State.IDLE;
    private static long since;
    private static int frames;
    private static int settledFrames;

    private Picture() {}

    /** True while the game has to keep drawing, even though it is hidden. */
    static boolean pending() {
        return state != State.IDLE;
    }

    /** Draws the hidden game until everything is there, then takes the picture. */
    static void request() {
        if (state == State.IDLE) {
            state = State.DRAWING;
            since = System.nanoTime();
            frames = 0;
            settledFrames = 0;
        }
    }

    /** Takes the picture from the frame that was drawn last. */
    static void takeLastFrame() {
        if (state != State.READING) {
            read();
        }
    }

    /** The game is about to be seen, so there is no need to draw for a picture. */
    static void cancel() {
        if (state == State.DRAWING) {
            state = State.IDLE;
        }
    }

    public static void frameDrawn() {
        if (state == State.DRAWING) {
            frames++;
            settledFrames = Camera.settled() ? settledFrames + 1 : 0;
            if ((frames >= MIN_FRAMES && settledFrames >= SETTLED_FRAMES) || System.nanoTime() - since > MAX_DRAW_NANOS) {
                read();
            }
        } else if (state == State.READING && System.nanoTime() - since > MAX_READ_NANOS) {
            state = State.IDLE;
        }
    }

    /** Newer versions hand the picture over a few frames later. */
    private static void read() {
        state = State.READING;
        since = System.nanoTime();
        try {
            Camera.take(image -> {
                state = State.IDLE;
                Thread writer = new Thread(() -> write(image), "Hydra picture");
                writer.setDaemon(true);
                writer.start();
            });
        } catch (RuntimeException e) {
            state = State.IDLE;
            System.err.println("[Hydra] Could not take a picture: " + e);
        }
    }

    private static void write(Camera.Image image) {
        Path unfinished = Paths.get(FILE + ".tmp");
        try {
            image.writeAndClose(unfinished);
            Files.move(unfinished, FILE, StandardCopyOption.REPLACE_EXISTING);
            LauncherLink.send("{\"picture\":true}");
        } catch (IOException | RuntimeException e) {
            System.err.println("[Hydra] Could not save a picture: " + e);
        }
    }
}
