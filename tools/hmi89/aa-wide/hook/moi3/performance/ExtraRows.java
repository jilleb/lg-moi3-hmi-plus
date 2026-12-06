package moi3.performance;

import de.vw.mib.asl.framework.api.dsiproxy.DSIProxy;
import org.dsi.ifc.powermanagement.DSIPowerManagement;

import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.util.Properties;

/**
 * Two extra rows at the end of "Updates & information" (h89c13).
 *
 * The settings panel's calls to ToolboxSettings (kinds, owns, label, value,
 * enabled, action, information, informationText) are redirected here by the
 * build; everything except the two new rows goes straight to ToolboxSettings.
 *
 *  - POSITION (408) "Posicion de Android Auto": each tap moves the Android Auto
 *    picture further right (SHIFTS, wrapping around). The value is saved in
 *    SHIFT_FILE and published as the system property read by the aa-wide module,
 *    which applies it when the next Android Auto session starts.
 *  - REBOOT (409) "Reiniciar unidad": first tap arms it for ARM_MILLIS, a second
 *    tap calls DSIPowerManagement.rebootSystem(), the factory reboot request
 *    (confirmed on the car with c11).
 *
 * Any failure is contained and shown in the row's value text.
 */
public final class ExtraRows {
    static final int POSITION = 408;
    static final int REBOOT = 409;
    static final long ARM_MILLIS = 10000L;
    /** Same values, property and file as moi3.aawide.AaWide. */
    static final int[] SHIFTS = {0, 4, 8, 12, 16, 20, 24, 32};
    static final int DEFAULT_SHIFT = 8;
    static final String SHIFT_PROPERTY = "moi3.aawide.shift";
    static final File SHIFT_FILE = new File(System.getProperty("moi3.oncar") != null
            ? "/vw/moi3-hmi-trial/aa-position.properties" : System.getProperty("moi3.aawide.shiftFile", "/tmp/aa-position.properties"));
    static final long NOTE_MILLIS = 10000L;

    private static long armedAt;
    /** Result texts shown instead of the normal value for NOTE_MILLIS. */
    private static String positionNote;
    private static long positionNoteAt;
    private static String rebootNote;
    private static long rebootNoteAt;

    private ExtraRows() {
    }

    static boolean mine(int kind) {
        return kind == POSITION || kind == REBOOT;
    }

    static int[] kinds() {
        int[] base = ToolboxSettings.kinds();
        try {
            int[] rows = new int[base.length + 2];
            System.arraycopy(base, 0, rows, 0, base.length);
            rows[base.length] = POSITION;
            rows[base.length + 1] = REBOOT;
            return rows;
        } catch (Throwable error) {
            return base;
        }
    }

    static boolean owns(int kind) {
        return mine(kind) || ToolboxSettings.owns(kind);
    }

    static boolean information(int kind) {
        return !mine(kind) && ToolboxSettings.information(kind);
    }

    static String informationText(int kind) {
        return mine(kind) ? "" : ToolboxSettings.informationText(kind);
    }

    static String label(int kind) {
        if (kind == POSITION) {
            return "Posicion de Android Auto";
        }
        if (kind == REBOOT) {
            return "Reiniciar unidad";
        }
        return ToolboxSettings.label(kind);
    }

    static String value(int kind) {
        if (kind == POSITION) {
            if (positionNote != null && System.currentTimeMillis() - positionNoteAt < NOTE_MILLIS) {
                return positionNote;
            }
            return "Imagen " + shift() + " px a la derecha. Toca para mover (al reconectar el telefono)";
        }
        if (kind == REBOOT) {
            if (rebootNote != null && System.currentTimeMillis() - rebootNoteAt < NOTE_MILLIS) {
                return rebootNote;
            }
            return armed() ? "Toca otra vez para reiniciar" : "Reinicia la pantalla como el boton de encendido";
        }
        return ToolboxSettings.value(kind);
    }

    static boolean enabled(int kind) {
        return mine(kind) || ToolboxSettings.enabled(kind);
    }

    static synchronized void action(int kind) {
        if (kind == POSITION) {
            armedAt = 0;
            nextPosition();
        } else if (kind == REBOOT) {
            reboot();
        } else {
            armedAt = 0;
            ToolboxSettings.action(kind);
        }
    }

    /** Current setting: property (this session), else the saved file, else the default. */
    static int shift() {
        String value = System.getProperty(SHIFT_PROPERTY);
        if (value == null) {
            try {
                Properties saved = new Properties();
                FileInputStream in = new FileInputStream(SHIFT_FILE);
                try {
                    saved.load(in);
                } finally {
                    in.close();
                }
                value = saved.getProperty("shift");
            } catch (Exception missing) {
                value = null;
            }
        }
        try {
            int shift = Integer.parseInt(String.valueOf(value).trim());
            for (int allowed : SHIFTS) {
                if (allowed == shift) {
                    return shift;
                }
            }
        } catch (NumberFormatException invalid) {
            // default below
        }
        return DEFAULT_SHIFT;
    }

    private static void nextPosition() {
        int current = shift();
        int next = SHIFTS[0];
        for (int i = 0; i < SHIFTS.length; i++) {
            if (SHIFTS[i] == current) {
                next = SHIFTS[(i + 1) % SHIFTS.length];
            }
        }
        System.setProperty(SHIFT_PROPERTY, Integer.toString(next));
        try {
            File temp = new File(SHIFT_FILE.getPath() + ".tmp");
            FileOutputStream out = new FileOutputStream(temp);
            try {
                out.write(("shift=" + next + "\n").getBytes("ISO-8859-1"));
                out.getFD().sync();
            } finally {
                out.close();
            }
            if (!temp.renameTo(SHIFT_FILE)) {
                throw new java.io.IOException("rename failed");
            }
            positionNote = null;
        } catch (Throwable error) {
            positionNote = "Imagen " + next + " px a la derecha (no se pudo guardar: " + error.getClass().getSimpleName() + ")";
            positionNoteAt = System.currentTimeMillis();
        }
    }

    private static boolean armed() {
        return armedAt != 0 && System.currentTimeMillis() - armedAt < ARM_MILLIS;
    }

    private static void reboot() {
        if (!armed()) {
            armedAt = System.currentTimeMillis();
            rebootNote = null;
            return;
        }
        armedAt = 0;
        try {
            DSIProxy proxy = DrivingProfileHook.proxy();
            DSIPowerManagement power = proxy == null ? null
                    : (DSIPowerManagement) proxy.getService(null, DSIPowerManagement.class);
            if (power == null) {
                rebootNote = "No disponible todavia, intenta en unos segundos";
                rebootNoteAt = System.currentTimeMillis();
                return;
            }
            rebootNote = "Reiniciando...";
            rebootNoteAt = System.currentTimeMillis();
            power.rebootSystem();
        } catch (Throwable error) {
            rebootNote = "No se pudo reiniciar: " + error.getClass().getSimpleName();
            rebootNoteAt = System.currentTimeMillis();
        }
    }
}
