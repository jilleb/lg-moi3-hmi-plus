import de.vw.mib.asl.framework.api.dsiproxy.DSIProxy;
import org.dsi.ifc.cardrivingcharacteristics.DSICarDrivingCharacteristicsListener;
import org.dsi.ifc.powermanagement.DSIPowerManagement;

import java.lang.reflect.InvocationHandler;
import java.lang.reflect.Method;
import java.lang.reflect.Proxy;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.List;

/** Offline test of the two extra "Updates & information" rows against the patched tile-runtime. */
public class ExtraRowsTest {
    static int failures;
    static final List<String> calls = new ArrayList<String>();

    static void check(boolean ok, String what) {
        System.out.println((ok ? "  ok   " : "  FAIL ") + what);
        if (!ok) failures++;
    }

    @SuppressWarnings("unchecked")
    static <T> T fake(Class<T> type, final InvocationHandler handler) {
        return (T) Proxy.newProxyInstance(ExtraRowsTest.class.getClassLoader(), new Class<?>[]{type},
                new InvocationHandler() {
                    public Object invoke(Object p, Method m, Object[] a) throws Throwable {
                        if (m.getName().equals("hashCode")) return Integer.valueOf(0);
                        if (m.getName().equals("equals")) return Boolean.valueOf(p == a[0]);
                        return handler.invoke(p, m, a);
                    }
                });
    }

    static Object rows(String name, Class<?>[] types, Object... args) throws Exception {
        Method m = Class.forName("moi3.performance.ExtraRows").getDeclaredMethod(name, types);
        m.setAccessible(true);
        return m.invoke(null, args);
    }

    static Object toolbox(String name, Class<?>[] types, Object... args) throws Exception {
        Method m = Class.forName("moi3.performance.ToolboxSettings").getDeclaredMethod(name, types);
        m.setAccessible(true);
        return m.invoke(null, args);
    }

    static Object vehicle(String name, Class<?>[] types, Object... args) throws Exception {
        Method m = Class.forName("moi3.performance.VehicleRows").getDeclaredMethod(name, types);
        m.setAccessible(true);
        return m.invoke(null, args);
    }

    static Object vehicleOriginal(String name, int kind) throws Exception {
        Method m = Class.forName("moi3.performance.VehicleSettings").getDeclaredMethod(name, int.class);
        m.setAccessible(true);
        return m.invoke(null, kind);
    }

    static String value(int kind) throws Exception {
        return (String) rows("value", new Class<?>[]{int.class}, kind);
    }

    static void tap(int kind) throws Exception {
        rows("action", new Class<?>[]{int.class}, kind);
    }

