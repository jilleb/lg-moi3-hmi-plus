package moi3.datamonitor;

import java.io.IOException;
import java.nio.file.Path;
import java.nio.file.Paths;
import java.util.HashMap;
import java.util.Map;
import java.util.Set;

/** Accepts boot-local observations from the bounded CarIF reader. */
final class SampledMcuSignals {
    private static final Path DIRECTORY = Paths.get("/run/moi3-mcu-signals");
    private static final Path VALUE = DIRECTORY.resolve("signals.tsv");
    private static final Path BOOT = Paths.get("/proc/sys/kernel/random/boot_id");
    private static final Path UPTIME = Paths.get("/proc/uptime");
    private static final int MAX_BYTES = 65536;
    private static final long LIFETIME_MS = 2000;
    private static final long UPTIME_RESOLUTION_MS = 10;
    private final SignalBook book;
    private final Map<String,Catalog.Entry> fields = new HashMap<>();
    private final Map<String,Long> lastObserved = new HashMap<>();
    private long nextPoll;
    private String boot;

    SampledMcuSignals(Catalog catalog, SignalBook book) {
        this.book = book;
        for (Catalog.Entry field : catalog.entries) {
            if (field.canField()) fields.put(field.id, field);
        }
    }

    void reconcile(Set<String> visible, long now) {
        if (!Boolean.getBoolean("moi3.oncar") || now < nextPoll || visible.stream().noneMatch(fields::containsKey)) return;
        nextPoll = now + 250;
        try {
            if (!SampledDriveTorque.trusted(DIRECTORY, 0040000, 0)
                    || !SampledDriveTorque.trusted(VALUE, 0100000, MAX_BYTES)) return;
            if (boot == null) boot = SampledDriveTorque.ascii(BOOT).trim();
            String publication = SampledDriveTorque.ascii(VALUE);
            String uptime = SampledDriveTorque.ascii(UPTIME);
            long uptimeMs = (long) (Double.parseDouble(uptime.substring(0, uptime.indexOf(' '))) * 1000);
            accept(publication, boot, uptimeMs, now, visible);
        } catch (IOException | RuntimeException unavailable) {
            // Previously accepted rows retain their original expiry.
        }
    }

    boolean accept(String publication, String expectedBoot, long uptime, long now, Set<String> visible) {
        if (publication.length() > MAX_BYTES) return false;
        String[] lines = publication.split("\n");
        if (lines.length == 0 || !lines[0].equals("# data-monitor-mcu-live-v1\t" + expectedBoot)) return false;
        Map<String,Sample> samples = new HashMap<>();
        for (int i = 1; i < lines.length; i++) {
            String[] cells = lines[i].split("\t", -1);
            Catalog.Entry field = fields.get(cells[0]);
            String source = field == null ? null : Catalog.mcuSource(field, cells.length == 6 ? cells[5] : "");
            if ((cells.length != 5 && cells.length != 6) || source == null || samples.containsKey(cells[0])
                    || !cells[1].matches("[0-9]{1,20}") || !Catalog.mcuValueAccepted(cells[0], source, cells[2])) return false;
            if (Catalog.NAVIGATION_WHEEL_CACHE.equals(source)
                    && (!cells[1].matches("[0-9]{1,4}") || !cells[1].equals(cells[2]) || Integer.parseInt(cells[1]) > 1000)) return false;
            try {
                long earliest = Long.parseLong(cells[3]);
                long observed = Long.parseLong(cells[4]);
                if (earliest < 0 || observed < earliest || observed > uptime) return false;
                samples.put(cells[0], new Sample(cells[1], cells[2], earliest, observed, source));
            } catch (NumberFormatException invalid) {
                return false;
            }
        }
        for (String id : visible) {
            Sample sample = samples.get(id);
            if (sample == null || sample.observed <= lastObserved.getOrDefault(id, -1L)) continue;
            long age = uptime - sample.earliest + UPTIME_RESOLUTION_MS;
            if (age >= LIFETIME_MS) continue;
            Catalog.Entry field = fields.get(id);
            book.defineMcuSource(id, field.name, sample.source);
            String unavailable = Catalog.mcuUnavailableReason(id, sample.raw, sample.scaled);
            String detail = Catalog.mcuSampleDetail(id, sample.raw, unavailable);
            long expiry = now + LIFETIME_MS - age;
            if (Catalog.NAVIGATION_WHEEL_CACHE.equals(sample.source)) {
                book.recordMcuCacheUntil(id, sample.scaled, field.type,
                        detail + ". Source age and validity unverified.", now - age, expiry);
            } else {
                book.recordMcuSample(id, unavailable == null ? sample.scaled : "--", field.type, detail, now - age, expiry);
            }
            lastObserved.put(id, sample.observed);
        }
        return true;
    }

    private static final class Sample {
        final String raw, scaled;
        final long earliest, observed;
        final String source;

        Sample(String raw, String scaled, long earliest, long observed, String source) {
            this.raw = raw;
            this.scaled = scaled;
            this.earliest = earliest;
            this.observed = observed;
            this.source = source;
        }
    }
}
