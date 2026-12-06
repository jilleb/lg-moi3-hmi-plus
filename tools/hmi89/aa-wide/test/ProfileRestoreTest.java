import de.vw.mib.asl.framework.api.dsiproxy.DSIProxy;
import org.dsi.ifc.cardrivingcharacteristics.CharismaConfiguration;
import org.dsi.ifc.cardrivingcharacteristics.CharismaProfiles;
import org.dsi.ifc.cardrivingcharacteristics.CharismaViewOptions;
import org.dsi.ifc.cardrivingcharacteristics.DSICarDrivingCharacteristicsListener;
import org.dsi.ifc.generalvehiclestates.DSIGeneralVehicleStatesListener;
import org.dsi.ifc.global.CarViewOption;
import org.dsi.ifc.powermanagement.ClampSignal;
import org.dsi.ifc.powermanagement.DSIPowerManagementListener;

import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.List;

/**
 * Replays the c9 car log against the real HMI+ DrivingProfileMemory and the patched backend:
 * Individual (7) saved at ignition off; at ignition on the backend still says 7, then the
 * car resets to Comfort (1). Expected now: the memory requests 7 from the car.
 */
public class ProfileRestoreTest {
    static int failures;
    static final List<Integer> requests = new ArrayList<Integer>();

    static void check(boolean ok, String what) {
        System.out.println((ok ? "  ok   " : "  FAIL ") + what);
        if (!ok) failures++;
    }

    static Object service(final Class<?> type) {
        return Proxy.newProxyInstance(ProfileRestoreTest.class.getClassLoader(), new Class<?>[]{type},
                new InvocationHandler() {
                    public Object invoke(Object p, Method m, Object[] a) {
                        if (m.getName().equals("setCharismaActiveProfile")) requests.add((Integer) a[0]);
                        return m.getName().equals("hashCode") ? Integer.valueOf(0) : null;
                    }
                });
    }

    static Object field(Object target, String name) throws Exception {
        Field f = target.getClass().getDeclaredField(name);
        f.setAccessible(true);
        return f.get(target);
    }

    static CarViewOption opt() {
        CarViewOption o = new CarViewOption();
        o.state = 2;
        o.reason = 0;
        return o;
    }

    static Object memory;
    static Method tick, status;

    static void step(String what) throws Exception {
        try {
            Class.forName("moi3.performance.DrivingProfileHook").getMethod("tick").invoke(null);
        } catch (NoSuchMethodException older) {
            // c9 tile-runtime: no stale fix.
        }
        tick.invoke(memory, Long.valueOf(System.nanoTime()));
        System.out.println("       " + what + " -> status \"" + status.invoke(memory) + "\" requests=" + requests);
    }

    public static void main(String[] args) throws Exception {
        final int[] saved = {7};
        Class<?> prefIfc = Class.forName("moi3.performance.DrivingProfileMemory$Preference");
        Object pref = Proxy.newProxyInstance(ProfileRestoreTest.class.getClassLoader(), new Class<?>[]{prefIfc},
                new InvocationHandler() {
                    public Object invoke(Object p, Method m, Object[] a) {
                        String n = m.getName();
                        if (n.equals("loaded") || n.equals("enabled")) return Boolean.TRUE;
                        if (n.equals("saving")) return Boolean.FALSE;
                        if (n.equals("profile")) return Integer.valueOf(saved[0]);
                        if (n.equals("save")) { saved[0] = ((Integer) a[1]).intValue(); return null; }
                        if (n.equals("hashCode")) return Integer.valueOf(0);
                        return null;
                    }
                });
        Constructor<?> mc = Class.forName("moi3.performance.DrivingProfileMemory").getDeclaredConstructor(prefIfc);
        mc.setAccessible(true);
        memory = mc.newInstance(pref);
        DSIProxy proxy = (DSIProxy) Proxy.newProxyInstance(ProfileRestoreTest.class.getClassLoader(), new Class<?>[]{DSIProxy.class},
                new InvocationHandler() {
                    public Object invoke(Object p, Method m, Object[] a) {
                        if (m.getName().equals("getService")) return service((Class<?>) a[1]);
                        return m.getName().equals("hashCode") ? Integer.valueOf(0) : null;
                    }
                });
        Constructor<?> bc = Class.forName("moi3.performance.DrivingProfileBackend").getDeclaredConstructor(DSIProxy.class);
        bc.setAccessible(true);
        Object backend = bc.newInstance(proxy);
        Field vf = memory.getClass().getDeclaredField("vehicle");
        vf.setAccessible(true);
        vf.set(memory, backend);
        tick = memory.getClass().getDeclaredMethod("tick", long.class);
        tick.setAccessible(true);
        status = memory.getClass().getDeclaredMethod("status");
        status.setAccessible(true);

        DSICarDrivingCharacteristicsListener car = (DSICarDrivingCharacteristicsListener) field(backend, "drivingListener");
        DSIPowerManagementListener power = (DSIPowerManagementListener) field(backend, "powerListener");
        DSIGeneralVehicleStatesListener general = (DSIGeneralVehicleStatesListener) field(backend, "generalListener");
        ClampSignal on = new ClampSignal();
        on.clamp15 = true;
        ClampSignal off = new ClampSignal();
        CharismaViewOptions options = new CharismaViewOptions();
        options.configuration = new CharismaConfiguration();
        options.configuration.profilesAvailable = new CharismaProfiles();
        options.configuration.profilesAvailable.comfort = true;
        options.configuration.profilesAvailable.dynamic = true;
        options.configuration.profilesAvailable.individual = true;
        options.profileComfort = opt();
        options.profileDynamic = opt();
        options.profileIndividual = opt();
        options.activeProfile = opt();
        options.charismaList = opt();

        System.out.println("== previous drive ends in Individual, ignition off (car log 1796480356)");
        power.updateClampSignal(on, 1);
        general.updateVehicleStandstill(true, 1);
        car.updateCharismaViewOptions(options, 1);
        car.updateCharismaActiveProfile(7, 1);
        step("driving in Individual");
        power.updateClampSignal(off, 1);
        step("ignition off");
        check(saved[0] == 7, "Individual saved for next start");

        System.out.println("== ignition on: backend still says 7, car resets to Comfort 4 s later");
        requests.clear();
        power.updateClampSignal(on, 1);
        step("ignition on, stale 7");
        check(requests.isEmpty(), "no decision on the stale profile");
        car.updateCharismaActiveProfile(1, 1);
        step("car reports Comfort");
        check(requests.contains(Integer.valueOf(7)), "memory requests Individual (7) from the car");
        check(saved[0] == 7, "the car's reset to Comfort is not saved as the driver's choice");
        car.updateCharismaActiveProfile(7, 1);
        step("car confirms Individual");
        check(saved[0] == 7, "Individual still remembered");

        System.out.println("\nRESULT: " + (failures == 0 ? "ALL PASSED" : failures + " FAILED"));
        System.exit(failures == 0 ? 0 : 1);
    }
}