    public static void main(String[] args) throws Exception {
        Class<?>[] none = new Class<?>[0];
        Class<?>[] one = new Class<?>[]{int.class};
        int[] base = (int[]) toolbox("kinds", none);
        int[] kinds = (int[]) rows("kinds", none);
        System.out.println("  rows " + Arrays.toString(kinds));
        check(kinds.length == base.length + 2 && kinds[base.length] == 408 && kinds[base.length + 1] == 409
                && Arrays.equals(Arrays.copyOf(kinds, base.length), base), "Updates rows + AA position (408) + restart (409)");
        for (int kind : new int[]{408, 409}) {
            check(Boolean.TRUE.equals(rows("owns", one, kind)) && Boolean.TRUE.equals(rows("enabled", one, kind))
                    && Boolean.FALSE.equals(rows("information", one, kind)), kind + " owned, enabled, not information");
        }
        check("Reiniciar unidad".equals(rows("label", one, 409)), "restart label");
        check(rows("label", one, 403).equals(toolbox("label", one, 403)), "other labels delegated");
        check(Boolean.TRUE.equals(rows("owns", one, 400)) && Boolean.FALSE.equals(rows("owns", one, 410)), "owns delegated");

        System.out.println("== patched settings panel calls ExtraRows");
        for (String name : new String[]{"moi3.performance.TileSettingsPanel", "moi3.performance.TileSettingsPanel$Row",
                "moi3.performance.TileSettingsPanel$Row$1", "moi3.performance.TileSettingsPanel$State"}) {
            String path = name.replace('.', '/') + ".class";
            java.io.InputStream in = ExtraRowsTest.class.getClassLoader().getResourceAsStream(path);
            byte[] data = new byte[200000];
            int n = 0, r;
            while ((r = in.read(data, n, data.length - n)) > 0) n += r;
            String text = new String(data, 0, n, "ISO-8859-1");
            check(text.contains("moi3/performance/ExtraRows"), name + " references ExtraRows");
        }

        System.out.println("== restart: no DSI proxy yet");
        tap(409);
        check(value(409).startsWith("Toca otra vez"), "first tap arms: " + value(409));
        tap(409);
        check(value(409).startsWith("No disponible"), "second tap without proxy: " + value(409));

        System.out.println("== restart with the factory power management service");
        final DSIPowerManagement power = fake(DSIPowerManagement.class, new InvocationHandler() {
            public Object invoke(Object p, Method m, Object[] a) {
                calls.add(m.getName());
                return null;
            }
        });
        DSIProxy proxy = fake(DSIProxy.class, new InvocationHandler() {
            public Object invoke(Object p, Method m, Object[] a) {
                if (m.getName().equals("getService") && a[1] == DSIPowerManagement.class) return power;
                return null;
            }
        });
        Class.forName("moi3.performance.DrivingProfileHook").getMethod("attach", DSIProxy.class,
                DSICarDrivingCharacteristicsListener.class).invoke(null, proxy, null);
        calls.clear();
        tap(409);
        check(calls.isEmpty() && value(409).startsWith("Toca otra vez"), "one tap never reboots");
        tap(405); // another Updates row (diagnostics export) disarms the restart
        tap(409);
        check(calls.isEmpty(), "another row in between disarms");
        tap(405);
        tap(409);
        tap(409);
        check(calls.equals(Arrays.asList("rebootSystem")), "double tap: rebootSystem " + calls);
        check(value(409).startsWith("Reiniciando"), "status: " + value(409));

        System.out.println("== Android Auto position");
        java.io.File file = new java.io.File(System.getProperty("moi3.aawide.shiftFile"));
        file.delete();
        System.clearProperty("moi3.aawide.shift");
        check("Posicion de Android Auto".equals(rows("label", one, 408)), "position label");
        check(value(408).startsWith("Imagen 8 px"), "default 8 px: " + value(408));
        tap(408);
        check("12".equals(System.getProperty("moi3.aawide.shift")) && value(408).startsWith("Imagen 12 px"),
                "tap -> 12 px, published for aa-wide: " + value(408));
        java.util.Properties saved = new java.util.Properties();
        java.io.FileInputStream in = new java.io.FileInputStream(file);
        saved.load(in);
        in.close();
        check("12".equals(saved.getProperty("shift")), "saved to " + file);
        System.clearProperty("moi3.aawide.shift");
        check(value(408).startsWith("Imagen 12 px"), "read back from the file after restart");
        for (int i = 0; i < 5; i++) tap(408);
        check(value(408).startsWith("Imagen 0 px"), "wraps 32 -> 0: " + value(408));
        tap(409);
        tap(408);
        tap(409);
        check(calls.size() == 1, "position tap disarms restart");

        System.out.println("== Vehicle preferences: Android Auto full screen switch");
        java.io.File enabledFile = new java.io.File(System.getProperty("moi3.aawide.enabledFile"));
        enabledFile.delete();
        System.clearProperty("moi3.aawide.enabled");
        Method vk = Class.forName("moi3.performance.VehicleSettings").getDeclaredMethod("kinds");
        vk.setAccessible(true);
        int[] vbase = (int[]) vk.invoke(null);
        int[] vrows = (int[]) vehicle("kinds", none);
        System.out.println("  rows " + Arrays.toString(vrows));
        check(vrows.length == vbase.length + 1 && vrows[vbase.length] == 608, "Vehicle rows + full screen (608)");
        check(Boolean.TRUE.equals(vehicle("owns", one, 608)) && Boolean.TRUE.equals(vehicle("available", one, 608))
                && Boolean.FALSE.equals(vehicle("information", one, 608)) && Boolean.FALSE.equals(vehicle("showInformation", one, 608)),
                "608 owned, available, a switch");
        check("Android Auto en pantalla completa".equals(vehicle("label", one, 608)), "label");
        check(Boolean.TRUE.equals(vehicle("checked", one, 608)), "on by default");
        vehicle("toggle", one, 608);
        check(Boolean.FALSE.equals(vehicle("checked", one, 608)) && "false".equals(System.getProperty("moi3.aawide.enabled")),
                "toggle -> off, published for aa-wide");
        System.clearProperty("moi3.aawide.enabled");
        check(Boolean.FALSE.equals(vehicle("checked", one, 608)), "off read back from " + enabledFile);
        vehicle("toggle", one, 608);
        check(Boolean.TRUE.equals(vehicle("checked", one, 608)), "toggle -> on");
        check(vehicle("label", one, 600).equals(vehicleOriginal("label", 600)) && Boolean.TRUE.equals(vehicle("owns", one, 600))
                && Boolean.FALSE.equals(vehicle("owns", one, 609)), "other vehicle rows delegated");
        for (String name : new String[]{"moi3.performance.TileSettingsPanel", "moi3.performance.TileSettingsPanel$Row",
                "moi3.performance.TileSettingsPanel$Row$1", "moi3.performance.TileSettingsPanel$State"}) {
            java.io.InputStream in2 = ExtraRowsTest.class.getClassLoader().getResourceAsStream(name.replace('.', '/') + ".class");
            byte[] data = new byte[200000];
            int n = 0, r;
            while ((r = in2.read(data, n, data.length - n)) > 0) n += r;
            String text = new String(data, 0, n, "ISO-8859-1");
            check(text.contains("moi3/performance/VehicleRows"), name + " references VehicleRows");
        }

        System.out.println("\nRESULT: " + (failures == 0 ? "ALL PASSED" : failures + " FAILED"));
        System.exit(failures == 0 ? 0 : 1);
    }
}
