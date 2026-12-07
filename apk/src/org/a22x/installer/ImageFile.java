// SPDX-License-Identifier: MIT
package org.a22x.installer;

import java.io.IOException;
import java.io.RandomAccessFile;
import java.nio.ByteBuffer;
import java.nio.ByteOrder;
import java.nio.charset.StandardCharsets;

/** Validates the partition and A22x identity of a user-selected Android boot image.
 * Root verifies the staged hash and device geometry again before backing up and writing. */
final class ImageFile {
    static final String NOT_BOOT_IMAGE = "NOT_A_BOOT_IMAGE", NOT_A22X_IMAGE = "NOT_AN_A22X_IMAGE",
            BAD_AVB = "AVB_DAMAGED", OTHER_PARTITION = "OTHER_PARTITION", WRONG_SIZE = "WRONG_SIZE";
    static final String BOARD = "SRPTL28A011";
    private static final int HEADER = 1660, PAGE = 2048, FOOTER = 64, VBMETA_HEADER = 256, HASH_DESCRIPTOR = 2,
            NAME_AT = 132, FDT_HEADER = 40, FDT_MAGIC = 0xd00dfeed, VBMETA_LIMIT = 1 << 20, DTB_LIMIT = 8 << 20;

    static final class Problem extends Exception {
        final String code;

        Problem(String code) {
            super(code);
            this.code = code;
        }
    }

    private ImageFile() {
    }

    static String inspect(RandomAccessFile file) throws IOException, Problem {
        long size = file.length();
        if (size < HEADER || size > Math.max(Scripts.RECOVERY_PARTITION, Scripts.BOOT_PARTITION)) throw new Problem(WRONG_SIZE);
        ByteBuffer h = ByteBuffer.wrap(read(file, 0, HEADER)).order(ByteOrder.LITTLE_ENDIAN);
        if (!"ANDROID!".equals(new String(h.array(), 0, 8, StandardCharsets.US_ASCII))) throw new Problem(NOT_BOOT_IMAGE);
        boolean recovery = h.getInt(40) == 2 && h.getInt(1632) != 0;
        String target = recovery ? "recovery" : "boot";
        if (size > Scripts.partitionSize(target)) throw new Problem(WRONG_SIZE);
        long dtb = a22xDtbOffset(h, size, recovery);
        long componentsEnd = dtb + h.getInt(1648);
        if (!a22xDtb(read(file, dtb, h.getInt(1648)))) throw new Problem(NOT_A22X_IMAGE);
        String named = avbPartition(file, size, componentsEnd);
        if (named != null && !named.equals(target)) throw new Problem(OTHER_PARTITION);
        return target;
    }

    /** install.boot_header: the exact A22x v2 header, load addresses and component layout. */
    private static long a22xDtbOffset(ByteBuffer h, long size, boolean recovery) throws Problem {
        long kernel = h.getInt(8) & 0xffffffffL, kernelAddr = h.getInt(12) & 0xffffffffL;
        long ramdisk = h.getInt(16) & 0xffffffffL, ramdiskAddr = h.getInt(20) & 0xffffffffL;
        long second = h.getInt(24) & 0xffffffffL, tags = h.getInt(32) & 0xffffffffL;
        long page = h.getInt(36) & 0xffffffffL, version = h.getInt(40) & 0xffffffffL;
        String board = cString(h.array(), 48, 16);
        long dtbo = h.getInt(1632) & 0xffffffffL, dtboOffset = h.getLong(1636), headerSize = h.getInt(1644) & 0xffffffffL;
        long dtb = h.getInt(1648) & 0xffffffffL, dtbAddr = h.getLong(1652);
        long partition = recovery ? Scripts.RECOVERY_PARTITION : Scripts.BOOT_PARTITION;
        if (version != 2 || headerSize != HEADER || page != PAGE || !BOARD.equals(board)) throw new Problem(NOT_A22X_IMAGE);
        if (kernelAddr != 0x40080000L || ramdiskAddr != 0x51100000L || tags != 0x47c80000L || dtbAddr != 0x47c80000L || second != 0) {
            throw new Problem(NOT_A22X_IMAGE);
        }
        if (kernel < 1 || kernel > Scripts.BOOT_PARTITION || ramdisk < 1 || ramdisk > partition || dtb < 1 || dtb > DTB_LIMIT) throw new Problem(NOT_A22X_IMAGE);
        long end = PAGE + aligned(kernel) + aligned(ramdisk);
        if (recovery) {
            if (dtbo < 1 || dtboOffset != end || dtbo > partition) throw new Problem(NOT_A22X_IMAGE);
            end += aligned(dtbo);
        } else if (dtbo != 0 || dtboOffset != 0) {
            throw new Problem(NOT_A22X_IMAGE);
        }
        byte[] raw = h.array();
        if (end + dtb > size || !printable(raw, 64, 512) || !printable(raw, 608, 1024)) {
            throw new Problem(NOT_A22X_IMAGE);
        }
        return end;
    }

