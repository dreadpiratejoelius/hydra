package dev.hydra;

import com.google.gson.JsonObject;
import java.io.BufferedReader;
import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.PrintStream;
import java.nio.charset.StandardCharsets;
import net.minecraft.client.Minecraft;
import net.minecraft.client.gui.screens.ConnectScreen;
import net.minecraft.client.gui.screens.DisconnectedScreen;
import net.minecraft.client.gui.screens.LevelLoadingScreen;
import net.minecraft.client.gui.screens.Screen;
import org.slf4j.Logger;
import org.slf4j.LoggerFactory;

/**
 * Talks to the launcher over this process's own stdin and stdout: one command per line in, one
 * {@code @hydra {json}} status line per second out. Only the process that started the game can reach it.
 */
final class LauncherLink {
    private static final Logger LOGGER = LoggerFactory.getLogger("Hydra");
    private static final long STATUS_INTERVAL_MILLIS = 1000L;

    /** The raw stream: Minecraft replaces System.out with one that adds log prefixes. */
    private static final PrintStream OUT =
            new PrintStream(new FileOutputStream(FileDescriptor.out), true, StandardCharsets.UTF_8);

    private LauncherLink() {}

    static void start() {
        Thread.ofPlatform().name("Hydra commands").daemon().start(LauncherLink::readCommands);
        Thread.ofPlatform().name("Hydra status").daemon().start(LauncherLink::reportStatus);
    }

    private static void readCommands() {
        try (BufferedReader in = new BufferedReader(
                new InputStreamReader(new FileInputStream(FileDescriptor.in), StandardCharsets.UTF_8))) {
            for (String line; (line = in.readLine()) != null; ) {
                String command = line.strip();
                Minecraft client = Minecraft.getInstance();
                client.execute(() -> run(client, command));
            }
        } catch (IOException e) {
            LOGGER.warn("Lost the launcher connection", e);
        }
        // End of input means the launcher is gone. Leave cleanly rather than run unseen forever.
        Minecraft client = Minecraft.getInstance();
        client.execute(client::stop);
    }

    private static void run(Minecraft client, String command) {
        switch (command) {
            case "show" -> Headless.show(client);
            case "hide" -> Headless.hide(client);
            case "picture" -> Headless.takePicture(client);
            case "stop" -> client.stop();
            default -> LOGGER.warn("Unknown launcher command: {}", command);
        }
        report(client);
    }

    /** @param json one line; any thread may send */
    static void send(String json) {
        OUT.println("@hydra " + json);
    }

    private static void reportStatus() {
        try {
            while (true) {
                Minecraft client = Minecraft.getInstance();
                if (client != null) {
                    client.execute(() -> report(client));
                }
                Thread.sleep(STATUS_INTERVAL_MILLIS);
            }
        } catch (InterruptedException e) {
            Thread.currentThread().interrupt();
        }
    }

    private static void report(Minecraft client) {
        JsonObject status = new JsonObject();
        Screen screen = World.screen(client);
        status.addProperty("visible", !Headless.active());
        if (World.overlay(client) != null) {
            status.addProperty("state", "loading");
        } else if (screen instanceof DisconnectedScreen) {
            status.addProperty("state", "disconnected");
            status.addProperty("reason", screen.getNarrationMessage().getString().replace('\n', ' '));
        } else if (screen instanceof ConnectScreen || screen instanceof LevelLoadingScreen) {
            status.addProperty("state", "connecting");
        } else if (client.level != null && client.player != null) {
            status.addProperty("state", "in_world");
            status.addProperty("health", client.player.getHealth());
            status.addProperty("x", client.player.getX());
            status.addProperty("y", client.player.getY());
            status.addProperty("z", client.player.getZ());
        } else {
            status.addProperty("state", "menu");
        }
        send(status.toString());
    }
}
