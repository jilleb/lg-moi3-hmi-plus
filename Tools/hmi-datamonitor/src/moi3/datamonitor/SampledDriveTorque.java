package moi3.datamonitor;

import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.Map;
import java.util.Set;

/** Reads the guarded sampler's root-owned, boot-local publication. */
final class SampledDriveTorque {
    private static final Path DIRECTORY = Paths.get("/run/moi3-sampled-torque");
    private static final Path VALUE = DIRECTORY.resolve("value.tsv");
    private static final Path BOOT = Paths.get("/proc/sys/kernel/random/boot_id");
    private static final Path UPTIME = Paths.get("/proc/uptime");
    private static final long POLL_MS = 250;
    private static final long LIFETIME_MS = 1000;
    private static final long UPTIME_RESOLUTION_MS = 10;

    private final SignalBook book;
    private String boot;
    private long nextPoll;
    private long lastObserved = -1;

    SampledDriveTorque(SignalBook book) {
        this.book = book;
    }

    void reconcile(Set<String> demand, long now) {
        if (!Boolean.getBoolean("moi3.oncar") || !demand.contains(SignalBook.SAMPLED_TORQUE)
                || now < nextPoll) {
            return;
        }
        nextPoll = now + POLL_MS;
        try {
            if (!Files.isRegularFile(VALUE, LinkOption.NOFOLLOW_LINKS)
                    || !trusted(DIRECTORY, 0040000, 0) || !trusted(VALUE, 0100000, 160)) {
                return;
            }
            if (boot == null) {
                boot = ascii(BOOT).trim();
            }
            String row = ascii(VALUE).trim();
            String uptime = ascii(UPTIME);
            long uptimeMs = (long) (Double.parseDouble(uptime.substring(0, uptime.indexOf(' '))) * 1000);
            accept(row, boot, uptimeMs, now);
        } catch (IOException | RuntimeException unavailable) {
            // The existing value still expires at its original deadline.
        }
    }

    boolean accept(String row, String expectedBoot, long uptimeMs, long now) {
        String[] fields = row.split("\\t", -1);
        if (fields.length != 5 || !"1".equals(fields[0]) || !expectedBoot.equals(fields[1])) {
            return false;
        }
        try {
            long earliest = Long.parseLong(fields[2]);
            long observed = Long.parseLong(fields[3]);
            if (earliest < 0 || observed < earliest || observed > uptimeMs || observed <= lastObserved) {
                return false;
            }
            long age = uptimeMs - earliest;
            if (age >= LIFETIME_MS - UPTIME_RESOLUTION_MS) {
                return false;
            }
            if ("-".equals(fields[4])) {
                book.pause(SignalBook.SAMPLED_TORQUE);
            } else {
                int value = Integer.parseInt(fields[4]);
                if (value < -509 || value > 509 || earliest == observed) {
                    return false;
                }
                age += UPTIME_RESOLUTION_MS;
                book.observeUntil(SignalBook.SAMPLED_TORQUE, value, "normalized", true,
                        "Observed change in the native torque cache", now - age, now + LIFETIME_MS - age);
            }
            lastObserved = observed;
            return true;
        } catch (NumberFormatException invalid) {
            return false;
        }
    }

    static boolean trusted(Path path, int type, int maxBytes) throws IOException {
        Map<String, Object> attributes = Files.readAttributes(path, "unix:mode,uid,size", LinkOption.NOFOLLOW_LINKS);
        int mode = ((Number) attributes.get("mode")).intValue();
        return ((Number) attributes.get("uid")).intValue() == 0
                && (mode & 0170000) == type && (mode & 0022) == 0
                && (type != 0100000 || ((Number) attributes.get("size")).longValue() <= maxBytes);
    }

    static String ascii(Path path) throws IOException {
        return new String(Files.readAllBytes(path), StandardCharsets.US_ASCII);
    }
}
