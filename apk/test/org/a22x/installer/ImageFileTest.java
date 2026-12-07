// SPDX-License-Identifier: MIT
package org.a22x.installer;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/** ImageFile against A22x boot and recovery headers laid out as install.boot_header expects them
 *  (2026-11-20), with and without avbtool's hash footer; real images, when their paths are given
 *  as PATH=PARTITION, must be taken for that partition. */
public final class ImageFileTest {
    private static final int PAGE = 2048, KERNEL = 3 << 20, RAMDISK = 2 << 20, DTBO = 100000, DTB = 200000;

    private static void check(boolean condition, String what) {
        if (!condition) throw new AssertionError(what);
    }

    private static int aligned(int value) {
        return (value + PAGE - 1) / PAGE * PAGE;
    }

    /** A v2 header of the A22x layout; RECOVERY puts its recovery DTBO after kernel and ramdisk. */
    private static byte[] image(long size, boolean recovery, String board, int dtboShift) {
        byte[] data = new byte[(int) size];
        ByteBuffer h = ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);
        h.put("ANDROID!".getBytes(StandardCharsets.US_ASCII));
        h.putInt(KERNEL).putInt(0x40080000).putInt(RAMDISK).putInt(0x51100000).putInt(0).putInt(0)
                .putInt(0x47c80000).putInt(PAGE).putInt(2).putInt(0);
        byte[] name = board.getBytes(StandardCharsets.US_ASCII);
        System.arraycopy(name, 0, data, 48, name.length);
        byte[] command = "bootopt=64S3,32N2,64N2".getBytes(StandardCharsets.US_ASCII);
        System.arraycopy(command, 0, data, 64, command.length);
        int end = PAGE + aligned(KERNEL) + aligned(RAMDISK);
        h.putInt(1632, recovery ? DTBO : 0).putLong(1636, recovery ? end + dtboShift : 0).putInt(1644, 1660);
        tree(data, "Samsung Galaxy A22 5G (SM-A226B)", "samsung,a22x\0mediatek,mt6833");
        return data;
    }

    private static void tree(byte[] data, String model, String compatible) {
        ByteBuffer h = ByteBuffer.wrap(data).order(ByteOrder.LITTLE_ENDIAN);
        int start = PAGE + aligned(h.getInt(8)) + aligned(h.getInt(16)) + aligned(h.getInt(1632));
        ByteBuffer f = ByteBuffer.allocate(DTB);
        f.position(56);
        f.putInt(1).putInt(0); // root BEGIN_NODE and padded empty name
        property(f, model, 0);
        property(f, compatible, 6);
        f.putInt(2).putInt(9); // END_NODE, FDT_END
        int strings = f.position();
        f.put("model\0compatible\0".getBytes(StandardCharsets.US_ASCII));
        int end = f.position();
        f.position(0);
        f.putInt(0xd00dfeed).putInt(end).putInt(56).putInt(strings)
                .putInt(40).putInt(17).putInt(16).putInt(0).putInt(end - strings).putInt(strings - 56);
        System.arraycopy(f.array(), 0, data, start, end);
        h.putInt(1648, end).putLong(1652, 0x47c80000L);
    }

    private static void property(ByteBuffer f, String value, int name) {
        byte[] raw = (value + "\0").getBytes(StandardCharsets.US_ASCII);
        f.putInt(3).putInt(raw.length).putInt(name).put(raw);
        f.position((f.position() + 3) & ~3);
    }

    /** avbtool's footer at the end of DATA, with one hash descriptor naming PARTITION. */
    private static byte[] footer(byte[] data, String partition, long vbmetaAt) {
        byte[] nameBytes = partition.getBytes(StandardCharsets.US_ASCII);
        int body = (116 + nameBytes.length + 32 + 7) / 8 * 8, descriptors = 16 + body, auxiliary = (descriptors + 63) / 64 * 64;
        ByteBuffer v = ByteBuffer.allocate(256 + auxiliary);
        v.put("AVB0".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(0).putLong(0).putLong(auxiliary);
        v.putLong(96, 0).putLong(104, descriptors);
        v.position(256);
        v.putLong(2).putLong(body).putLong(4096);
        v.position(256 + 16 + 8 + 32);
        v.putInt(nameBytes.length).putInt(0).putInt(32).putInt(0);
        v.position(256 + 132);
        v.put(nameBytes);
        int at = data.length - 64 - 65536;
        System.arraycopy(v.array(), 0, data, at, v.capacity());
        ByteBuffer f = ByteBuffer.wrap(data, data.length - 64, 64);
        f.put("AVBf".getBytes(StandardCharsets.US_ASCII)).putInt(1).putInt(0).putLong(at).putLong(vbmetaAt < 0 ? at : vbmetaAt).putLong(v.capacity());
        return data;
    }

    private static String inspect(File dir, String name, byte[] data) throws IOException {
        File file = new File(dir, name);
        try (FileOutputStream out = new FileOutputStream(file)) {
            out.write(data);
        }
        return inspect(file);
    }

    private static String inspect(File file) throws IOException {
        try (RandomAccessFile image = new RandomAccessFile(file, "r")) {
            return ImageFile.inspect(image);
        } catch (ImageFile.Problem problem) {
            return "problem:" + problem.code;
        }
    }

    public static void main(String[] args) throws IOException {
        File dir = new File(System.getProperty("java.io.tmpdir"), "a22x-imagefile-" + System.nanoTime());
        check(dir.mkdirs(), "temporary folder");
        long r = Scripts.RECOVERY_PARTITION, b = Scripts.BOOT_PARTITION;
        String board = ImageFile.BOARD;
        check(inspect(dir, "r.img", image(r, true, board, 0)).equals("recovery"), "a recovery image");
        check(inspect(dir, "ra.img", footer(image(r, true, board, 0), "recovery", -1)).equals("recovery"), "a recovery image with AVB");
        check(inspect(dir, "rb.img", footer(image(r, true, board, 0), "boot", -1)).equals("problem:" + ImageFile.OTHER_PARTITION),
                "a recovery image whose AVB names boot");
        check(inspect(dir, "rx.img", image(r, true, "OTHERBOARD", 0)).equals("problem:" + ImageFile.NOT_A22X_IMAGE),
                "a recovery image of another board");
        check(inspect(dir, "rs.img", image(r, true, board, PAGE)).equals("problem:" + ImageFile.NOT_A22X_IMAGE),
                "a recovery DTBO not right after the ramdisk");
        check(inspect(dir, "b.img", image(20 << 20, false, board, 0)).equals("boot"), "a raw boot image without AVB, smaller than BOOT");
        check(inspect(dir, "ba.img", footer(image(b, false, board, 0), "boot", -1)).equals("boot"), "a boot image with AVB");
        byte[] v0 = image(20 << 20, false, board, 0);
        ByteBuffer.wrap(v0).order(ByteOrder.LITTLE_ENDIAN).putInt(40, 0);
        check(inspect(dir, "b0.img", v0).equals("problem:" + ImageFile.NOT_A22X_IMAGE), "unqualified header version");
        byte[] foreign = image(20 << 20, false, "OTHERBOARD", 0);
        tree(foreign, "MT6833", "mediatek,MT6833");
        check(inspect(dir, "bf.img", foreign).equals("problem:" + ImageFile.NOT_A22X_IMAGE), "same SoC, foreign board");
        byte[] foreignDtb = image(20 << 20, false, board, 0);
        tree(foreignDtb, "Another Samsung model", "samsung,another-phone\0mediatek,mt6833");
        check(inspect(dir, "fd.img", footer(foreignDtb, "boot", -1)).equals("problem:" + ImageFile.NOT_A22X_IMAGE),
                "A22x header and boot AVB label cannot override the foreign DT");
        byte[] stock = image(20 << 20, false, board, 0);
        tree(stock, "MT6833", "mediatek,MT6833");
        check(inspect(dir, "stock.img", stock).equals("boot"), "Samsung stock DT and exact A22x board");
        check(inspect(dir, "big.img", image(36 << 20, false, board, 0)).equals("problem:" + ImageFile.WRONG_SIZE), "larger than BOOT");
        byte[] other = image(20 << 20, false, board, 0);
        other[0] = 'V';
        check(inspect(dir, "nb.img", other).equals("problem:" + ImageFile.NOT_BOOT_IMAGE), "not an Android boot image");
        check(inspect(dir, "bad.img", footer(image(b, false, board, 0), "boot", b)).equals("problem:" + ImageFile.BAD_AVB), "vbmeta past the end");
        check(inspect(dir, "small.img", "ANDROID!".getBytes(StandardCharsets.US_ASCII)).equals("problem:" + ImageFile.WRONG_SIZE), "too small");
        File[] made = dir.listFiles();
        if (made != null) for (File f : made) check(f.delete(), "cleanup");
        check(dir.delete(), "cleanup folder");
        for (String arg : args) {
            int at = arg.lastIndexOf('=');
            String found = inspect(new File(arg.substring(0, at)));
            check(found.equals(arg.substring(at + 1)), arg + " -> " + found);
        }
        System.out.println("ImageFileTest: ok (" + args.length + " real images)");
    }
}
