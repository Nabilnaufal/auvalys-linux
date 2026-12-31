package a;

import java.io.File;
import java.io.FileNotFoundException;
import java.nio.charset.StandardCharsets;
import java.util.Arrays;
import java.util.HashSet;
import java.util.Set;

/** Linux replacement for the Windows decoder factory: always route through the ffmpeg decoder. */
public final class rt {
    public static final rt a = new rt();
    public static final Set b = new HashSet<>(Arrays.asList(
            "mp3", "flac", "m4a", "aac", "mp4", "wav", "wma", "opus", "ogg", "oga"));

    public static final int a(byte[] byArray, int n11) {
        return byArray[n11] & 0xFF;
    }

    public static final String b(byte[] byArray, int n11) {
        return new String(byArray, n11, 4, StandardCharsets.ISO_8859_1);
    }

    public final Set a() {
        return b;
    }

    public final s00 a(File file) {
        if (file == null || !file.isFile()) {
            throw new RuntimeException(new FileNotFoundException(file == null ? "null" : file.getName()));
        }
        return new dec(file);
    }

    public final long b(v2 v22) {
        long l11 = 0;
        byte[] object = new byte[10];
        while (v22.a(l11, object, 0, 10) == 10
                && object[0] == 'I' && object[1] == 'D' && object[2] == '3') {
            long l12 = 0;
            for (int i = 6; i < 10; i++) {
                l12 = (l12 << 7) | ((long) object[i] & 0x7FL);
            }
            l12 = 10L + l12;
            long l13 = (object[5] & 0x10) != 0 ? 10 : 0;
            l11 += l12 + l13;
        }
        return l11;
    }

    public final s00 a(v2 v22) {
        return null;
    }
}
