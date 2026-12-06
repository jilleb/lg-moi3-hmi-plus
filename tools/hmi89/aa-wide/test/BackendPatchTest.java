import de.vw.mib.asl.framework.api.dsiproxy.DSIProxy;
import org.dsi.ifc.cardrivingcharacteristics.DSICarDrivingCharacteristics;
import org.dsi.ifc.cardrivingcharacteristics.DSICarDrivingCharacteristicsListener;

import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.List;

/** Offline test of the patched HMI+ DrivingProfileBackend(DSIProxy) constructor (.89 listener fix). */
public class BackendPatchTest {
    static int failures;

    static void check(boolean ok, String what) {
        System.out.println((ok ? "  ok   " : "  FAIL ") + what);
        if (!ok) failures++;
    }

    static Object nullService(Class<?> type) {
        return Proxy.newProxyInstance(BackendPatchTest.class.getClassLoader(), new Class<?>[]{type},
                new InvocationHandler() {
                    public Object invoke(Object p, Method m, Object[] a) {
                        return m.getName().equals("hashCode") ? Integer.valueOf(0) : null;
                    }
                });
    }

    static DSIProxy proxy(final List<Object[]> responses, final boolean fail) {
        return (DSIProxy) Proxy.newProxyInstance(BackendPatchTest.class.getClassLoader(), new Class<?>[]{DSIProxy.class},
                new InvocationHandler() {
                    public Object invoke(Object p, Method m, Object[] a) {
                        if (m.getName().equals("getService")) return nullService((Class<?>) a[1]);
                        if (m.getName().equals("addResponseListener")) {
                            if (fail) throw new IllegalStateException("boom");
                            responses.add(a);
                        }
                        return m.getName().equals("hashCode") ? Integer.valueOf(0) : null;
                    }
                });
    }

    static Object backend(DSIProxy proxy) throws Exception {
        Constructor<?> c = Class.forName("moi3.performance.DrivingProfileBackend").getDeclaredConstructor(DSIProxy.class);
        c.setAccessible(true);
        return c.newInstance(proxy);
    }

    static String hookState() throws Exception {
        return (String) Class.forName("moi3.performance.DrivingProfileHook").getField("state").get(null);
    }

    public static void main(String[] args) throws Exception {
        List<Object[]> responses = new ArrayList<Object[]>();
        Object backend = backend(proxy(responses, false));
        Field f = backend.getClass().getDeclaredField("drivingListener");
        f.setAccessible(true);
        check(responses.size() == 1, "addResponseListener called once");
        check(responses.size() == 1 && responses.get(0)[0] == null
                && responses.get(0)[1] == DSICarDrivingCharacteristicsListener.class
                && responses.get(0)[2] == f.get(backend), "registered (null, Listener.class, backend.drivingListener)");
        check("attached".equals(hookState()), "hook state attached");

        // Listener now gets the car's data like the c5 diagnostic listener did.
        DSICarDrivingCharacteristicsListener listener = (DSICarDrivingCharacteristicsListener) f.get(backend);
        listener.updateCharismaActiveProfile(7, 1);
        Method read = backend.getClass().getDeclaredMethod("read");
        read.setAccessible(true);
        Object state = read.invoke(backend);
        Field profile = state.getClass().getDeclaredField("profile");
        profile.setAccessible(true);
        check(Integer.valueOf(7).equals(profile.get(state)), "active profile reaches the backend");

        // Re-registration: not before FIRST_RETRY, then full clear + register, rate limited.
        Class<?> hook = Class.forName("moi3.performance.DrivingProfileHook");
        Method retry = hook.getMethod("retry");
        check(retry.invoke(null) == null, "no retry right after attach");
        Field attachedAt = hook.getDeclaredField("attachedAt");
        attachedAt.setAccessible(true);
        attachedAt.setLong(null, System.nanoTime() - 13000000000L);
        responses.clear();
        Object done = retry.invoke(null);
        check("re-registered 1".equals(done) && responses.size() == 1 && responses.get(0)[2] == f.get(backend),
                "retry re-registers the backend listener: " + done);
        check(retry.invoke(null) == null, "retry rate limited");
        Field last = hook.getDeclaredField("lastRetry");
        last.setAccessible(true);
        for (int i = 0; i < 20; i++) {
            last.setLong(null, System.nanoTime() - 11000000000L);
            retry.invoke(null);
        }
        Field count = hook.getDeclaredField("retries");
        count.setAccessible(true);
        check(count.getInt(null) == 12, "at most 12 retries");

        // Ignition off -> on: the old profile is stale until the car sends a fresh one.
        Field power = backend.getClass().getDeclaredField("powerListener");
        power.setAccessible(true);
        org.dsi.ifc.powermanagement.DSIPowerManagementListener clampListener =
                (org.dsi.ifc.powermanagement.DSIPowerManagementListener) power.get(backend);
        Field profileValid = backend.getClass().getDeclaredField("profileValid");
        profileValid.setAccessible(true);
        Method tick = hook.getMethod("tick");
        org.dsi.ifc.powermanagement.ClampSignal on = new org.dsi.ifc.powermanagement.ClampSignal();
        on.clamp15 = true;
        org.dsi.ifc.powermanagement.ClampSignal off = new org.dsi.ifc.powermanagement.ClampSignal();
        off.clamp15 = false;
        clampListener.updateClampSignal(on, 1);
        check(profileValid.getBoolean(backend), "first ignition report (boot) keeps the profile valid");
        clampListener.updateClampSignal(off, 1);
        clampListener.updateClampSignal(on, 1);
        check(!profileValid.getBoolean(backend), "ignition off->on marks the old profile stale (car log c9)");
        tick.invoke(null);
        check(!profileValid.getBoolean(backend), "still stale before a fresh update or timeout");
        listener.updateCharismaActiveProfile(1, 1);
        tick.invoke(null);
        check(profileValid.getBoolean(backend) && Integer.valueOf(1).equals(profile.get(read.invoke(backend))),
                "fresh profile from the car makes it valid: " + hook.getField("state").get(null));
        clampListener.updateClampSignal(off, 1);
        clampListener.updateClampSignal(on, 1);
        check(!profileValid.getBoolean(backend), "stale again on the next start");
        Field since = hook.getDeclaredField("staleSince");
        since.setAccessible(true);
        since.setLong(null, System.nanoTime() - 11000000000L);
        tick.invoke(null);
        check(profileValid.getBoolean(backend), "no fresh update in 10 s: old profile valid again: " + hook.getField("state").get(null));
        clampListener.updateClampSignal(on, 1);
        check(profileValid.getBoolean(backend), "repeated ignition-on report does not invalidate");

        Object second = backend(proxy(new ArrayList<Object[]>(), true));
        check(second != null && hookState().startsWith("failed: "), "addResponseListener failure contained, backend still built");

        System.out.println("\nRESULT: " + (failures == 0 ? "ALL PASSED" : failures + " FAILED"));
        System.exit(failures == 0 ? 0 : 1);
    }
}
