package nl.hermesh.dashboard;

import android.Manifest;
import android.app.Activity;
import android.bluetooth.BluetoothAdapter;
import android.bluetooth.BluetoothManager;
import android.bluetooth.le.BluetoothLeScanner;
import android.bluetooth.le.ScanCallback;
import android.bluetooth.le.ScanFilter;
import android.bluetooth.le.ScanResult;
import android.bluetooth.le.ScanSettings;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.net.NetworkRequest;
import android.net.wifi.WifiNetworkSpecifier;
import android.os.Build;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.ParcelUuid;
import android.provider.Settings;
import android.text.InputType;
import android.view.WindowManager;
import android.widget.Button;
import android.widget.EditText;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.TextView;
import java.io.DataOutputStream;
import java.io.InputStream;
import java.net.InetSocketAddress;
import java.net.Socket;
import java.net.URL;
import java.nio.charset.StandardCharsets;
import java.security.KeyStore;
import java.security.cert.CertificateFactory;
import java.security.cert.Certificate;
import java.util.ArrayList;
import java.util.Arrays;
import java.util.Collections;
import java.util.LinkedHashSet;
import javax.net.ssl.HttpsURLConnection;
import javax.net.ssl.SSLContext;
import javax.net.ssl.SSLHandshakeException;
import javax.net.ssl.SSLParameters;
import javax.net.ssl.SSLSocket;
import javax.net.ssl.TrustManagerFactory;

