package moi3.performance;

import de.vw.mib.asl.framework.api.dsiproxy.DSIProxy;

import java.lang.reflect.Field;
import org.dsi.ifc.cardrivingcharacteristics.DSICarDrivingCharacteristics;
import org.dsi.ifc.cardrivingcharacteristics.DSICarDrivingCharacteristicsListener;

/**
 * H42.325.89 fix for the HMI+ driving profile memory.
 *
 * Car logs: a listener registered the factory way (setNotification +
 * DSIProxy.addResponseListener) about 15 s after boot received the view
 * options and every profile change (c5), while the HMI+ backend, registered
 * about 5 s after boot, received nothing even with addResponseListener (c7):
 * the driving characteristics service is not up that early.
 *
 * attach() (called from DrivingProfileBackend(DSIProxy)) adds the response
 * listener and remembers the registration. retry() (called by the aa-wide
 * module tick while the backend still has no profile data) repeats the full
 * registration from scratch, at most MAX_RETRIES times, RETRY_NANOS apart,
 * starting FIRST_RETRY_NANOS after attach. Any failure is contained.
 *
 * Ignition on (c9 car log): the backend still held the profile from before
 * ignition off (Individual), so the memory saw nothing to restore; seconds
 * later the car reset itself to Comfort, which the memory took as a driver
 * change. clamp() (called at the end of the backend's clamp listener) marks the
 * profile stale on every ignition off -> on transition; it becomes valid again
 * with the car's next fresh profile update, or after STALE_NANOS if the car
 * sends none (tick(), called by the aa-wide module).
 */
public final class DrivingProfileHook {
    static final int[] ATTRIBUTES = {
            DSICarDrivingCharacteristics.ATTR_CHARISMAVIEWOPTIONS,
            DSICarDrivingCharacteristics.ATTR_CHARISMAACTIVEPROFILE};
    static final long FIRST_RETRY_NANOS = 12000000000L;
    static final long RETRY_NANOS = 10000000000L;
    static final int MAX_RETRIES = 12;

    /** Read by the aa-wide diagnostics. */
    public static volatile String state;
    private static DSIProxy proxy;
    private static DSICarDrivingCharacteristicsListener listener;
    private static long attachedAt;
    private static long lastRetry;
    private static int retries;
    static final long STALE_NANOS = 10000000000L;
    private static Boolean lastIgnition;
    private static Object staleBackend;
    private static long staleSince;
    private static long staleSequence;

    private DrivingProfileHook() {
    }

    /** The DSI proxy HMI+ got at boot (used by ExtraRows for the reboot request). */
    static synchronized DSIProxy proxy() {
        return proxy;
    }

    public static synchronized void attach(DSIProxy dsiProxy, DSICarDrivingCharacteristicsListener drivingListener) {
        proxy = dsiProxy;
        listener = drivingListener;
        attachedAt = System.nanoTime();
        lastRetry = 0;
        retries = 0;
        try {
            dsiProxy.addResponseListener(null, DSICarDrivingCharacteristicsListener.class, drivingListener);
            state = "attached";
        } catch (Throwable error) {
            state = "failed: " + error;
        }
    }

    /**
     * Re-register the backend listener if it is due. Returns a description of
     * what was done, or null when nothing was due.
     */
    /** End of DrivingProfileBackend's clamp listener (patched in). */
    public static void clamp(Object backend) {
        try {
            synchronized (backend) {
                boolean valid = ((Boolean) get(backend, "ignitionValid")).booleanValue();
                boolean ignition = ((Boolean) get(backend, "ignition")).booleanValue();
                if (!valid) {
                    return;
                }
                if (ignition && Boolean.FALSE.equals(lastIgnition)
                        && ((Boolean) get(backend, "profileValid")).booleanValue()) {
                    field(backend, "profileValid").setBoolean(backend, false);
                    synchronized (DrivingProfileHook.class) {
                        staleBackend = backend;
                        staleSince = System.nanoTime();
                        staleSequence = ((Long) get(backend, "sequence")).longValue();
                        state = "ignition on: waiting for fresh profile";
                    }
                }
                lastIgnition = Boolean.valueOf(ignition);
            }
        } catch (Throwable error) {
            state = "clamp failed: " + error;
        }
    }

    /** Ends the stale period: fresh update arrived, or the car sent none in time. */
    public static void tick() {
        Object backend;
        synchronized (DrivingProfileHook.class) {
            backend = staleBackend;
        }
        if (backend == null) {
            return;
        }
        try {
            synchronized (backend) {
                long sequence = ((Long) get(backend, "sequence")).longValue();
                if (sequence > staleSequence) {
                    state = "ignition on: fresh profile " + get(backend, "profile");
                } else if (System.nanoTime() - staleSince >= STALE_NANOS) {
                    field(backend, "profileValid").setBoolean(backend, true);
                    state = "ignition on: no fresh profile, kept " + get(backend, "profile");
                } else {
                    return;
                }
            }
        } catch (Throwable error) {
            state = "stale tick failed: " + error;
        }
        synchronized (DrivingProfileHook.class) {
            staleBackend = null;
        }
    }

    private static Field field(Object target, String name) throws NoSuchFieldException {
        Field field = target.getClass().getDeclaredField(name);
        field.setAccessible(true);
        return field;
    }

    private static Object get(Object target, String name) throws Exception {
        return field(target, name).get(target);
    }

    public static synchronized String retry() {
        if (proxy == null || listener == null || retries >= MAX_RETRIES) {
            return null;
        }
        long now = System.nanoTime();
        if (now - attachedAt < FIRST_RETRY_NANOS || (lastRetry != 0 && now - lastRetry < RETRY_NANOS)) {
            return null;
        }
        lastRetry = now;
        retries++;
        try {
            DSICarDrivingCharacteristics service =
                    (DSICarDrivingCharacteristics) proxy.getService(null, DSICarDrivingCharacteristics.class);
            try {
                service.clearNotification(listener);
            } catch (Throwable ignored) {
                // Not registered yet.
            }
            try {
                proxy.removeResponseListener(null, DSICarDrivingCharacteristicsListener.class, listener);
            } catch (Throwable ignored) {
                // Not registered yet.
            }
            service.setNotification(ATTRIBUTES, listener);
            proxy.addResponseListener(null, DSICarDrivingCharacteristicsListener.class, listener);
            state = "re-registered " + retries;
        } catch (Throwable error) {
            state = "retry " + retries + " failed: " + error;
        }
        return state;
    }
}
