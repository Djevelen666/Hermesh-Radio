package nl.hermesh.dashboard;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.DownloadManager;
import android.Manifest;
import android.content.Context;
import android.content.Intent;
import android.content.pm.PackageManager;
import android.content.res.ColorStateList;
import android.graphics.Color;
import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.graphics.drawable.RippleDrawable;
import android.graphics.drawable.StateListDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Build;
import android.os.Environment;
import android.provider.Settings;
import android.view.Gravity;
import android.view.View;
import android.webkit.CookieManager;
import android.webkit.SslErrorHandler;
import android.net.http.SslError;
import android.webkit.WebChromeClient;
import android.webkit.WebResourceError;
import android.webkit.WebResourceRequest;
import android.webkit.WebResourceResponse;
import android.webkit.WebSettings;
import android.webkit.WebView;
import android.webkit.WebViewClient;
import android.widget.Button;
import android.widget.FrameLayout;
import android.widget.LinearLayout;
import android.widget.TextView;
import android.widget.ImageView;
import android.widget.EditText;
import android.widget.Toast;
import java.io.ByteArrayInputStream;
import java.io.ByteArrayOutputStream;
import java.io.InputStream;
import android.util.Base64;
import java.util.Collections;
import com.google.zxing.integration.android.IntentIntegrator;
import com.google.zxing.integration.android.IntentResult;

