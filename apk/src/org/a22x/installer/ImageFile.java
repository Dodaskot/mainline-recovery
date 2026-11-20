// SPDX-License-Identifier: MIT
package org.a22x.installer;

import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/** An image file the owner chose (2026-11-20, a tester: "instead of dd, a custom .img flashing
 *  option for debugging and testing betas"): the partition it is for, read from the image itself
 *  by the rules of the recovery's Flash a partition (install.boot_header). A recovery image is an
 *  A22x v2 boot header whose recovery DTBO follows its kernel and ramdisk, and is taken only with
 *  the exact A22x layout. Any other Android boot image is for BOOT; one whose header differs from
 *  the usual A22x BOOT layout is taken with a warning, as the recovery does. An AVB footer, when
 *  there is one, must name the same partition. The root script checks the platform, the
 *  partition's size and the SHA-256 again before it writes. No Android classes: ImageFileTest. */
final class ImageFile {
    static final String NOT_BOOT_IMAGE = "NOT_A_BOOT_IMAGE", NOT_A22X_RECOVERY = "NOT_AN_A22X_RECOVERY",
            BAD_AVB = "AVB_DAMAGED", OTHER_PARTITION = "OTHER_PARTITION", WRONG_SIZE = "WRONG_SIZE";
    static final String BOARD = "SRPTL28A011";
    private static final int HEADER = 1660, PAGE = 2048, FOOTER = 64, VBMETA_HEADER = 256, HASH_DESCRIPTOR = 2,
            NAME_AT = 132, VBMETA_LIMIT = 1 << 20, DTB_LIMIT = 8 << 20;

    static final class Problem extends Exception {
        final String code;

        Problem(String code) {
            super(code);
            this.code = code;
        }
    }

    /** What the image is for, and whether a BOOT image's header differs from the usual A22x one. */
    static final class Result {
        final String target;
        final boolean unusual;

        Result(String target, boolean unusual) {
            this.target = target;
            this.unusual = unusual;
        }
    }

    private ImageFile() {
    }

    static Result inspect(RandomAccessFile file) throws IOException, Problem {
        long size = file.length();
        if (size < HEADER || size > Math.max(Scripts.RECOVERY_PARTITION, Scripts.BOOT_PARTITION)) throw new Problem(WRONG_SIZE);
        ByteBuffer h = ByteBuffer.wrap(read(file, 0, HEADER)).order(ByteOrder.LITTLE_ENDIAN);
        if (!"ANDROID!".equals(new String(h.array(), 0, 8, StandardCharsets.US_ASCII))) throw new Problem(NOT_BOOT_IMAGE);
        long version = h.getInt(40) & 0xffffffffL;
        boolean recoveryShaped = version >= 1 && (h.getInt(1632) & 0xffffffffL) > 0;
        String target = recoveryShaped ? "recovery" : "boot";
        boolean usual = a22xLayout(h, size, recoveryShaped);
        if (recoveryShaped && !usual) throw new Problem(NOT_A22X_RECOVERY);
        if (size > Scripts.partitionSize(target)) throw new Problem(WRONG_SIZE);
        String named = avbPartition(file, size);
        if (named != null && !named.equals(target)) throw new Problem(OTHER_PARTITION);
        return new Result(target, !usual);
    }

