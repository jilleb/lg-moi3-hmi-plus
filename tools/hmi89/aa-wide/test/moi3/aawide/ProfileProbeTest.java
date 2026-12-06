package moi3.aawide;

import org.dsi.ifc.cardrivingcharacteristics.CharismaConfiguration;
import org.dsi.ifc.cardrivingcharacteristics.CharismaProfiles;
import org.dsi.ifc.cardrivingcharacteristics.CharismaViewOptions;
import org.dsi.ifc.cardrivingcharacteristics.DSICarDrivingCharacteristics;
import org.dsi.ifc.cardrivingcharacteristics.DSICarDrivingCharacteristicsListener;
import org.dsi.ifc.generalvehiclestates.DSIGeneralVehicleStates;
import org.dsi.ifc.global.CarViewOption;
import org.dsi.ifc.powermanagement.ClampSignal;
import org.dsi.ifc.powermanagement.DSIPowerManagement;
import org.dsi.ifc.powermanagement.DSIPowerManagementListener;

import java.io.File;
import java.lang.reflect.Constructor;
import java.lang.reflect.Field;
import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.nio.file.Files;
import java.util.List;

/** Offline test of ProfileProbe against the real HMI+ tile-runtime driving profile classes. */
public class ProfileProbeTest {
    static int failures;

    static void check(boolean ok, String what) {
        System.out.println((ok ? "  ok   " : "  FAIL ") + what);
        if (!ok) failures++;
    }

    static <T> T dsi(Class<T> type) {
        return type.cast(Proxy.newProxyInstance(ProfileProbeTest.class.getClassLoader(), new Class<?>[]{type},
                new InvocationHandler() {
                    public Object invoke(Object p, Method m, Object[] a) {
                        return m.getName().equals("hashCode") ? Integer.valueOf(0) : null;
                    }
                }));
    }

    static Object field(Object target, String name) throws Exception {
        Field f = target.getClass().getDeclaredField(name);
        f.setAccessible(true);
        return f.get(target);
    }

    static String lastLine(File log) throws Exception {
        List<String> lines = Files.readAllLines(log.toPath());
        return lines.isEmpty() ? "" : lines.get(lines.size() - 1);
    }

    static void tickNow() throws Exception {
        Field last = ProfileProbe.class.getDeclaredField("last");
        last.setAccessible(true);
        last.setLong(null, 0L);
        ProfileProbe.tick();
    }

    static CarViewOption opt(int state) {
        CarViewOption o = new CarViewOption();
        o.state = state;
        o.reason = 0;
        return o;
    }

    public static void main(String[] args) throws Exception {
        File log = new File(System.getProperty("moi3.aawide.log"));
        log.delete();
        tickNow();
        check(!log.exists() || Files.readAllLines(log.toPath()).isEmpty(), "no memory yet: nothing logged");

        // Real memory + backend with fake DSI services (stock tile-runtime: hook absent).
        Class<?> settings = Class.forName("moi3.performance.DrivingProfileSettings");
        Class<?> prefIfc = Class.forName("moi3.performance.DrivingProfileMemory$Preference");
        Object pref = Proxy.newProxyInstance(ProfileProbeTest.class.getClassLoader(), new Class<?>[]{prefIfc},
                new InvocationHandler() {
                    public Object invoke(Object p, Method m, Object[] a) {
                        String n = m.getName();
                        if (n.equals("loaded")) return Boolean.TRUE;
                        if (n.equals("enabled") || n.equals("saving")) return Boolean.FALSE;
                        if (n.equals("profile")) return Integer.valueOf(0);
                        if (n.equals("hashCode")) return Integer.valueOf(0);
                        return null;
                    }
                });
        Constructor<?> mc = Class.forName("moi3.performance.DrivingProfileMemory").getDeclaredConstructor(prefIfc);
        mc.setAccessible(true);
        Object memory = mc.newInstance(pref);
        Constructor<?> bc = Class.forName("moi3.performance.DrivingProfileBackend").getDeclaredConstructor(
                DSICarDrivingCharacteristics.class, DSIPowerManagement.class, DSIGeneralVehicleStates.class);
        bc.setAccessible(true);
        Object backend = bc.newInstance(dsi(DSICarDrivingCharacteristics.class), dsi(DSIPowerManagement.class),
                dsi(DSIGeneralVehicleStates.class));
        Field vf = memory.getClass().getDeclaredField("vehicle");
        vf.setAccessible(true);
        vf.set(memory, backend);
        Field mf = settings.getDeclaredField("memory");
        mf.setAccessible(true);
        mf.set(null, memory);

        tickNow();
        ClampSignal clamp = new ClampSignal();
        clamp.clamp15 = true;
        ((DSIPowerManagementListener) field(backend, "powerListener")).updateClampSignal(clamp, 1);
        ((DSICarDrivingCharacteristicsListener) field(backend, "drivingListener")).updateCharismaActiveProfile(3, 1);
        tickNow();
        tickNow();
        check(!log.exists() || Files.readAllLines(log.toPath()).isEmpty(), "car data: no state lines logged (c11)");
        Field off = ProfileProbe.class.getDeclaredField("off");
        off.setAccessible(true);
        check(!off.getBoolean(null), "driver still running without the hook");
        Method enabledMethod = memory.getClass().getDeclaredMethod("enabled");
        enabledMethod.setAccessible(true);
        check(!((Boolean) enabledMethod.invoke(memory)).booleanValue(), "preference unchanged");

        System.out.println("\nRESULT: " + (failures == 0 ? "ALL PASSED" : failures + " FAILED"));
        System.exit(failures == 0 ? 0 : 1);
    }
}
