package nl.hermesh.dashboard;

import android.content.Context;
import android.net.nsd.NsdManager;
import android.net.nsd.NsdServiceInfo;
import android.net.wifi.WifiManager;
import android.net.http.SslCertificate;
import android.net.http.SslError;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import java.io.InputStream;
import java.net.InetAddress;
import java.net.URL;
import java.security.KeyStore;
import java.security.cert.CertificateFactory;
import java.security.cert.X509Certificate;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicBoolean;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLContext;
import javax.net.ssl.TrustManager;
import javax.net.ssl.X509TrustManager;

/** Local DNS-SD discovery. An advertised address is never trusted until TLS identity matches. */
final class GatewayLocator {
    interface Result { void found(String origin); void failed(); }
    private static final String SERVICE = "_hermesh._tcp.";
    private static final String PREFS = "gateway";
    private static final String KEY = "origin";
    private static final Handler UI = new Handler(Looper.getMainLooper());

    static String saved(Context context) {
        return context.getSharedPreferences(PREFS, Context.MODE_PRIVATE).getString(KEY, null);
    }
    static void remember(Context context, String origin) {
        if (safeOrigin(origin)) context.getSharedPreferences(PREFS, Context.MODE_PRIVATE)
            .edit().putString(KEY, origin).apply();
    }
    static boolean safeOrigin(String value) {
        if (value == null) return false;
        try {
            URL url = new URL(value);
            return "https".equals(url.getProtocol()) && url.getPort() == -1
                && url.getUserInfo() == null && url.getPath().isEmpty()
                && url.getQuery() == null && url.getRef() == null
                && url.getHost() != null && !url.getHost().isEmpty();
        } catch (Exception ignored) { return false; }
    }
    private static X509Certificate gatewayCertificate(Context context) throws Exception {
        try (InputStream input = context.getResources().openRawResource(R.raw.hermesh_gateway)) {
            return (X509Certificate) CertificateFactory.getInstance("X.509").generateCertificate(input);
        }
    }
    private static boolean sameCertificate(Context context, X509Certificate candidate) {
        try {
            candidate.checkValidity();
            return Arrays.equals(candidate.getEncoded(), gatewayCertificate(context).getEncoded());
        } catch (Exception ignored) { return false; }
    }
    static boolean pinnedSslMismatch(Context context, SslError error, String origin) {
        if (error == null || !safeOrigin(origin)) return false;
        try {
            URL target = new URL(error.getUrl());
            if (!origin.equals(target.getProtocol() + "://" + target.getHost())) return false;
            if (!error.hasError(SslError.SSL_IDMISMATCH)) return false;
            for (int kind = SslError.SSL_NOTYETVALID; kind <= SslError.SSL_INVALID; kind++) {
                if (kind != SslError.SSL_IDMISMATCH && error.hasError(kind)) return false;
            }
            X509Certificate leaf = null;
            SslCertificate certificate = error.getCertificate();
            if (certificate == null) return false;
            if (Build.VERSION.SDK_INT >= 29) leaf = certificate.getX509Certificate();
            if (leaf == null) {
                Bundle state = SslCertificate.saveState(certificate);
                byte[] der = state == null ? null : state.getByteArray("x509-certificate");
                if (der != null) leaf = (X509Certificate) CertificateFactory.getInstance("X.509")
                    .generateCertificate(new java.io.ByteArrayInputStream(der));
            }
            return leaf != null && sameCertificate(context, leaf);
        } catch (Exception ignored) { return false; }
    }
    static HttpsURLConnection openPinned(Context context, String origin, String path) throws Exception {
        if (!safeOrigin(origin)) throw new java.io.IOException("Ongeldig gatewayadres");
        final X509Certificate expected = gatewayCertificate(context);
        X509TrustManager pin = new X509TrustManager() {
            @Override public X509Certificate[] getAcceptedIssuers() { return new X509Certificate[]{expected}; }
            @Override public void checkClientTrusted(X509Certificate[] chain, String authType) throws java.security.cert.CertificateException {
                throw new java.security.cert.CertificateException("Clientcertificaat niet verwacht");
            }
            @Override public void checkServerTrusted(X509Certificate[] chain, String authType) throws java.security.cert.CertificateException {
                if (chain == null || chain.length == 0 || !sameCertificate(context, chain[0]))
                    throw new java.security.cert.CertificateException("Onbekende gateway");
            }
        };
        SSLContext ssl = SSLContext.getInstance("TLS");
        ssl.init(null, new TrustManager[]{pin}, null);
        HttpsURLConnection connection = (HttpsURLConnection) new URL(origin + path).openConnection();
        connection.setSSLSocketFactory(ssl.getSocketFactory());
        connection.setHostnameVerifier((host, session) -> {
            try { return origin.equals("https://" + host)
                && sameCertificate(context, (X509Certificate) session.getPeerCertificates()[0]); }
            catch (Exception ignored) { return false; }
        });
        return connection;
    }
    static void discover(Context context, int timeoutMs, Result callback) {
        Context app = context.getApplicationContext();
        NsdManager nsd = (NsdManager) app.getSystemService(Context.NSD_SERVICE);
        if (nsd == null) { UI.post(callback::failed); return; }
        WifiManager wifi = (WifiManager) app.getSystemService(Context.WIFI_SERVICE);
        WifiManager.MulticastLock multicast = wifi == null ? null : wifi.createMulticastLock("Hermesh-discovery");
        if (multicast != null) {
            multicast.setReferenceCounted(false);
            multicast.acquire();
        }
        AtomicBoolean finished = new AtomicBoolean(false);
        AtomicBoolean resolving = new AtomicBoolean(false);
        final NsdManager.DiscoveryListener[] slot = new NsdManager.DiscoveryListener[1];
        Runnable fail = () -> {
            if (!finished.compareAndSet(false, true)) return;
            try { nsd.stopServiceDiscovery(slot[0]); } catch (RuntimeException ignored) {}
            if (multicast != null && multicast.isHeld()) multicast.release();
            UI.post(callback::failed);
        };
        slot[0] = new NsdManager.DiscoveryListener() {
            @Override public void onDiscoveryStarted(String type) {}
            @Override public void onServiceLost(NsdServiceInfo info) {}
            @Override public void onDiscoveryStopped(String type) {}
            @Override public void onStartDiscoveryFailed(String type, int error) { fail.run(); }
            @Override public void onStopDiscoveryFailed(String type, int error) {}
            @Override public void onServiceFound(NsdServiceInfo info) {
                if (finished.get() || info.getServiceType() == null
                    || !info.getServiceType().startsWith("_hermesh._tcp")
                    || !resolving.compareAndSet(false, true)) return;
                try { nsd.resolveService(info, new NsdManager.ResolveListener() {
                    @Override public void onResolveFailed(NsdServiceInfo service, int error) { resolving.set(false); }
                    @Override public void onServiceResolved(NsdServiceInfo service) {
                        if (finished.get() || service.getPort() != 443 || service.getHost() == null) {
                            resolving.set(false); return;
                        }
                        InetAddress address = service.getHost();
                        if (!(address instanceof java.net.Inet4Address) || !address.isSiteLocalAddress()) {
                            resolving.set(false); return;
                        }
                        String origin = "https://" + address.getHostAddress();
                        new Thread(() -> {
                            boolean verified = false;
                            HttpsURLConnection connection = null;
                            try {
                                connection = openPinned(app, origin, "/");
                                connection.setConnectTimeout(2000);
                                connection.setReadTimeout(2000);
                                connection.setInstanceFollowRedirects(false);
                                int status = connection.getResponseCode();
                                verified = status >= 200 && status < 500;
                            } catch (Exception ignored) {}
                            finally { if (connection != null) connection.disconnect(); }
                            if (verified && finished.compareAndSet(false, true)) {
                                try { nsd.stopServiceDiscovery(slot[0]); } catch (RuntimeException ignored) {}
                                if (multicast != null && multicast.isHeld()) multicast.release();
                                remember(app, origin);
                                UI.post(() -> callback.found(origin));
                            } else resolving.set(false);
                        }, "Hermesh-gateway-verify").start();
                    }
                }); } catch (RuntimeException ignored) { resolving.set(false); }
            }
        };
        UI.postDelayed(fail, timeoutMs);
        try { nsd.discoverServices(SERVICE, NsdManager.PROTOCOL_DNS_SD, slot[0]); }
        catch (RuntimeException ignored) { fail.run(); }
    }
    private GatewayLocator() {}
}
