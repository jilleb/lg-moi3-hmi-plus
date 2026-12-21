package moi3.performance;

import java.awt.image.BufferedImage;
import java.io.BufferedReader;
import java.io.IOException;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.channels.SeekableByteChannel;
import java.nio.charset.StandardCharsets;
import java.nio.file.DirectoryStream;
import java.nio.file.Files;
import java.nio.file.LinkOption;
import java.nio.file.Path;
import java.nio.file.StandardOpenOption;
import java.nio.file.attribute.BasicFileAttributes;
import java.util.ArrayList;
import java.util.Collection;
import java.util.Collections;
import java.util.Comparator;
import java.util.HashMap;
import java.util.HashSet;
import java.util.Iterator;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.Objects;
import java.util.Set;
import java.util.TreeSet;
import java.util.regex.Matcher;
import java.util.regex.Pattern;
import javax.imageio.ImageIO;
import javax.imageio.ImageReadParam;
import javax.imageio.ImageReader;
import javax.imageio.stream.ImageInputStreamImpl;

/** Read-only scan and bounded bitmap decoding for the Picture Frame tile. */
final class UsbPictureSource {
    static final String DIRECTORY = "HMI+/Pictures";
    private static final long FILE_LIMIT = 24 * 1024 * 1024;
    private static final int MAX_WIDTH = 640;
    private static final int MAX_HEIGHT = 420;
    private static final int MAX_PHOTOS = 128;
    private static final int MAX_DIRECTORY_ENTRIES = 4096;
    private static final Pattern MOUNT_PATH = Pattern.compile("/tmp/USB/PORT([0-9]{1,3})/PART([0-9]{1,3})");
    private static final Pattern USB_DEVICE = Pattern.compile("/dev/(?:block/)?sd[a-z]{1,2}[0-9]{1,2}");
    private static final Pattern USB_FILESYSTEM = Pattern.compile("vfat|exfat|ntfs|ntfs3|fuseblk|ext[234]");
    private static final Comparator<Photo> ORDER = Comparator
        .comparingInt((Photo photo) -> photo.port).thenComparingInt(photo -> photo.partition)
        .thenComparing(photo -> photo.filename, String.CASE_INSENSITIVE_ORDER).thenComparing(photo -> photo.filename);

    private UsbPictureSource() { }

    static Listing scan(Path root) {
        Path mountTable = root.resolve("proc/mounts");
        TreeSet<Photo> photos = new TreeSet<>(ORDER);
        Map<String, String[]> mounts = new HashMap<>();
        Set<String> overlays = new HashSet<>();
        boolean mounted = false;
        try (BufferedReader source = Files.newBufferedReader(mountTable, StandardCharsets.US_ASCII)) {
            String line;
            while ((line = source.readLine()) != null) {
                String[] fields = line.split(" ", 6);
                if (fields.length >= 4 && MOUNT_PATH.matcher(fields[1]).matches() &&
                    mounts.put(fields[1], fields) != null) overlays.add(fields[1]);
            }
        } catch (IOException | SecurityException unavailable) {
            return new Listing(false, photos);
        }
        for (String[] fields : mounts.values()) {
            if (overlays.contains(fields[1]) || !USB_DEVICE.matcher(fields[0]).matches() ||
                !USB_FILESYSTEM.matcher(fields[2]).matches() || ("," + fields[3] + ",").contains(",bind,")) continue;
            Matcher location = MOUNT_PATH.matcher(fields[1]);
            if (!location.matches()) continue;
            Path mount = root.resolve(fields[1].substring(1));
            if (!isPlainMount(mount)) continue;
            mounted = true;
            int port = Integer.parseInt(location.group(1));
            int partition = Integer.parseInt(location.group(2));
            collect(mount.resolve(DIRECTORY), port, partition, photos);
        }
        return new Listing(mounted, photos);
    }

    private static boolean isPlainMount(Path mount) {
        // Check the mount and the fixed PORTn, USB and tmp ancestors without following a link.
        for (int level = 0; level < 4; level++, mount = mount.getParent()) {
            if (!Files.isDirectory(mount, LinkOption.NOFOLLOW_LINKS)) return false;
        }
        return true;
    }

