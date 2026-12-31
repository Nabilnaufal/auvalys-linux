package a;

import java.io.FileInputStream;
import java.io.InputStream;
import java.security.KeyStore;
import java.security.cert.CertificateException;
import java.security.cert.X509Certificate;
import java.util.ArrayList;
import java.util.List;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLSocketFactory;
import javax.net.ssl.TrustManager;
import javax.net.ssl.TrustManagerFactory;
import javax.net.ssl.X509TrustManager;
import okhttp3.OkHttpClient;

/** Linux replacement for the Windows trust-store wrapper: uses the JRE cacerts as the extra root store. */
public final class fz implements X509TrustManager {
    public static final fz a = new fz();
    public static final X509TrustManager b = a.find(null);
    private volatile X509TrustManager extra;

    public static X509TrustManager c() {
        try {
            String path = System.getProperty("javax.net.ssl.trustStore");
            if (path == null) {
                String home = System.getProperty("java.home");
                java.io.File f = new java.io.File(home, "lib/security/cacerts");
                if (!f.isFile()) f = new java.io.File(home, "conf/security/cacerts");
                if (!f.isFile()) return null;
                path = f.getPath();
            }
            String pass = System.getProperty("javax.net.ssl.trustStorePassword", "changeit");
            KeyStore ks = KeyStore.getInstance(KeyStore.getDefaultType());
            try (InputStream in = new FileInputStream(path)) {
                ks.load(in, pass.toCharArray());
            }
            return a.find(ks);
        } catch (Throwable t) {
            return null;
        }
    }

    @Override
    public void checkServerTrusted(X509Certificate[] chain, String authType) throws CertificateException {
        try {
            b.checkServerTrusted(chain, authType);
            return;
        } catch (CertificateException e) {
            X509TrustManager m = this.a();
            if (m != null) {
                m.checkServerTrusted(chain, authType);
                return;
            }
            throw e;
        }
    }

    @Override
    public void checkClientTrusted(X509Certificate[] chain, String authType) throws CertificateException {
        b.checkClientTrusted(chain, authType);
    }

    @Override
    public X509Certificate[] getAcceptedIssuers() {
        return b.getAcceptedIssuers();
    }

    public int b() {
        X509TrustManager m = a();
        return m != null ? m.getAcceptedIssuers().length : 0;
    }

    public OkHttpClient a(OkHttpClient client) {
        try {
            OkHttpClient.Builder builder = client.newBuilder();
            SSLContext ctx = SSLContext.getInstance("TLS");
            ctx.init(null, new TrustManager[]{a}, null);
            SSLSocketFactory sf = ctx.getSocketFactory();
            return builder.sslSocketFactory(sf, this).build();
        } catch (Exception e) {
            throw new RuntimeException(e);
        }
    }

    public X509TrustManager find(KeyStore ks) {
        try {
            TrustManagerFactory tmf = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
            tmf.init(ks);
            List<X509TrustManager> list = new ArrayList<>();
            for (TrustManager tm : tmf.getTrustManagers()) {
                if (tm instanceof X509TrustManager) list.add((X509TrustManager) tm);
            }
            return list.isEmpty() ? null : list.get(0);
        } catch (Exception e) {
            return null;
        }
    }

    public X509TrustManager a() {
        if (extra == null) extra = c();
        return extra;
    }
}
