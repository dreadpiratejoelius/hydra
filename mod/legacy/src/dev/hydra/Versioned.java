package dev.hydra;

import java.lang.reflect.Field;
import java.lang.reflect.Method;
import java.util.Optional;
import net.minecraft.class_1297;
import net.minecraft.class_2802;
import net.minecraft.class_310;
import net.minecraft.class_437;
import net.minecraft.class_638;

/** The few things that are not the same in every version from 1.14 to 1.21.11, found by name when first used. */
final class Versioned {
    private static final String[] POSITION_METHODS = {"method_23317", "method_23318", "method_23321"}; // 1.15 and later
    private static final String[] POSITION_FIELDS = {"field_5987", "field_6010", "field_6035"};

    private static Method pollLight; // 1.18 and later
    private static Method runLight;
    private static boolean lightRunnerIsOld;
    private static Class<?> lightEngine;

    private Versioned() {}

    /** The frame normally does this. Without it, queued light changes pile up for as long as the game is hidden. */
    static void updateLight(class_638 level) {
        class_2802 chunks = level.method_2935();
        Object engine = chunks.method_12130();
        try {
            if (lightEngine != engine.getClass()) {
                lightEngine = engine.getClass();
                pollLight = find(level.getClass(), "method_38534");
                runLight = find(lightEngine, "method_15563", int.class, boolean.class, boolean.class); // to 1.16.5
                if (runLight == null) {
                    runLight = find(lightEngine, "method_15516", int.class, boolean.class, boolean.class); // to 1.19.4
                }
                lightRunnerIsOld = runLight != null;
                if (runLight == null) {
                    runLight = find(lightEngine, "method_15516");
                }
                if (runLight == null) {
                    throw new IllegalStateException("No light update method in this version");
                }
            }
            if (pollLight != null) {
                pollLight.invoke(level);
            }
            if (lightRunnerIsOld) {
                runLight.invoke(engine, Integer.MAX_VALUE, true, true);
            } else {
                runLight.invoke(engine);
            }
        } catch (ReflectiveOperationException e) {
            throw new IllegalStateException("Could not update light while hidden", e);
        }
    }

    /** @param axis 0 for x, 1 for y, 2 for z */
    static double position(class_1297 entity, int axis) {
        try {
            Method getter = find(class_1297.class, POSITION_METHODS[axis]);
            return getter != null
                    ? (Double) getter.invoke(entity)
                    : class_1297.class.getField(POSITION_FIELDS[axis]).getDouble(entity);
        } catch (ReflectiveOperationException e) {
            return Double.NaN;
        }
    }

    /** The text on the "disconnected" screen. From 1.21 it sits inside a details record. */
    static String disconnectReason(class_437 screen) {
        try {
            Object reason = read(screen, "field_2457").orElse(null);
            if (reason == null) {
                Object details = read(screen, "field_52131").orElse(null);
                reason = details == null ? null : read(details, "comp_2853").orElse(null);
            }
            return reason == null ? "" : (String) reason.getClass().getMethod("getString").invoke(reason);
        } catch (ReflectiveOperationException e) {
            return "";
        }
    }

    static boolean isScreen(class_437 screen, String... intermediaryNames) {
        for (Class<?> c = screen == null ? null : screen.getClass(); c != null; c = c.getSuperclass()) {
            for (String name : intermediaryNames) {
                if (c.getName().equals("net.minecraft." + name)) {
                    return true;
                }
            }
        }
        return false;
    }

    static void runOnGameThread(class_310 client, Runnable task) {
        ((java.util.concurrent.Executor) (Object) client).execute(task);
    }

    private static Optional<Object> read(Object owner, String field) throws IllegalAccessException {
        for (Class<?> c = owner.getClass(); c != null; c = c.getSuperclass()) {
            try {
                Field f = c.getDeclaredField(field);
                f.setAccessible(true);
                return Optional.ofNullable(f.get(owner));
            } catch (NoSuchFieldException e) {
                // Look in the superclass.
            }
        }
        return Optional.empty();
    }

    private static Method find(Class<?> owner, String name, Class<?>... parameters) {
        try {
            return owner.getMethod(name, parameters);
        } catch (NoSuchMethodException e) {
            return null;
        }
    }
}
