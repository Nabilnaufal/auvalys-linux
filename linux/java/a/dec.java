package a;

import java.io.File;
import java.io.IOException;
import java.io.InputStream;
import java.util.ArrayList;
import java.util.List;
import java.util.concurrent.TimeUnit;

/** Linux audio decoder: pipes ffmpeg PCM (48 kHz stereo s16le) into the app's jk pipeline. */
public final class dec extends jk {
    private static final int RATE = 48000;
    private static final int CHANNELS = 2;
    private static final int FRAME_BYTES = CHANNELS * 2;
    private static final int CHUNK_BYTES = 65536;

    private final File file;
    private final String ffmpeg;
    private final String ffprobe;
    private Process proc;
    private InputStream in;
    private final byte[] pcm = new byte[CHUNK_BYTES + FRAME_BYTES];
    private int pcmLen = 0;
    private int pcmPos = 0;
    private long durationMs;
    private long startSample = 0;
    private boolean atEof = false;

    public dec(File file) {
        this.file = file;
        this.ffmpeg = envOr("AUVALYS_FFMPEG", "ffmpeg");
        this.ffprobe = envOr("AUVALYS_FFPROBE", "ffprobe");
        this.b(RATE, CHANNELS);
        this.durationMs = probeDuration();
        start(0);
    }

    private static String envOr(String key, String def) {
        String v = System.getenv(key);
        return (v != null && !v.isEmpty()) ? v : def;
    }

    private long probeDuration() {
        try {
            ProcessBuilder pb = new ProcessBuilder(ffprobe, "-v", "error",
                    "-show_entries", "format=duration", "-of", "default=nw=1:nk=1",
                    file.getAbsolutePath());
            pb.redirectError(ProcessBuilder.Redirect.DISCARD);
            Process p = pb.start();
            byte[] out = p.getInputStream().readAllBytes();
            if (!p.waitFor(5, TimeUnit.SECONDS)) { p.destroyForcibly(); return 0; }
            if (p.exitValue() != 0) return 0;
            String s = new String(out).trim();
            double sec = Double.parseDouble(s);
            return Math.round(sec * 1000.0);
        } catch (Throwable t) {
            return 0;
        }
    }

    private synchronized void start(double seconds) {
        stopProcess();
        List<String> cmd = new ArrayList<>();
        cmd.add(ffmpeg);
        cmd.add("-v");
        cmd.add("error");
        cmd.add("-nostdin");
        if (seconds > 0.0001) {
            cmd.add("-ss");
            cmd.add(String.format(java.util.Locale.ROOT, "%.6f", seconds));
        }
        cmd.add("-i");
        cmd.add(file.getAbsolutePath());
        cmd.add("-f");
        cmd.add("s16le");
        cmd.add("-acodec");
        cmd.add("pcm_s16le");
        cmd.add("-ac");
        cmd.add(String.valueOf(CHANNELS));
        cmd.add("-ar");
        cmd.add(String.valueOf(RATE));
        cmd.add("-");
        try {
            ProcessBuilder pb = new ProcessBuilder(cmd);
            pb.redirectError(ProcessBuilder.Redirect.DISCARD);
            proc = pb.start();
            in = proc.getInputStream();
        } catch (IOException e) {
            proc = null;
            in = null;
            throw new RuntimeException("ffmpeg tidak ditemukan (perlu paket ffmpeg): " + e.getMessage(), e);
        }
        pcmLen = 0;
        pcmPos = 0;
        atEof = false;
    }

    private void stopProcess() {
        if (in != null) { try { in.close(); } catch (IOException ignored) {} in = null; }
        if (proc != null) {
            proc.destroy();
            try {
                if (!proc.waitFor(300, TimeUnit.MILLISECONDS)) proc.destroyForcibly();
            } catch (InterruptedException e) {
                proc.destroyForcibly();
                Thread.currentThread().interrupt();
            }
            proc = null;
        }
    }

    private void fill() {
        if (in == null) { atEof = true; return; }
        if (pcmPos > 0 && pcmPos < pcmLen) {
            System.arraycopy(pcm, pcmPos, pcm, 0, pcmLen - pcmPos);
            pcmLen -= pcmPos;
        } else if (pcmPos >= pcmLen) {
            pcmLen = 0;
        }
        pcmPos = 0;
        try {
            while (pcmLen + FRAME_BYTES <= CHUNK_BYTES) {
                int n = in.read(pcm, pcmLen, CHUNK_BYTES - pcmLen);
                if (n <= 0) { atEof = true; break; }
                pcmLen += n;
            }
        } catch (IOException e) {
            atEof = true;
        }
    }

    @Override
    public int b() {
        if (pcmPos + FRAME_BYTES > pcmLen) fill();
        int frames = (pcmLen - pcmPos) / FRAME_BYTES;
        if (frames <= 0) {
            if (atEof) stopProcess();
            return -1;
        }
        int samples = frames * CHANNELS;
        float[] f = new float[samples];
        int p = pcmPos;
        for (int i = 0; i < samples; i++) {
            int lo = pcm[p] & 0xFF;
            int hi = pcm[p + 1];
            int v = (short) ((hi << 8) | lo);
            f[i] = v / 32768.0f;
            p += 2;
        }
        pcmPos += frames * FRAME_BYTES;
        this.a(f);
        return frames;
    }

    @Override
    public void a(long sample) {
        if (sample < 0) sample = 0;
        startSample = sample;
        start((double) sample / (double) RATE);
    }

    @Override
    public long a() {
        return durationMs;
    }

    @Override
    public void close() {
        stopProcess();
    }
}