public final class WifiSetupActivity extends Activity {
    private static final ParcelUuid SERVICE = ParcelUuid.fromString("27663c92-1932-4c06-9fd8-ef510667490c");
    private static final String SETUP_ADDRESS = "192.168.4.1";
    private static final String GATEWAY_NAME = "smithome.local";
    private static final int PERMISSIONS = 1;
    private static final int ENABLE_BLUETOOTH = 2;
    private final Handler ui = new Handler(Looper.getMainLooper());
    private final LinkedHashSet<String> gateways = new LinkedHashSet<>();
    private ConnectivityManager connections;
    private ConnectivityManager.NetworkCallback wifiRequest;
    private BluetoothLeScanner scanner;
    private EditText networkName;
    private EditText password;
    private TextView status;
    private LinearLayout results;
    private Button search;
    private Button send;
    private String selected;
    private boolean sending;
    private boolean startedTransfer;
    private byte[] pendingKey;
    private volatile boolean closed;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_SECURE);
        connections = getSystemService(ConnectivityManager.class);

        ScrollView scroll = new ScrollView(this);
        scroll.setFillViewport(true);
        LinearLayout form = new LinearLayout(this);
        form.setOrientation(LinearLayout.VERTICAL);
        int padding = Math.round(24 * getResources().getDisplayMetrics().density);
        form.setPadding(padding, padding, padding, padding);
        form.setBackgroundColor(Color.rgb(23, 38, 51));
        scroll.addView(form);
        setContentView(scroll);

        TextView title = text("Nieuwe gateway instellen");
        title.setTextSize(26);
        form.addView(title);
        form.addView(text("Zet de nieuwe gateway aan en houd je telefoon in de buurt."));
        search = button("Zoek naar gateways", this::requestSearch);
        form.addView(search);
        results = new LinearLayout(this);
        results.setOrientation(LinearLayout.VERTICAL);
        form.addView(results);

        networkName = input("Naam van je thuiswifi (2,4 GHz)", InputType.TYPE_CLASS_TEXT);
        password = input("Wifiwachtwoord", InputType.TYPE_CLASS_TEXT | InputType.TYPE_TEXT_VARIATION_PASSWORD);
        form.addView(networkName);
        form.addView(password);
        if (Build.VERSION.SDK_INT < 29) {
            form.addView(button("Wifi-instellingen openen", () -> startActivity(new Intent(Settings.ACTION_WIFI_SETTINGS))));
        }
        send = button("Verbind gateway met thuiswifi", this::sendCredentials);
        send.setEnabled(false);
        form.addView(send);
        status = text("");
        form.addView(status);
    }

    private TextView text(String value) {
        TextView view = new TextView(this);
        view.setText(value);
        view.setTextSize(16);
        view.setTextColor(Color.WHITE);
        return view;
    }

    private Button button(String label, Runnable action) {
        Button button = new Button(this);
        button.setText(label);
        button.setOnClickListener(v -> action.run());
        return button;
    }

    private EditText input(String hint, int type) {
        EditText field = new EditText(this);
        field.setSingleLine(true);
        field.setHint(hint);
        field.setInputType(type);
        field.setTextColor(Color.WHITE);
        field.setHintTextColor(Color.rgb(183, 199, 212));
        field.setBackgroundTintList(ColorStateList.valueOf(Color.rgb(136, 178, 204)));
        field.setSaveEnabled(false);
        field.setImportantForAutofill(EditText.IMPORTANT_FOR_AUTOFILL_NO);
        return field;
    }

    private void requestSearch() {
        ArrayList<String> permissions = new ArrayList<>();
        if (Build.VERSION.SDK_INT >= 31) {
            permissions.add(Manifest.permission.BLUETOOTH_SCAN);
            permissions.add(Manifest.permission.BLUETOOTH_CONNECT);
        }
        if (Build.VERSION.SDK_INT >= 33) permissions.add(Manifest.permission.NEARBY_WIFI_DEVICES);
        else {
            permissions.add(Manifest.permission.ACCESS_FINE_LOCATION);
            permissions.add(Manifest.permission.ACCESS_COARSE_LOCATION);
        }
        permissions.removeIf(permission -> checkSelfPermission(permission) == PackageManager.PERMISSION_GRANTED);
        if (permissions.isEmpty()) startSearch();
        else requestPermissions(permissions.toArray(new String[0]), PERMISSIONS);
    }

    @Override public void onRequestPermissionsResult(int code, String[] permissions, int[] results) {
        super.onRequestPermissionsResult(code, permissions, results);
        if (code != PERMISSIONS) return;
        if (results.length == 0) return;
        for (int result : results) {
            if (result != PackageManager.PERMISSION_GRANTED) {
                status.setText("Geef Hermesh toegang tot apparaten in de buurt om de gateway te vinden.");
                return;
            }
        }
        startSearch();
    }

    @Override protected void onActivityResult(int code, int result, Intent data) {
        super.onActivityResult(code, result, data);
        if (code == ENABLE_BLUETOOTH && result == RESULT_OK) startSearch();
    }

    private final ScanCallback callback = new ScanCallback() {
        @Override public void onScanResult(int type, ScanResult result) {
            if (result.getScanRecord() == null) return;
            String id = result.getScanRecord().getDeviceName();
            if (id == null || !id.matches("[0-9A-F]{6}")) return;
            String name = "Hermesh-" + id;
            ui.post(() -> {
                if (closed || scanner == null || !gateways.add(name)) return;
                results.addView(button(name, () -> {
                    if (sending) return;
                    selected = name;
                    send.setEnabled(true);
                    status.setText(Build.VERSION.SDK_INT >= 29
                        ? "Gekozen gateway: " + name + ". Vul je thuiswifi in."
                        : "Verbind eerst via Wifi-instellingen met " + name + " en keer terug naar Hermesh.");
                }));
                if (selected == null) status.setText("Kies je gateway.");
            });
        }

        @Override public void onScanFailed(int code) {
            ui.post(() -> { if (!closed) finishSearch("Zoeken via Bluetooth is mislukt. Probeer opnieuw."); });
        }
    };

    private final Runnable scanTimeout = () -> finishSearch(gateways.isEmpty()
        ? "Geen gateway gevonden. Zet een nieuwe gateway opnieuw aan en probeer nog eens."
        : selected == null ? "Kies je gateway." : status.getText().toString());

    private void startSearch() {
        BluetoothManager manager = getSystemService(BluetoothManager.class);
        BluetoothAdapter adapter = manager == null ? null : manager.getAdapter();
        if (adapter == null) {
            status.setText("Deze telefoon ondersteunt geen Bluetooth voor installatie.");
            return;
        }
        stopSearch();
        if (!adapter.isEnabled()) {
            startActivityForResult(new Intent(BluetoothAdapter.ACTION_REQUEST_ENABLE), ENABLE_BLUETOOTH);
            return;
        }
        scanner = adapter.getBluetoothLeScanner();
        if (scanner == null) {
            status.setText("Bluetooth is nog niet beschikbaar. Probeer opnieuw.");
            return;
        }
        selected = null;
        gateways.clear();
        results.removeAllViews();
        send.setEnabled(false);
        search.setEnabled(false);
        status.setText("Zoeken naar gateways…");
        ScanFilter filter = new ScanFilter.Builder().setServiceUuid(SERVICE).build();
        ScanSettings settings = new ScanSettings.Builder().setScanMode(ScanSettings.SCAN_MODE_LOW_LATENCY).build();
        try {
            scanner.startScan(Collections.singletonList(filter), settings, callback);
            ui.postDelayed(scanTimeout, 12000);
        } catch (RuntimeException error) {
            finishSearch("Zoeken via Bluetooth is niet beschikbaar. Controleer de machtigingen.");
        }
    }

    private void stopSearch() {
        ui.removeCallbacks(scanTimeout);
        if (scanner != null) {
            try { scanner.stopScan(callback); } catch (RuntimeException ignored) {}
            scanner = null;
        }
    }

    private void finishSearch(String message) {
        stopSearch();
        search.setEnabled(!sending);
        status.setText(message);
    }

    private void sendCredentials() {
        if (sending || selected == null) return;
        byte[] ssid = networkName.getText().toString().getBytes(StandardCharsets.UTF_8);
        byte[] key = password.getText().toString().getBytes(StandardCharsets.UTF_8);
        if (ssid.length == 0 || ssid.length > 32 || key.length > 64) {
            Arrays.fill(key, (byte) 0);
            status.setText("Controleer de wifinaam en het wachtwoord.");
            return;
        }
        stopSearch();
        sending = true;
        startedTransfer = false;
        send.setEnabled(false);
        search.setEnabled(false);
        status.setText("Verbinding maken met " + selected + "…");

        if (Build.VERSION.SDK_INT >= 29) {
            requestSetupNetwork(ssid, key);
        } else {
            Network network = setupWifiNetwork();
            if (network == null) {
                Arrays.fill(key, (byte) 0);
                failed("Verbind je telefoon eerst met " + selected + ".");
                return;
            }
            transfer(network, ssid, key);
        }
    }

    @SuppressWarnings("deprecation")
    private Network setupWifiNetwork() {
        for (Network network : connections.getAllNetworks()) {
            NetworkCapabilities capabilities = connections.getNetworkCapabilities(network);
            if (capabilities != null && capabilities.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) return network;
        }
        return null;
    }

    private void requestSetupNetwork(byte[] ssid, byte[] key) {
        pendingKey = key;
        WifiNetworkSpecifier specifier = new WifiNetworkSpecifier.Builder().setSsid(selected).build();
        NetworkRequest request = new NetworkRequest.Builder()
            .addTransportType(NetworkCapabilities.TRANSPORT_WIFI)
            .removeCapability(NetworkCapabilities.NET_CAPABILITY_INTERNET)
            .setNetworkSpecifier(specifier).build();
        wifiRequest = new ConnectivityManager.NetworkCallback() {
            @Override public void onAvailable(Network network) {
                ui.post(() -> {
                    if (!closed && wifiRequest == this && !startedTransfer) {
                        startedTransfer = true;
                        pendingKey = null;
                        transfer(network, ssid, key);
                    }
                });
            }

            @Override public void onUnavailable() {
                ui.post(() -> {
                    if (closed || wifiRequest != this || startedTransfer) return;
                    failed("Geen verbinding met de gateway. Controleer of wifi aan staat en probeer opnieuw.");
                });
            }
        };
        try {
            connections.requestNetwork(request, wifiRequest, 25000);
        } catch (RuntimeException error) {
            failed("Android kan de tijdelijke wifi-verbinding niet openen. Controleer wifi en machtigingen.");
        }
    }

    private SSLContext setupTls() throws Exception {
        KeyStore anchors = KeyStore.getInstance(KeyStore.getDefaultType());
        anchors.load(null, null);
        try (InputStream ca = getResources().openRawResource(R.raw.hermesh_ca)) {
            anchors.setCertificateEntry("hermesh", CertificateFactory.getInstance("X.509").generateCertificate(ca));
        }
        TrustManagerFactory trust = TrustManagerFactory.getInstance(TrustManagerFactory.getDefaultAlgorithm());
        trust.init(anchors);
        SSLContext tls = SSLContext.getInstance("TLS");
        tls.init(null, trust.getTrustManagers(), null);
        return tls;
    }

    private void transfer(Network network, byte[] ssid, byte[] key) {
        new Thread(() -> {
            try (Socket route = network.getSocketFactory().createSocket()) {
                route.connect(new InetSocketAddress(SETUP_ADDRESS, 8443), 5000);
                route.setSoTimeout(7000);
                Certificate gateway;
                try (SSLSocket encrypted = (SSLSocket) setupTls().getSocketFactory()
                        .createSocket(route, GATEWAY_NAME, 8443, true)) {
                    SSLParameters parameters = encrypted.getSSLParameters();
                    parameters.setEndpointIdentificationAlgorithm("HTTPS");
                    encrypted.setSSLParameters(parameters);
                    encrypted.startHandshake();
                    gateway = encrypted.getSession().getPeerCertificates()[0];
                    if (closed) return;
                    DataOutputStream request = new DataOutputStream(encrypted.getOutputStream());
                    request.writeBytes("HMW1");
                    request.writeByte(ssid.length);
                    request.writeByte(key.length);
                    request.write(ssid);
                    request.write(key);
                    request.flush();
                    if (encrypted.getInputStream().read() != 1) throw new java.io.IOException("Setup not accepted");
                }
                Arrays.fill(key, (byte) 0);
                ui.post(() -> {
                    if (closed) return;
                    releaseWifi();
                    if (Build.VERSION.SDK_INT < 29) {
                        status.setText("Verbind je telefoon weer met je thuiswifi.");
                        results.addView(button("Wifi-instellingen openen", () -> startActivity(new Intent(Settings.ACTION_WIFI_SETTINGS))));
                    } else status.setText("De gateway maakt verbinding met je thuiswifi…");
                });
                waitForGateway(gateway);
            } catch (SSLHandshakeException certificateError) {
                ui.post(() -> failed("De identiteit van deze gateway kon niet worden gecontroleerd. De wifi-instellingen zijn niet verzonden."));
            } catch (Exception error) {
                ui.post(() -> failed("De installatieverbinding viel weg. Zoek de gateway opnieuw en probeer het nog eens."));
            } finally {
                Arrays.fill(key, (byte) 0);
            }
        }, "Hermesh-wifi-setup").start();
    }

    private void waitForGateway(Certificate gateway) throws InterruptedException {
        Thread.sleep(3000);
        ui.post(() -> GatewayLocator.discover(this, 30000, new GatewayLocator.Result() {
            @Override public void found(String origin) {
                if (closed) return;
                new Thread(() -> {
                    HttpsURLConnection connection = null;
                    boolean same = false;
                    try {
                        connection = GatewayLocator.openPinned(WifiSetupActivity.this, origin, "/");
                        connection.setConnectTimeout(2000);
                        connection.setReadTimeout(2000);
                        same = connection.getResponseCode() >= 200
                            && gateway.equals(connection.getServerCertificates()[0]);
                    } catch (Exception ignored) {}
                    finally { if (connection != null) connection.disconnect(); }
                    final boolean matched = same;
                    ui.post(() -> {
                        if (closed) return;
                        if (matched) { setResult(RESULT_OK); finish(); }
                        else WifiSetupActivity.this.failed("De gevonden gateway is niet dezelfde als die je hebt ingesteld.");
                    });
                }, "Hermesh-setup-verify").start();
            }
            @Override public void failed() {
                if (!closed) WifiSetupActivity.this.failed("Gateway niet gevonden op je thuiswifi. Controleer het wifiwachtwoord en probeer opnieuw.");
            }
        }));
    }

    private void failed(String message) {
        if (closed) return;
        releaseWifi();
        sending = false;
        send.setEnabled(selected != null);
        search.setEnabled(true);
        status.setText(message);
    }

    private void releaseWifi() {
        if (pendingKey != null) {
            Arrays.fill(pendingKey, (byte) 0);
            pendingKey = null;
        }
        if (wifiRequest == null) return;
        try { connections.unregisterNetworkCallback(wifiRequest); } catch (IllegalArgumentException ignored) {}
        wifiRequest = null;
    }

    @Override protected void onDestroy() {
        closed = true;
        stopSearch();
        releaseWifi();
        super.onDestroy();
    }
}