public final class MainActivity extends Activity {
    private static final String APP_DOWNLOAD_URL="https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/downloads/Hermesh.apk";
    private static final String APP_UPDATE_URL="https://raw.githubusercontent.com/Djevelen666/Hermesh-Radio/main/downloads/latest.json";
    private static final int SPLASH_BACKGROUND_COLOR = Color.rgb(0,7,20);
    private static final int APP_CHROME_COLOR = Color.rgb(23,38,51);
    private static final int WIFI_SETUP_REQUEST = 14;
    private static final int REPORT_PERMISSION_REQUEST = 15;
    private static final int WOOD_PERMISSION_REQUEST = 16;
    private static final int SCAN_CAMERA_PERMISSION_REQUEST = 17;
    private static final int BACKGROUND_IMAGE_REQUEST = 18;
    private String launchUrl;
    private String gatewayOrigin;
    private String pendingInviteOrigin;
    private boolean discovering;
    private boolean verifyingInviteOrigin;
    private boolean rediscovered;
    private WebView web;
    private LinearLayout error;
    private TextView errorText;
    private FrameLayout splash;
    private SplashPulseView splashAnimation;
    private FrameLayout root;
    private View onboarding;
    private EditText manualAddress;
    private boolean scanStarting;

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        launchUrl=resolveLaunchUrl(getIntent());
        pendingInviteOrigin=launchUrl!=null && launchUrl.startsWith("/join#invite=")
            ? inviteOrigin(getIntent().getData()) : null;
        gatewayOrigin=pendingInviteOrigin==null?GatewayLocator.saved(this):null;
        getWindow().setStatusBarColor(APP_CHROME_COLOR);
        getWindow().setNavigationBarColor(APP_CHROME_COLOR);
        root = new FrameLayout(this);
        root.setBackgroundColor(SPLASH_BACKGROUND_COLOR);
        setContentView(root);
        if(isScanInviteIntent(getIntent())) {
            showOnboarding();
            root.post(() -> scanInvite());
            return;
        }
        if (launchUrl == null && !getPreferences(MODE_PRIVATE).getBoolean("onboardingComplete", false)) {
            showOnboarding();
        } else showSplashAndStart();
    }

    private void showSplashAndStart() {
        if (onboarding != null) { root.removeView(onboarding); onboarding=null; }
        getWindow().setStatusBarColor(SPLASH_BACKGROUND_COLOR);
        getWindow().setNavigationBarColor(SPLASH_BACKGROUND_COLOR);
        root.setBackgroundColor(SPLASH_BACKGROUND_COLOR);
        splash = new FrameLayout(this);
        splash.setBackgroundColor(SPLASH_BACKGROUND_COLOR);
        splash.setContentDescription("Hermesh start op");
        splash.setClickable(true);
        ImageView splashImage = new ImageView(this);
        splashImage.setScaleType(ImageView.ScaleType.FIT_CENTER);
        splashImage.setImageResource(R.drawable.hermesh_splash);
        splash.addView(splashImage, new FrameLayout.LayoutParams(-1,-1));
        splashAnimation = new SplashPulseView(this);
        splash.addView(splashAnimation, new FrameLayout.LayoutParams(-1,-1));
        root.addView(splash, new FrameLayout.LayoutParams(-1,-1));
        splashAnimation.start();
        // Laat het opstartbeeld eerst tekenen voordat WebView wordt gemaakt.
        splash.postOnAnimation(new Runnable() {
            @Override public void run() {
                if (splash == null) return;
                splash.post(new Runnable() {
                    @Override public void run() {
                        if (!isFinishing() && !isDestroyed()) {
                            if(web==null) startWeb(); else connect();
                        }
                    }
                });
            }
        });
    }

    private LinearLayout onboardingPage(String title, String text) {
        LinearLayout page=new LinearLayout(this);
        page.setOrientation(LinearLayout.VERTICAL);
        page.setGravity(Gravity.CENTER);
        page.setPadding(dp(24),dp(28),dp(24),dp(28));
        page.setBackgroundColor(Color.rgb(23,38,51));
        TextView heading=new TextView(this); heading.setText(title); heading.setTextSize(27); heading.setTextColor(Color.WHITE);
        page.addView(heading);
        TextView body=new TextView(this); body.setText(text); body.setTextSize(16); body.setTextColor(Color.rgb(210,222,232));
        body.setGravity(Gravity.CENTER); body.setPadding(0,dp(16),0,dp(20)); page.addView(body);
        return page;
    }

    private GradientDrawable buttonSurface(int fill, int border) {
        GradientDrawable surface=new GradientDrawable();
        surface.setCornerRadius(dp(14));
        surface.setColor(fill);
        surface.setStroke(dp(1),border);
        return surface;
    }

    private Button onboardingButton(String text, boolean primary, View.OnClickListener action) {
        int accent=Color.rgb(96,165,250);
        int fill=primary?accent:Color.rgb(32,53,68);
        int border=primary?accent:Color.rgb(68,95,115);
        StateListDrawable surface=new StateListDrawable();
        surface.addState(new int[]{android.R.attr.state_focused},
            buttonSurface(primary?Color.rgb(147,197,253):fill,accent));
        surface.addState(new int[]{},buttonSurface(fill,border));

        Button button=new Button(this);
        button.setText(text);
        button.setAllCaps(false);
        button.setTextSize(16);
        button.setTypeface(Typeface.create("sans-serif-medium",Typeface.NORMAL));
        button.setTextColor(primary?Color.rgb(12,30,44):Color.rgb(231,241,248));
        button.setMinHeight(dp(52));
        button.setGravity(Gravity.CENTER);
        button.setBackgroundTintList(null);
        button.setStateListAnimator(null);
        button.setBackground(new RippleDrawable(
            ColorStateList.valueOf(primary?0x260C1E2C:0x3360A5FA),surface,null));
        button.setPadding(dp(16),dp(10),dp(16),dp(10));
        button.setOnClickListener(action);
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-1,-2);
        lp.topMargin=dp(10);
        button.setLayoutParams(lp);
        return button;
    }

    private void showOnboarding() {
        if(onboarding!=null)root.removeView(onboarding);
        LinearLayout page=onboardingPage("Welkom bij Hermesh", "Kies of je een bestaande gateway wilt openen of een nieuwe gateway wilt instellen.");
        page.addView(onboardingButton("Bestaande gateway gebruiken", true, new View.OnClickListener() {
            @Override public void onClick(View v) {
                launchUrl=null; showSplashAndStart();
            }
        }));
        page.addView(onboardingButton("Uitnodiging scannen", false, v -> scanInvite()));
        page.addView(onboardingButton("Nieuwe installatie instellen", false, new View.OnClickListener() {
            @Override public void onClick(View v) { startWifiSetup(); }
        }));
        onboarding=page; root.addView(page,new FrameLayout.LayoutParams(-1,-1));
    }

    private void startWifiSetup() {
        startActivityForResult(new Intent(this, WifiSetupActivity.class), WIFI_SETUP_REQUEST);
    }

    @Override protected void onActivityResult(int requestCode, int resultCode, Intent data) {
        super.onActivityResult(requestCode, resultCode, data);
        if(requestCode==BACKGROUND_IMAGE_REQUEST) {
            if(resultCode==RESULT_OK && data!=null && data.getData()!=null) importBackgroundImage(data.getData());
            return;
        }
        IntentResult scan=IntentIntegrator.parseActivityResult(requestCode,resultCode,data);
        if(scan!=null) {
            scanStarting=false;
            if(scan.getContents()!=null) useScannedInvite(scan.getContents());
            return;
        }
        if (requestCode == WIFI_SETUP_REQUEST && resultCode == RESULT_OK) {
            launchUrl = null;
            gatewayOrigin = null;
            if (web == null) showSplashAndStart();
            else connect();
        }
    }

    private void downloadAppUpdate() {
        try {
            DownloadManager manager=(DownloadManager)getSystemService(Context.DOWNLOAD_SERVICE);
            DownloadManager.Request request=new DownloadManager.Request(Uri.parse(APP_DOWNLOAD_URL));
            request.setTitle("Hermesh-update");
            request.setDescription("Android-app downloaden");
            request.setMimeType("application/vnd.android.package-archive");
            request.setNotificationVisibility(DownloadManager.Request.VISIBILITY_VISIBLE_NOTIFY_COMPLETED);
            String name="Hermesh-update-"+System.currentTimeMillis()+".apk";
            if(Build.VERSION.SDK_INT>=29) request.setDestinationInExternalPublicDir(Environment.DIRECTORY_DOWNLOADS,name);
            else request.setDestinationInExternalFilesDir(this,Environment.DIRECTORY_DOWNLOADS,name);
            manager.enqueue(request);
            Toast.makeText(this,"Download gestart; volg de melding op je telefoon.",Toast.LENGTH_LONG).show();
        } catch(Exception failure) {
            Toast.makeText(this,"Download starten mislukt.",Toast.LENGTH_LONG).show();
        }
    }

    private void chooseBackgroundImage() {
        Intent pick=new Intent(Intent.ACTION_GET_CONTENT);
        pick.setType("image/*");pick.addCategory(Intent.CATEGORY_OPENABLE);
        try {startActivityForResult(Intent.createChooser(pick,"Achtergrondfoto kiezen"),BACKGROUND_IMAGE_REQUEST);}
        catch(Exception failure) {Toast.makeText(this,"Galerij niet beschikbaar.",Toast.LENGTH_SHORT).show();}
    }

    private void importBackgroundImage(Uri uri) {
        if(!"content".equals(uri.getScheme()) || web==null) return;
        String mime=getContentResolver().getType(uri);
        if(mime==null || !mime.startsWith("image/")) return;
        new Thread(()->{
            try {
                BitmapFactory.Options options=new BitmapFactory.Options();options.inJustDecodeBounds=true;
                try(InputStream input=getContentResolver().openInputStream(uri)) {BitmapFactory.decodeStream(input,null,options);}
                if(options.outWidth<1 || options.outHeight<1) throw new IllegalArgumentException("Geen afbeelding");
                options.inJustDecodeBounds=false;options.inSampleSize=1;
                while(Math.max(options.outWidth/options.inSampleSize,options.outHeight/options.inSampleSize)>1800) options.inSampleSize*=2;
                Bitmap source;
                try(InputStream input=getContentResolver().openInputStream(uri)) {source=BitmapFactory.decodeStream(input,null,options);}
                if(source==null) throw new IllegalArgumentException("Geen afbeelding");
                int max=Math.max(source.getWidth(),source.getHeight());
                Bitmap scaled=max>1600?Bitmap.createScaledBitmap(source,Math.round(source.getWidth()*1600f/max),Math.round(source.getHeight()*1600f/max),true):source;
                ByteArrayOutputStream bytes=new ByteArrayOutputStream();scaled.compress(Bitmap.CompressFormat.JPEG,75,bytes);
                if(scaled!=source) scaled.recycle();source.recycle();
                String encoded=Base64.encodeToString(bytes.toByteArray(),Base64.NO_WRAP);
                if(encoded.length()>1800000) throw new IllegalArgumentException("Foto te groot");
                runOnUiThread(()->web.evaluateJavascript("window.hermeshSetBackgroundImage('data:image/jpeg;base64,"+encoded+"')",null));
            } catch(Exception failure) {
                runOnUiThread(()->Toast.makeText(this,"Foto verwerken mislukt.",Toast.LENGTH_LONG).show());
            }
        }).start();
    }

    private void scanInvite() {
        if(scanStarting || isFinishing() || isDestroyed()) return;
        scanStarting=true;
        if(checkSelfPermission(Manifest.permission.CAMERA)!=PackageManager.PERMISSION_GRANTED) {
            requestPermissions(new String[]{Manifest.permission.CAMERA},SCAN_CAMERA_PERMISSION_REQUEST);
            return;
        }
        launchInviteScanner();
    }

    private void launchInviteScanner() {
        try {
            IntentIntegrator integrator=new IntentIntegrator(this)
                .setDesiredBarcodeFormats(IntentIntegrator.QR_CODE)
                .setPrompt("Scan de Hermesh-uitnodiging")
                .setBeepEnabled(false)
                .setOrientationLocked(false);
            Intent scanIntent=integrator.createScanIntent();
            // De bibliotheek voegt NEW_DOCUMENT toe; dat mag niet bij een resultaat.
            scanIntent.setFlags(0);
            startActivityForResult(scanIntent,IntentIntegrator.REQUEST_CODE);
        } catch(RuntimeException failure) {
            scanStarting=false;
            new AlertDialog.Builder(this).setTitle("Scanner niet beschikbaar")
                .setMessage("De camera kon niet worden geopend. Controleer de cameratoegang voor Hermesh in Android-instellingen.")
                .setPositiveButton("OK",null).show();
        }
    }

    private void useScannedInvite(String value) {
        Uri uri=Uri.parse(value.trim());
        String target=resolveLaunchUrl(new Intent(Intent.ACTION_VIEW,uri));
        if(target==null) {
            if("https".equalsIgnoreCase(uri.getScheme()) && "/join".equals(uri.getPath())) {
                String fragment=uri.getFragment();
                String code=fragment==null?null:Uri.parse("hermesh://invite?"+fragment).getQueryParameter("invite");
                if(code!=null && code.matches("[0-9a-fA-F]{24}")) target="/join#invite="+code.toLowerCase(java.util.Locale.ROOT);
            }
        }
        if(target==null) {
            new AlertDialog.Builder(this).setTitle("Geen Hermesh-uitnodiging")
                .setMessage("Scan de QR-code die bij Beheer → Toegang per browser is gemaakt.")
                .setPositiveButton("OK",null).show();
            return;
        }
        launchUrl=target;
        pendingInviteOrigin=inviteOrigin(uri);
        gatewayOrigin=null;
        rediscovered=false;
        showSplashAndStart();
    }

    private void startWeb() {
        web = new WebView(this);
        root.addView(web, 0, new FrameLayout.LayoutParams(-1,-1));
        WebSettings settings = web.getSettings();
        settings.setJavaScriptEnabled(true);
        settings.setDomStorageEnabled(true);
        String appAgent = settings.getUserAgentString()+" HermeshDailyNotifications HermeshWoodNotifications";
        try {
            String version=getPackageManager().getPackageInfo(getPackageName(),0).versionName;
            if (version!=null) appAgent+=" HermeshAndroid/"+version;
        } catch (PackageManager.NameNotFoundException ignored) {}
        settings.setUserAgentString(appAgent);
        settings.setAllowFileAccess(false);
        settings.setAllowContentAccess(false);
        settings.setMixedContentMode(WebSettings.MIXED_CONTENT_NEVER_ALLOW);
        settings.setCacheMode(WebSettings.LOAD_DEFAULT);
        settings.setSupportMultipleWindows(false);
        CookieManager.getInstance().setAcceptCookie(true);
        CookieManager.getInstance().setAcceptThirdPartyCookies(web, false);
        WebView.setWebContentsDebuggingEnabled(false);
        web.setWebChromeClient(new WebChromeClient());
        web.setWebViewClient(new WebViewClient() {
            @Override public boolean shouldOverrideUrlLoading(WebView view, WebResourceRequest request) {
                Uri url=request.getUrl();
                if(request.isForMainFrame() && request.hasGesture()
                        && "hermesh://download-app".equals(url.toString())
                        && view.getUrl()!=null && allowed(Uri.parse(view.getUrl()))) {
                    downloadAppUpdate();
                    return true;
                }
                if(request.isForMainFrame() && request.hasGesture()
                        && "hermesh://choose-background".equals(url.toString())
                        && view.getUrl()!=null && allowed(Uri.parse(view.getUrl()))) {
                    chooseBackgroundImage();
                    return true;
                }
                if(request.isForMainFrame() && request.hasGesture()
                        && "hermesh://scan-invite".equals(url.toString())
                        && view.getUrl()!=null && allowed(Uri.parse(view.getUrl()))) {
                    scanInvite();
                    return true;
                }
                if (request.isForMainFrame() && request.hasGesture()
                        && "hermesh://daily-notifications".equals(url.toString())
                        && view.getUrl()!=null && allowed(Uri.parse(view.getUrl()))) {
                    showDailyNotificationSettings();
                    return true;
                }
                if (request.isForMainFrame() && request.hasGesture()
                        && "hermesh://wood-notifications".equals(url.toString())
                        && view.getUrl()!=null && allowed(Uri.parse(view.getUrl()))) {
                    showWoodNotificationSettings();
                    return true;
                }
                return !allowed(request.getUrl());
            }
            @SuppressWarnings("deprecation")
            @Override public boolean shouldOverrideUrlLoading(WebView view, String url) {
                return !allowed(Uri.parse(url));
            }
            @Override public WebResourceResponse shouldInterceptRequest(WebView view, WebResourceRequest request) {
                if (allowed(request.getUrl()) || APP_UPDATE_URL.equals(request.getUrl().toString())) return null;
                return new WebResourceResponse("text/plain", "UTF-8", 403, "Forbidden",
                    Collections.emptyMap(), new ByteArrayInputStream(new byte[0]));
            }
            @Override public void onPageFinished(WebView view, String url) {
                Uri uri=Uri.parse(url);
                if(allowed(uri) && "/".equals(uri.getPath())) launchUrl=null;
                if (allowed(uri)) hideSplash();
                if (allowed(uri)) view.postDelayed(() -> FavoriteWidgetPrefs.capture(MainActivity.this, view), 1200);
                if (allowed(uri))
                    getPreferences(MODE_PRIVATE).edit().putBoolean("onboardingComplete",true).apply();
                if (allowed(uri) && "/".equals(uri.getPath()) && DailyReportJob.anyEnabled(MainActivity.this)) {
                    DailyReportJob.refresh(MainActivity.this);
                    DailyReportJob.checkSoon(MainActivity.this);
                }
            }
            @Override public void onReceivedError(WebView view, WebResourceRequest request, WebResourceError failure) {
                if (request.isForMainFrame()) rediscoverOrShowError();
            }
            @Override public void onReceivedSslError(WebView view, SslErrorHandler handler, SslError failure) {
                if (GatewayLocator.pinnedSslMismatch(MainActivity.this, failure, gatewayOrigin)) {
                    handler.proceed();
                    return;
                }
                handler.cancel();
                if (allowed(Uri.parse(failure.getUrl()))) {
                    showError("Het certificaat van de gateway kon niet worden gecontroleerd. Controleer het adres en de datum van je telefoon.");
                }
            }
        });
        error = new LinearLayout(this);
        error.setOrientation(LinearLayout.VERTICAL);
        error.setGravity(Gravity.CENTER);
        error.setPadding(dp(24),dp(24),dp(24),dp(24));
        error.setBackgroundColor(Color.rgb(23,38,51));
        TextView title = new TextView(this);
        title.setText("Hermesh");
        title.setTextSize(28);
        title.setTextColor(Color.WHITE);
        error.addView(title);
        errorText = new TextView(this);
        errorText.setTextSize(16);
        errorText.setTextColor(Color.WHITE);
        errorText.setGravity(Gravity.CENTER);
        errorText.setPadding(0,dp(16),0,dp(16));
        error.addView(errorText);
        error.addView(onboardingButton("Opnieuw verbinden",true,v -> { rediscovered=false; gatewayOrigin=null; connect(); }));
        error.addView(onboardingButton("Uitnodiging scannen",false,v -> scanInvite()));
        error.addView(onboardingButton("Verder naar de gateway",false,v -> {
            launchUrl=null;
            connect();
        }));
        error.addView(onboardingButton("Nieuwe gateway instellen",false,v -> startWifiSetup()));
        manualAddress = new EditText(this);
        manualAddress.setSingleLine(true);
        manualAddress.setTextColor(Color.WHITE);
        manualAddress.setHintTextColor(Color.rgb(173,190,204));
        manualAddress.setHint("Gatewayadres of Tailscale-IP");
        manualAddress.setInputType(android.text.InputType.TYPE_CLASS_TEXT | android.text.InputType.TYPE_TEXT_VARIATION_URI);
        error.addView(manualAddress, new LinearLayout.LayoutParams(-1,-2));
        error.addView(onboardingButton("Adres gebruiken",false,v -> useManualAddress()));
        error.setVisibility(View.GONE);
        root.addView(error, new FrameLayout.LayoutParams(-1,-1));
        connect();
        // Ook bij een trage verbinding blijft de pagina of foutmelding bereikbaar.
        root.postDelayed(new Runnable() {
            @Override public void run() { hideSplash(); }
        }, 8000);
    }

    private void hideSplash() {
        if (splashAnimation != null) { splashAnimation.stop(); splashAnimation = null; }
        if (splash != null) { root.removeView(splash); splash = null; }
        getWindow().setStatusBarColor(APP_CHROME_COLOR);
        getWindow().setNavigationBarColor(APP_CHROME_COLOR);
        root.setBackgroundColor(APP_CHROME_COLOR);
    }

    private boolean allowed(Uri uri) {
        return "https".equalsIgnoreCase(uri.getScheme())
            && gatewayOrigin != null && gatewayOrigin.equals("https://" + uri.getHost())
            && (uri.getPort() == -1 || uri.getPort() == 443)
            && uri.getUserInfo() == null;
    }
    private int dp(int value) { return Math.round(value * getResources().getDisplayMetrics().density); }
    private void connect() {
        error.setVisibility(View.GONE);
        if (gatewayOrigin == null) {
            if(pendingInviteOrigin!=null) { verifyInviteOrigin(); return; }
            discoverGateway();
            return;
        }
        web.loadUrl(gatewayOrigin + (launchUrl != null ? launchUrl : "/"));
    }
    private void verifyInviteOrigin() {
        if(verifyingInviteOrigin) return;
        final String origin=pendingInviteOrigin;
        pendingInviteOrigin=null;
        if(origin.equals(GatewayLocator.saved(this))) {
            gatewayOrigin=origin;
            connect();
            return;
        }
        verifyingInviteOrigin=true;
        new Thread(() -> {
            boolean verified=false;
            javax.net.ssl.HttpsURLConnection connection=null;
            try {
                connection=GatewayLocator.openPinned(this,origin,"/");
                connection.setConnectTimeout(2500);
                connection.setReadTimeout(2500);
                connection.setInstanceFollowRedirects(false);
                int status=connection.getResponseCode();
                verified=status>=200 && status<500;
            } catch(Exception ignored) {}
            finally { if(connection!=null) connection.disconnect(); }
            final boolean ok=verified;
            runOnUiThread(() -> {
                verifyingInviteOrigin=false;
                if(isFinishing() || isDestroyed()) return;
                if(ok) {
                    GatewayLocator.remember(this,origin);
                    gatewayOrigin=origin;
                    connect();
                } else discoverGateway();
            });
        },"Hermesh-invite-gateway").start();
    }
    private void discoverGateway() {
        if (discovering) return;
        discovering=true;
        GatewayLocator.discover(this, 8000, new GatewayLocator.Result() {
            @Override public void found(String origin) {
                discovering=false;
                if (isFinishing() || isDestroyed()) return;
                gatewayOrigin=origin;
                connect();
            }
            @Override public void failed() {
                discovering=false;
                if (!isFinishing() && !isDestroyed())
                    showError("Geen Hermesh-gateway gevonden. Controleer of je telefoon op hetzelfde wifi-netwerk zit.");
            }
        });
    }
    private void rediscoverOrShowError() {
        if (discovering) return;
        if (!rediscovered) {
            rediscovered=true;
            gatewayOrigin=null;
            discoverGateway();
        } else showError("De gateway is niet bereikbaar. Controleer je wifi en probeer opnieuw.");
    }
    private void useManualAddress() {
        String entered = manualAddress.getText().toString().trim();
        String origin = entered.startsWith("https://") ? entered : "https://" + entered;
        if (origin.endsWith("/")) origin = origin.substring(0, origin.length()-1);
        if (!GatewayLocator.safeOrigin(origin)) {
            errorText.setText("Vul een geldig gatewayadres in.");
            return;
        }
        final String checkedOrigin = origin;
        errorText.setText("Gateway controleren…");
        new Thread(() -> {
            boolean verified = false;
            javax.net.ssl.HttpsURLConnection connection = null;
            try {
                connection = GatewayLocator.openPinned(this, checkedOrigin, "/");
                connection.setConnectTimeout(2500);
                connection.setReadTimeout(2500);
                verified = connection.getResponseCode() >= 200;
            } catch (Exception ignored) {}
            finally { if (connection != null) connection.disconnect(); }
            final boolean ok = verified;
            runOnUiThread(() -> {
                if (isFinishing() || isDestroyed()) return;
                if (!ok) { errorText.setText("Geen Hermesh-gateway met geldig certificaat op dit adres gevonden."); return; }
                GatewayLocator.remember(this, checkedOrigin);
                gatewayOrigin = checkedOrigin;
                rediscovered = false;
                connect();
            });
        }, "Hermesh-manual-gateway").start();
    }
    private String resolveLaunchUrl(Intent intent) {
        Uri uri=intent==null?null:intent.getData();
        if(uri==null)return null;
        if ("hermesh://daily-report".equals(uri.toString())) return "/#system";
        if("hermesh".equalsIgnoreCase(uri.getScheme()) && "invite".equalsIgnoreCase(uri.getHost())) {
            String code=uri.getQueryParameter("code");
            if(code!=null && code.matches("[0-9a-fA-F]{24}")) return "/join#invite="+code.toLowerCase(java.util.Locale.ROOT);
            return null;
        }
        String host=uri.getHost();
        String saved=GatewayLocator.saved(this);
        if("https".equalsIgnoreCase(uri.getScheme()) && "/join".equals(uri.getPath())) {
            String fragment=uri.getFragment();
            String code=fragment==null?null:Uri.parse("hermesh://invite?"+fragment).getQueryParameter("invite");
            if(code!=null && code.matches("[0-9a-fA-F]{24}") && inviteOrigin(uri)!=null)
                return "/join#invite="+code.toLowerCase(java.util.Locale.ROOT);
            if("smithome.local".equals(host) || (saved!=null && saved.equals("https://"+host)))
                return "/join" + (uri.getEncodedFragment()==null?"":"#"+uri.getEncodedFragment());
        }
        return null;
    }
    private String inviteOrigin(Uri uri) {
        if(uri==null) return null;
        String origin=null;
        if("hermesh".equalsIgnoreCase(uri.getScheme()) && "invite".equalsIgnoreCase(uri.getHost()))
            origin=uri.getQueryParameter("gateway");
        else if("https".equalsIgnoreCase(uri.getScheme()) && "/join".equals(uri.getPath())
            && uri.getAuthority()!=null)
            origin="https://"+uri.getAuthority();
        return GatewayLocator.safeOrigin(origin)?origin:null;
    }
    private boolean isScanInviteIntent(Intent intent) {
        return intent!=null && intent.getData()!=null &&
            "hermesh://scan-invite".equalsIgnoreCase(intent.getData().toString());
    }
    private void showDailyNotificationSettings() {
        boolean enabled=DailyReportJob.enabled(this);
        new AlertDialog.Builder(this)
            .setTitle("Melding voor het 24-uursrapport")
            .setMessage("Hermesh controleert op nieuwe rapporten via je wifi of Tailscale. Android kan de achtergrondcontrole uitstellen.")
            .setPositiveButton("Inschakelen", (dialog,which)->{
                if (Build.VERSION.SDK_INT>=33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED) {
                    requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},REPORT_PERMISSION_REQUEST);
                } else enableDailyNotifications();
            })
            .setNegativeButton(enabled?"Uitschakelen":"Annuleren", (dialog,which)->{
                if (enabled) DailyReportJob.configure(this,false);
            })
            .setNeutralButton("Android-instellingen", (dialog,which)->startActivity(
                new Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS).putExtra(Settings.EXTRA_APP_PACKAGE,getPackageName())))
            .show();
    }
    private void enableDailyNotifications() {
        DailyReportJob.configure(this,true);
        DailyReportJob.checkSoon(this);
    }
    private void showWoodNotificationSettings() {
        boolean enabled=DailyReportJob.woodEnabled(this);
        new AlertDialog.Builder(this)
            .setTitle("Houtkachelmeldingen")
            .setMessage((enabled?"Meldingen staan op dit toestel aan. ":"Meldingen staan op dit toestel uit. ")+
                "De app controleert ongeveer elke 15 minuten via wifi of Tailscale of een thermostaat automatisch is omgeschakeld. Android kan de controle uitstellen.")
            .setPositiveButton("Inschakelen",(dialog,which)->{
                if(Build.VERSION.SDK_INT>=33 && checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED)
                    requestPermissions(new String[]{Manifest.permission.POST_NOTIFICATIONS},WOOD_PERMISSION_REQUEST);
                else enableWoodNotifications();
            })
            .setNegativeButton(enabled?"Uitschakelen":"Annuleren",(dialog,which)->{
                if(enabled) DailyReportJob.configureWood(this,false);
            })
            .setNeutralButton("Android-instellingen",(dialog,which)->startActivity(
                new Intent(Settings.ACTION_APP_NOTIFICATION_SETTINGS).putExtra(Settings.EXTRA_APP_PACKAGE,getPackageName())))
            .show();
    }
    private void enableWoodNotifications() {
        DailyReportJob.configureWood(this,true);
        DailyReportJob.checkSoon(this);
    }
    @Override public void onRequestPermissionsResult(int code,String[] permissions,int[] results) {
        super.onRequestPermissionsResult(code,permissions,results);
        if(code==SCAN_CAMERA_PERMISSION_REQUEST) {
            if(results.length>0 && results[0]==PackageManager.PERMISSION_GRANTED) launchInviteScanner();
            else {
                scanStarting=false;
                new AlertDialog.Builder(this).setTitle("Cameratoegang nodig")
                    .setMessage("Geef Hermesh toegang tot de camera om een uitnodiging te scannen.")
                    .setPositiveButton("OK",null).show();
            }
            return;
        }
        if (code==REPORT_PERMISSION_REQUEST && results.length>0 && results[0]==PackageManager.PERMISSION_GRANTED) enableDailyNotifications();
        if (code==WOOD_PERMISSION_REQUEST && results.length>0 && results[0]==PackageManager.PERMISSION_GRANTED) enableWoodNotifications();
    }
    @Override protected void onNewIntent(Intent intent) {
        super.onNewIntent(intent);
        setIntent(intent);
        if(isScanInviteIntent(intent)) { scanInvite(); return; }
        String target=resolveLaunchUrl(intent);
        if(target!=null) {
            if(target.startsWith("/join#invite=")) useScannedInvite(intent.getData().toString());
            else { launchUrl=target; if(web!=null) connect(); }
        }
    }
    private void showError(String message) {
        hideSplash();
        errorText.setText(message);
        error.setVisibility(View.VISIBLE);
    }
    @SuppressWarnings("deprecation")
    @Override public void onBackPressed() {
        if (web == null) { super.onBackPressed(); return; }
        if (error.getVisibility() == View.VISIBLE) { super.onBackPressed(); return; }
        if (web.canGoBack()) web.goBack(); else super.onBackPressed();
    }
    @Override protected void onPause() {
        if(web!=null && !scanStarting) {
            FavoriteWidgetPrefs.capture(this,web);
            new Thread(new Runnable() {
                @Override public void run() { CookieManager.getInstance().flush(); }
            }, "Hermesh-cookie-save").start();
        }
        super.onPause();
    }
    @Override protected void onDestroy() {
        if (web != null) {
            if (web.getParent() instanceof FrameLayout) ((FrameLayout)web.getParent()).removeView(web);
            web.destroy();
        }
        super.onDestroy();
    }
}