    /** Android DT containers may carry several variants. Every root must be for the A22x. */
    private static boolean a22xDtb(byte[] bytes) {
        if (bytes.length < 32) return false;
        ByteBuffer table = ByteBuffer.wrap(bytes);
        if (table.getInt(0) == FDT_MAGIC) return a22xFdt(bytes);
        if (table.getInt(0) != 0xd7b7ab1e || table.getInt(4) != bytes.length || table.getInt(8) != 32
                || table.getInt(12) != 32 || table.getInt(20) != 32) return false;
        int count = table.getInt(16);
        if (count < 1 || count > 256 || 32 + 32 * count > bytes.length) return false;
        int next = 32 + 32 * count;
        for (int i = 0; i < count; i++) {
            int length = table.getInt(32 + 32 * i), offset = table.getInt(36 + 32 * i);
            if (length < FDT_HEADER || offset < next || length > bytes.length - offset) return false;
            next = offset + length;
            if (!a22xFdt(java.util.Arrays.copyOfRange(bytes, offset, next))) return false;
        }
        return next == bytes.length;
    }

    /** Mainline names the phone in the root node; Samsung stock names just MT6833 here.
     * The neutral Samsung tree is accepted only after the exact A22x boot-header checks above. */
    private static boolean a22xFdt(byte[] bytes) {
        ByteBuffer b = ByteBuffer.wrap(bytes);
        if (bytes.length < FDT_HEADER || b.getInt(0) != FDT_MAGIC) return false;
        int total = b.getInt(4), pos = b.getInt(8), strings = b.getInt(12);
        int stringsSize = b.getInt(32), structureSize = b.getInt(36);
        if (total < FDT_HEADER || total > bytes.length || bytes.length - total > 64
                || pos < FDT_HEADER || strings < FDT_HEADER
                || stringsSize < 0 || stringsSize > total - strings
                || structureSize < 8 || structureSize > total - pos || (pos & 3) != 0) return false;
        int end = pos + structureSize, stringEnd = strings + stringsSize;
        if (b.getInt(pos) != 1 || bytes[pos + 4] != 0) return false;
        pos += 8; // BEGIN_NODE and the empty, four-byte padded name of the root.
        String model = "";
        boolean foundCompatible = false, samsung = false, soc = false;
        while (pos + 4 <= end) {
            int token = b.getInt(pos);
            pos += 4;
            if (token == 4) continue;  // FDT_NOP
            if (token == 1 || token == 2) { // A child begins or the root ends. No root property follows.
                return foundCompatible && soc && (model.equalsIgnoreCase("MT6833")
                        || (samsung && (model.isEmpty() || model.contains("SM-A226B"))));
            }
            if (token != 3 || pos + 8 > end) return false;
            int length = b.getInt(pos), name = b.getInt(pos + 4);
            pos += 8;
            if (length < 0 || length > end - pos || name < 0 || name >= stringsSize) return false;
            int nameStop = zero(bytes, strings + name, stringEnd);
            if (nameStop < 0) return false;
            String key = new String(bytes, strings + name, nameStop - strings - name, StandardCharsets.US_ASCII);
            if ("compatible".equals(key)) {
                if (foundCompatible) return false;
                foundCompatible = true;
                for (int at = pos; at < pos + length;) {
                    int stop = zero(bytes, at, pos + length);
                    if (stop <= at) return false;
                    String item = new String(bytes, at, stop - at, StandardCharsets.US_ASCII).toLowerCase(java.util.Locale.ROOT);
                    switch (item) {
                        case "samsung,a22x": samsung = true; break;
                        case "mediatek,mt6833": soc = true; break;
                        default: return false;
                    }
                    at = stop + 1;
                }
            } else if ("model".equals(key)) {
                if (!model.isEmpty() || length <= 1 || zero(bytes, pos, pos + length) != pos + length - 1) return false;
                model = new String(bytes, pos, length - 1, StandardCharsets.US_ASCII);
            }
            pos = (pos + length + 3) & ~3;
        }
        return false;
    }

    private static int zero(byte[] bytes, int from, int to) {
        for (int i = from; i < to; i++) if (bytes[i] == 0) return i;
        return -1;
    }

    /** The partition an AVB hash footer names, null without a footer. */
    private static String avbPartition(RandomAccessFile file, long size, long componentsEnd) throws IOException, Problem {
        byte[] footer = read(file, size - FOOTER, FOOTER);
        if (!"AVBf".equals(new String(footer, 0, 4, StandardCharsets.US_ASCII))) return null;
        ByteBuffer f = ByteBuffer.wrap(footer);  // AVB is big-endian
        long original = f.getLong(12), vbmetaOffset = f.getLong(20), vbmetaSize = f.getLong(28);
        if (original < componentsEnd || original > vbmetaOffset || vbmetaSize < VBMETA_HEADER
                || vbmetaSize > VBMETA_LIMIT || vbmetaOffset > size - FOOTER - vbmetaSize) {
            throw new Problem(BAD_AVB);
        }
        ByteBuffer v = ByteBuffer.wrap(read(file, vbmetaOffset, (int) vbmetaSize));
        if (!"AVB0".equals(new String(v.array(), 0, 4, StandardCharsets.US_ASCII))) throw new Problem(BAD_AVB);
        long authentication = v.getLong(12), auxiliary = v.getLong(20), descriptors = v.getLong(96), descriptorsSize = v.getLong(104);
        if (authentication < 0 || authentication > vbmetaSize - VBMETA_HEADER
                || auxiliary < 0 || auxiliary > vbmetaSize - VBMETA_HEADER - authentication
                || descriptors < 0 || descriptors > auxiliary || descriptorsSize < 0 || descriptorsSize > auxiliary - descriptors) {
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
        if (at != end || name == null) throw new Problem(BAD_AVB);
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