    /** install.boot_header: the exact A22x v2 header, load addresses and component layout. */
    private static boolean a22xLayout(ByteBuffer h, long size, boolean recovery) {
        long kernel = h.getInt(8) & 0xffffffffL, kernelAddr = h.getInt(12) & 0xffffffffL;
        long ramdisk = h.getInt(16) & 0xffffffffL, ramdiskAddr = h.getInt(20) & 0xffffffffL;
        long second = h.getInt(24) & 0xffffffffL, tags = h.getInt(32) & 0xffffffffL;
        long page = h.getInt(36) & 0xffffffffL, version = h.getInt(40) & 0xffffffffL;
        String board = cString(h.array(), 48, 16);
        long dtbo = h.getInt(1632) & 0xffffffffL, dtboOffset = h.getLong(1636), headerSize = h.getInt(1644) & 0xffffffffL;
        long dtb = h.getInt(1648) & 0xffffffffL, dtbAddr = h.getLong(1652);
        long partition = recovery ? Scripts.RECOVERY_PARTITION : Scripts.BOOT_PARTITION;
        if (version != 2 || headerSize != HEADER || page != PAGE || !BOARD.equals(board)) return false;
        if (kernelAddr != 0x40080000L || ramdiskAddr != 0x51100000L || tags != 0x47c80000L || dtbAddr != 0x47c80000L || second != 0) {
            return false;
        }
        if (kernel < 1 || kernel > Scripts.BOOT_PARTITION || ramdisk < 1 || ramdisk > partition || dtb < 1 || dtb > DTB_LIMIT) return false;
        long end = PAGE + aligned(kernel) + aligned(ramdisk);
        if (recovery) {
            if (dtbo < 1 || dtboOffset != end || dtbo > partition) return false;
            end += aligned(dtbo);
        } else if (dtbo != 0 || dtboOffset != 0) {
            return false;
        }
        end += dtb;
        if (end > size) return false;
        byte[] raw = h.array();
        return printable(raw, 64, 512) && printable(raw, 608, 1024);
    }

    /** The partition an AVB hash footer names, null without a footer. */
    private static String avbPartition(RandomAccessFile file, long size) throws IOException, Problem {
        byte[] footer = read(file, size - FOOTER, FOOTER);
        if (!"AVBf".equals(new String(footer, 0, 4, StandardCharsets.US_ASCII))) return null;
        ByteBuffer f = ByteBuffer.wrap(footer);  // AVB is big-endian
        long vbmetaOffset = f.getLong(20), vbmetaSize = f.getLong(28);
        if (vbmetaOffset < 0 || vbmetaSize < VBMETA_HEADER || vbmetaSize > VBMETA_LIMIT || vbmetaOffset > size - FOOTER - vbmetaSize) {
            throw new Problem(BAD_AVB);
        }
        ByteBuffer v = ByteBuffer.wrap(read(file, vbmetaOffset, (int) vbmetaSize));
        if (!"AVB0".equals(new String(v.array(), 0, 4, StandardCharsets.US_ASCII))) throw new Problem(BAD_AVB);
        long authentication = v.getLong(12), auxiliary = v.getLong(20), descriptors = v.getLong(96), descriptorsSize = v.getLong(104);
        if (authentication < 0 || auxiliary < 0 || VBMETA_HEADER + authentication + auxiliary > vbmetaSize
                || descriptors < 0 || descriptorsSize < 0 || descriptors + descriptorsSize > auxiliary) {
            throw new Problem(BAD_AVB);
        }
        long at = VBMETA_HEADER + authentication + descriptors, end = at + descriptorsSize;
        String name = null;
        while (at + 16 <= end) {
            long tag = v.getLong((int) at), following = v.getLong((int) at + 8);
            if (following < 0 || following % 8 != 0 || following > end - at - 16) throw new Problem(BAD_AVB);
            if (tag == HASH_DESCRIPTOR) {
                long length = v.getInt((int) at + 56) & 0xffffffffL;
                if (following + 16 < NAME_AT || length < 1 || length > 32 || NAME_AT + length > following + 16) throw new Problem(BAD_AVB);
                String found = new String(v.array(), (int) (at + NAME_AT), (int) length, StandardCharsets.US_ASCII);
                if (name != null && !name.equals(found)) throw new Problem(OTHER_PARTITION);
                name = found;
            }
            at += 16 + following;
        }
        return name;
    }

    private static long aligned(long value) {
        return (value + PAGE - 1) / PAGE * PAGE;
    }

    private static boolean printable(byte[] data, int at, int length) {
        for (int i = at; i < at + length && data[i] != 0; i++) {
            if (data[i] < 32 || data[i] > 126) return false;
        }
        return true;
    }

    private static String cString(byte[] data, int at, int length) {
        int end = at;
        while (end < at + length && data[end] != 0) end++;
        return new String(data, at, end - at, StandardCharsets.US_ASCII);
    }

    private static byte[] read(RandomAccessFile file, long offset, int length) throws IOException {
        byte[] data = new byte[length];
        file.seek(offset);
        file.readFully(data);
        return data;
    }
}
