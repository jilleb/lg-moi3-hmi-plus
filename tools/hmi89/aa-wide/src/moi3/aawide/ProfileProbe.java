package moi3.aawide;

import java.lang.reflect.Field;
import java.lang.reflect.Method;

/**
 * Drives the .89 "Remember driving profile" fix in tile-runtime
 * (moi3.performance.DrivingProfileHook) from the module tick (c11: the
 * read-only state logging of c4-c10 was removed, the fix is confirmed on the car).
 *
 *  - every tick: DrivingProfileHook.tick() ends the "stale after ignition on"
 *    period once the car sent a fresh profile (or after its timeout);
 *  - every 2 s, while the HMI+ backend still has no driving profile data:
 *    DrivingProfileHook.retry() re-registers the listener (it rate-limits itself).
 *
 * Nothing here changes state when the hook is absent. It stops itself after the
 * first unexpected error.
 */
final class ProfileProbe {
    private static final long PERIOD_NANOS = 2000000000L;
    private static boolean off;
    private static long last;

    private ProfileProbe() {
    }

    static void tick() {
        if (off) {
            return;
        }
        try {
            Class.forName("moi3.performance.DrivingProfileHook").getMethod("tick").invoke(null);
        } catch (Throwable ignored) {
            // Hook absent.
        }
        long now = System.nanoTime();
        if (last != 0 && now - last < PERIOD_NANOS) {
            return;
        }
        last = now;
        try {
            retryHook();
        } catch (Throwable error) {
            off = true;
            AaWide.log("profile hook driver stopped: " + error);
        }
    }

    /**
     * While the HMI+ backend has no driving profile data yet, let the .89 fix in
     * tile-runtime re-register its listener (it rate-limits itself).
     */
    private static void retryHook() {
        try {
            Class<?> settings = Class.forName("moi3.performance.DrivingProfileSettings");
            Object memory = call(settings, null, "state");
            Object vehicle = memory == null ? null : get(memory, "vehicle");
            if (vehicle == null || Boolean.TRUE.equals(get(vehicle, "profileValid"))
                    || Boolean.TRUE.equals(get(vehicle, "optionsValid"))) {
                return;
            }
            Object done = Class.forName("moi3.performance.DrivingProfileHook").getMethod("retry").invoke(null);
            if (done != null) {
                AaWide.log("profile listener " + done);
            }
        } catch (Throwable ignored) {
            // Hook absent or not ready: nothing to do.
        }
    }

    private static Object call(Class<?> type, Object target, String name) throws Exception {
        Method method = find(type, name);
        if (method == null) {
            throw new NoSuchMethodException(type.getName() + "." + name);
        }
        method.setAccessible(true);
        return method.invoke(target);
    }

    private static Method find(Class<?> type, String name) {
        for (Class<?> current = type; current != null; current = current.getSuperclass()) {
            try {
                return current.getDeclaredMethod(name);
            } catch (NoSuchMethodException next) {
                for (Class<?> ifc : current.getInterfaces()) {
                    Method method = find(ifc, name);
                    if (method != null) {
                        return method;
                    }
                }
            }
        }
        return null;
    }

    private static Object get(Object target, String name) throws Exception {
        for (Class<?> type = target.getClass(); type != null; type = type.getSuperclass()) {
            try {
                Field field = type.getDeclaredField(name);
                field.setAccessible(true);
                return field.get(target);
            } catch (NoSuchFieldException next) {
                // look in the superclass
            }
        }
        throw new NoSuchFieldException(target.getClass().getName() + "." + name);
    }
}
