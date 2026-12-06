package moi3.performance;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.util.Properties;

/**
 * One extra switch in "Vehicle preferences" (h89c13): FULL_SCREEN (608)
 * "Android Auto en pantalla completa".
 *
 * The settings panel's calls to VehicleSettings (kinds, owns, information,
 * showInformation, label, available, checked, toggle) are redirected here by the
 * build; everything except the new row goes straight to VehicleSettings.
 *
 * The switch is saved in ENABLED_FILE and published as the system property read
 * by the aa-wide module, which applies it when the next Android Auto session
 * starts (the phone's picture size is fixed per session).
 */
public final class VehicleRows {
    static final int FULL_SCREEN = 608;
    /** Same property and file as moi3.aawide.AaWide. */
    static final String ENABLED_PROPERTY = "moi3.aawide.enabled";
    static final File ENABLED_FILE = new File(System.getProperty("moi3.oncar") != null
            ? "/vw/moi3-hmi-trial/aa-fullscreen.properties" : System.getProperty("moi3.aawide.enabledFile", "/tmp/aa-fullscreen.properties"));

    private VehicleRows() {
    }

    static int[] kinds() {
        int[] base = VehicleSettings.kinds();
        try {
            int[] rows = new int[base.length + 1];
            System.arraycopy(base, 0, rows, 0, base.length);
            rows[base.length] = FULL_SCREEN;
            return rows;
        } catch (Throwable error) {
            return base;
        }
    }

    static boolean owns(int kind) {
        return kind == FULL_SCREEN || VehicleSettings.owns(kind);
    }

    static boolean information(int kind) {
        return kind != FULL_SCREEN && VehicleSettings.information(kind);
    }

    static boolean showInformation(int kind) {
        return kind != FULL_SCREEN && VehicleSettings.showInformation(kind);
    }

    static String label(int kind) {
        return kind == FULL_SCREEN ? "Android Auto en pantalla completa" : VehicleSettings.label(kind);
    }

    static boolean available(int kind) {
        return kind == FULL_SCREEN || VehicleSettings.available(kind);
    }

    static boolean checked(int kind) {
        return kind == FULL_SCREEN ? enabled() : VehicleSettings.checked(kind);
    }

    static void toggle(int kind) {
        if (kind != FULL_SCREEN) {
            VehicleSettings.toggle(kind);
            return;
        }
        boolean next = !enabled();
        System.setProperty(ENABLED_PROPERTY, Boolean.toString(next));
        try {
            File temp = new File(ENABLED_FILE.getPath() + ".tmp");
            FileOutputStream out = new FileOutputStream(temp);
            try {
                out.write(("enabled=" + next + "\n").getBytes("ISO-8859-1"));
                out.getFD().sync();
            } finally {
                out.close();
            }
            if (!temp.renameTo(ENABLED_FILE)) {
                throw new java.io.IOException("rename failed");
            }
        } catch (Throwable error) {
            // Still applies until the unit restarts (system property).
        }
    }

    /** On unless the user switched it off: property (this session), else the saved file. */
    static boolean enabled() {
        String value = System.getProperty(ENABLED_PROPERTY);
        if (value == null) {
            try {
                Properties saved = new Properties();
                FileInputStream in = new FileInputStream(ENABLED_FILE);
                try {
                    saved.load(in);
                } finally {
                    in.close();
                }
                value = saved.getProperty("enabled");
            } catch (Exception missing) {
                value = null;
            }
        }
        return !"false".equals(String.valueOf(value).trim());
    }
}
