package a;

import java.io.File;
import java.io.FileOutputStream;
import java.io.IOException;

/** Linux replacement for the Media Foundation streaming decoder: buffers the v2 source and delegates to ffmpeg (dec). */
public final class a implements s00 {
    private final v2 source;
    private final File temp;
    private final dec delegate;

    public a(v2 v22) {
        this.source = v22;
        File f = null;
        try {
            f = File.createTempFile("auvalys-", ".audio");
            f.deleteOnExit();
            byte[] buf = new byte[65536];
            long pos = 0;
            try (FileOutputStream out = new FileOutputStream(f)) {
                while (true) {
                    int n = v22.a(pos, buf, 0, buf.length);
                    if (n <= 0) break;
                    out.write(buf, 0, n);
                    pos += n;
                }
            }
            this.temp = f;
            this.delegate = new dec(f);
        } catch (IOException e) {
            if (f != null) f.delete();
            v22.close();
            throw new RuntimeException(e);
        }
    }

    @Override
    public long a() {
        return delegate.a();
    }

    @Override
    public int a(short[] out) {
        return delegate.a(out);
    }

    @Override
    public void seek(long sample) {
        delegate.seek(sample);
    }

    @Override
    public void close() {
        try { delegate.close(); } finally {
            source.close();
            if (temp != null) temp.delete();
        }
    }
}