    private static void collect(Path directory, int port, int partition, TreeSet<Photo> photos) {
        if (!isPhotoDirectory(directory)) return;
        try (DirectoryStream<Path> entries = Files.newDirectoryStream(directory)) {
            int scanned = 0;
            for (Path file : entries) {
                if (++scanned > MAX_DIRECTORY_ENTRIES) break;
                if (!supportedName(file)) continue;
                try {
                    BasicFileAttributes info = Files.readAttributes(file, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
                    if (!info.isRegularFile() || info.size() <= 0 || info.size() > FILE_LIMIT) continue;
                    photos.add(new Photo(file, port, partition, info));
                    if (photos.size() > MAX_PHOTOS) photos.pollLast();
                } catch (IOException | SecurityException unavailable) { }
            }
        } catch (IOException | java.nio.file.DirectoryIteratorException | SecurityException unavailable) { }
    }

    private static boolean isPhotoDirectory(Path directory) {
        Path packageDirectory = directory.getParent();
        return isPlainMount(packageDirectory.getParent())
            && Files.isDirectory(packageDirectory, LinkOption.NOFOLLOW_LINKS)
            && Files.isDirectory(directory, LinkOption.NOFOLLOW_LINKS);
    }

    private static boolean supportedName(Path file) {
        String name = file.getFileName().toString().toLowerCase(Locale.ROOT);
        return !name.startsWith(".") && (name.endsWith(".png") || name.endsWith(".jpg") || name.endsWith(".jpeg"));
    }

    static Bitmap decode(Photo photo) throws IOException {
        Path directory = photo.file.getParent();
        if (!isPhotoDirectory(directory)) {
            throw new IOException("Photo folder disappeared");
        }
        // Keep the opened file's identity and length fixed while the ImageIO reader seeks.
        BasicFileAttributes info = Files.readAttributes(photo.file, BasicFileAttributes.class, LinkOption.NOFOLLOW_LINKS);
        if (!info.isRegularFile() || !photo.matches(info)) throw new IOException("Photo changed while opening");
        try (SeekableByteChannel channel = Files.newByteChannel(photo.file, StandardOpenOption.READ,
                LinkOption.NOFOLLOW_LINKS); ChannelImageInput input = new ChannelImageInput(channel, photo.size)) {
            if (channel.size() != photo.size) throw new IOException("Photo changed while opening");
            Iterator<ImageReader> readers = ImageIO.getImageReaders(input);
            if (!readers.hasNext()) throw new IOException("Unsupported photo");
            ImageReader reader = readers.next();
            try {
                String format = reader.getFormatName();
                boolean jpeg = "JPEG".equalsIgnoreCase(format);
                if (!jpeg && !"PNG".equalsIgnoreCase(format)) throw new IOException("Unsupported photo format");
                int orientation = jpeg ? readOrientation(input) : 1;
                input.seek(0);
                reader.setInput(input, false, true);
                int width = reader.getWidth(0), height = reader.getHeight(0);
                if (width <= 0 || height <= 0 || width > 8192 || height > 8192 || (long) width * height > 32_000_000) {
                    throw new IOException("Photo dimensions exceed the supported size");
                }
                int targetWidth = orientation >= 5 ? MAX_HEIGHT : MAX_WIDTH;
                int targetHeight = orientation >= 5 ? MAX_WIDTH : MAX_HEIGHT;
                int sample = Math.max(1, Math.max((width + targetWidth - 1) / targetWidth,
                    (height + targetHeight - 1) / targetHeight));
                ImageReadParam params = reader.getDefaultReadParam();
                params.setSourceSubsampling(sample, sample, 0, 0);
                return rgba(reader.read(0, params), orientation);
            } finally {
                reader.dispose();
            }
        }
    }

    private static Bitmap rgba(BufferedImage source, int orientation) {
        int sourceWidth = source.getWidth(), sourceHeight = source.getHeight();
        int width = orientation >= 5 ? sourceHeight : sourceWidth;
        int height = orientation >= 5 ? sourceWidth : sourceHeight;
        int[] pixels = source.getRGB(0, 0, sourceWidth, sourceHeight, null, 0, sourceWidth);
        byte[] rgba = new byte[width * height * 4];
        boolean swap = orientation >= 5;
        boolean flipX = orientation == 2 || orientation == 3 || orientation == 7 || orientation == 8;
        boolean flipY = orientation == 3 || orientation == 4 || orientation == 6 || orientation == 7;
        int offset = 0;
        for (int y = 0; y < height; y++) {
            for (int x = 0; x < width; x++) {
                int sx = swap ? y : x;
                int sy = swap ? x : y;
                if (flipX) sx = sourceWidth - 1 - sx;
                if (flipY) sy = sourceHeight - 1 - sy;
                int color = pixels[sy * sourceWidth + sx];
                rgba[offset++] = (byte) (color >>> 16);
                rgba[offset++] = (byte) (color >>> 8);
                rgba[offset++] = (byte) color;
                rgba[offset++] = (byte) (color >>> 24);
            }
        }
        return new Bitmap(width, height, rgba);
    }

    /** Centre-cover the factory canvas using one scale on both axes and its original edge alpha. */
    static Bitmap cover(Bitmap photo, int width, int height, byte[] alpha) {
        double scale = Math.max(width / (double) photo.width, height / (double) photo.height);
        int[] columns = new int[width];
        int[] xWeight = new int[width];
        for (int x = 0; x < width; x++) {
            double sourceX = sourceCoordinate(x, width, photo.width, scale);
            columns[x] = (int) sourceX;
            xWeight[x] = (int) ((sourceX - columns[x]) * 256);
        }
        byte[] rgba = new byte[width * height * 4];
        for (int y = 0; y < height; y++) {
            double sourceY = sourceCoordinate(y, height, photo.height, scale);
            int row = (int) sourceY;
            int yWeight = (int) ((sourceY - row) * 256);
            int top = row * photo.width;
            int bottom = Math.min(row + 1, photo.height - 1) * photo.width;
            for (int x = 0; x < width; x++) {
                int pixel = y * width + x;
                int opacity = alpha[pixel] & 255;
                if (opacity == 0) continue;
                int left = columns[x];
                int right = Math.min(left + 1, photo.width - 1);
                int offset = pixel * 4;
                for (int component = 0; component < 4; component++) {
                    int upper = interpolate(photo.rgba[(top + left) * 4 + component] & 255,
                        photo.rgba[(top + right) * 4 + component] & 255, xWeight[x]);
                    int lower = interpolate(photo.rgba[(bottom + left) * 4 + component] & 255,
                        photo.rgba[(bottom + right) * 4 + component] & 255, xWeight[x]);
                    int value = interpolate(upper, lower, yWeight);
                    rgba[offset + component] = (byte) (component == 3 ? (value * opacity + 127) / 255 : value);
                }
            }
        }
        return new Bitmap(width, height, rgba);
    }

    private static double sourceCoordinate(int pixel, int size, int sourceSize, double scale) {
        double offset = (pixel + 0.5 - size * 0.5) / scale + (sourceSize - 1) * 0.5;
        return Math.max(0, Math.min(sourceSize - 1, offset));
    }

    private static int interpolate(int first, int second, int weight) {
        return (first * (256 - weight) + second * weight + 128) >> 8;
    }

    private static int readOrientation(ChannelImageInput input) throws IOException {
        input.seek(0);
        if (input.readUnsignedShort() != 0xffd8) return 1;
        while (input.getStreamPosition() < Math.min(input.length(), 256 * 1024)) {
            if (input.readUnsignedByte() != 0xff) break;
            int marker = input.readUnsignedByte();
            while (marker == 0xff && input.getStreamPosition() < 256 * 1024) marker = input.readUnsignedByte();
            if (marker == 0xda || marker == 0xd9) break;
            int length = input.readUnsignedShort() - 2;
            long end = input.getStreamPosition() + length;
            if (length < 0 || end > input.length()) break;
            if (marker == 0xe1) {
                byte[] app = new byte[length];
                input.readFully(app);
                int orientation = exifOrientation(app);
                if (orientation != 0) return orientation;
            }
            input.seek(end);
        }
        return 1;
    }

    private static int exifOrientation(byte[] app) {
        if (app.length < 14 || app[0] != 'E' || app[1] != 'x' || app[2] != 'i' || app[3] != 'f' ||
            app[4] != 0 || app[5] != 0) return 0;
        ByteBuffer tiff = ByteBuffer.wrap(app, 6, app.length - 6).slice();
        short order = tiff.getShort(0);
        if (order != 0x4949 && order != 0x4d4d) return 0;
        if (order == 0x4949) tiff.order(ByteOrder.LITTLE_ENDIAN);
        if (tiff.getShort(2) != 42) return 0;
        int table = tiff.getInt(4);
        if (table < 8 || table > tiff.limit() - 2) return 0;
        int count = Short.toUnsignedInt(tiff.getShort(table));
        int start = table + 2;
        if (count > (tiff.limit() - start) / 12) return 0;
        for (int i = 0; i < count; i++) {
            int entry = start + i * 12;
            if (tiff.getShort(entry) == 0x112 && tiff.getShort(entry + 2) == 3 && tiff.getInt(entry + 4) == 1) {
                int orientation = tiff.getShort(entry + 8);
                return orientation >= 1 && orientation <= 8 ? orientation : 0;
            }
        }
        return 0;
    }

    static final class Listing {
        final boolean mounted;
        final List<Photo> photos;

        Listing(boolean mounted, Collection<Photo> photos) {
            this.mounted = mounted;
            this.photos = Collections.unmodifiableList(new ArrayList<>(photos));
        }
    }

    static final class Photo {
        final Path file;
        final String id, filename;
        final int port, partition;
        private final long size;
        private final BasicFileAttributes info;

        private Photo(Path file, int port, int partition, BasicFileAttributes info) {
            this.file = file;
            this.port = port;
            this.partition = partition;
            this.info = info;
            size = info.size();
            filename = file.getFileName().toString();
            id = port + "/" + partition + "/" + filename;
        }

        @Override public boolean equals(Object other) {
            if (!(other instanceof Photo)) return false;
            Photo photo = (Photo) other;
            return file.equals(photo.file) && matches(photo.info);
        }

        private boolean matches(BasicFileAttributes other) {
            return size == other.size() && info.lastModifiedTime().equals(other.lastModifiedTime()) &&
                Objects.equals(info.fileKey(), other.fileKey());
        }

        @Override public int hashCode() {
            return file.hashCode();
        }
    }

    static final class Bitmap {
        final int width, height;
        final byte[] rgba;

        Bitmap(int width, int height, byte[] rgba) {
            this.width = width;
            this.height = height;
            this.rgba = rgba;
        }
    }

    /** A seekable ImageIO source without an unbounded in-memory cache or temporary files. */
    private static final class ChannelImageInput extends ImageInputStreamImpl {
        private final SeekableByteChannel channel;
        private final long length;
        private final byte[] one = new byte[1];

        ChannelImageInput(SeekableByteChannel channel, long length) {
            this.channel = channel;
            this.length = length;
        }

        @Override public int read() throws IOException {
            return read(one, 0, 1) < 0 ? -1 : one[0] & 255;
        }

        @Override public int read(byte[] bytes, int offset, int count) throws IOException {
            checkClosed();
            bitOffset = 0;
            if (count == 0) return 0;
            if (streamPos >= length) return -1;
            channel.position(streamPos);
            int read = channel.read(ByteBuffer.wrap(bytes, offset, (int) Math.min(count, length - streamPos)));
            if (read > 0) streamPos += read;
            return read;
        }

        @Override public long length() {
            return length;
        }
    }
}
