#!/usr/bin/env python3
"""ปรับโปรเจกต์ native ที่ `npx cap add android` / `npx cap add ios` สร้างให้ :
   - บังคับแนวนอน  - อนุญาต ws:// (ข้อความไม่เข้ารหัสไปหาเกจ)  - ขอสิทธิ์ GPS / เครือข่ายในวง LAN / บลูทูธ (BLE)
รัน:  python3 patch_native.py   (รันซ้ำได้ ไม่ทำซ้ำของเดิม)"""
import os, re, sys
here = os.path.dirname(os.path.abspath(__file__))

def patch_android():
    p = os.path.join(here, "android", "app", "src", "main", "AndroidManifest.xml")
    if not os.path.exists(p): print("ข้าม Android (ยังไม่มีโฟลเดอร์ android)"); return
    s = open(p, encoding="utf-8").read(); o = s
    for perm in ("ACCESS_FINE_LOCATION", "ACCESS_COARSE_LOCATION", "ACCESS_NETWORK_STATE", "CHANGE_NETWORK_STATE", "ACCESS_WIFI_STATE", "WAKE_LOCK"):
        tag = '<uses-permission android:name="android.permission.%s" />' % perm
        if tag not in s: s = s.replace("</manifest>", "    %s\n</manifest>" % tag)
    for tag in ('<uses-permission android:name="android.permission.BLUETOOTH" android:maxSdkVersion="30" />',
                '<uses-permission android:name="android.permission.BLUETOOTH_ADMIN" android:maxSdkVersion="30" />',
                '<uses-permission android:name="android.permission.BLUETOOTH_SCAN" />',
                '<uses-permission android:name="android.permission.BLUETOOTH_CONNECT" />',
                '<uses-feature android:name="android.hardware.bluetooth_le" android:required="false" />'):
        key = re.search(r'android:name="([^"]+)"', tag).group(1)
        if key not in s: s = s.replace("</manifest>", "    %s\n</manifest>" % tag)
    if "android:usesCleartextTraffic" not in s: s = s.replace("<application", '<application android:usesCleartextTraffic="true"', 1)
    if "android:screenOrientation" not in s: s = s.replace("<activity", '<activity android:screenOrientation="sensorLandscape"', 1)
    if s != o: open(p, "w", encoding="utf-8").write(s)
    print("Android: ok")


MAIN_JAVA = """package %PKG%;

import android.os.Bundle;
import com.getcapacitor.BridgeActivity;
import java.io.File;
import java.io.FileWriter;
import java.io.PrintWriter;
import java.io.StringWriter;
import java.util.Scanner;
import org.json.JSONObject;

/* NUI: จดสาเหตุที่แอปหยุดทำงาน (Java stack trace) ลงไฟล์ แล้วส่งให้หน้าเว็บแสดงตอนเปิดแอปครั้งถัดไป */
public class MainActivity extends BridgeActivity {
  @Override
  public void onCreate(Bundle savedInstanceState) {
    super.onCreate(savedInstanceState);
    nuiCutout();   /* NUI_CUTOUT2 */
    final File f = new File(getFilesDir(), "nui_crash.txt");
    final Thread.UncaughtExceptionHandler prev = Thread.getDefaultUncaughtExceptionHandler();
    Thread.setDefaultUncaughtExceptionHandler(new Thread.UncaughtExceptionHandler() {
      @Override public void uncaughtException(Thread t, Throwable e) {
        try {
          StringWriter sw = new StringWriter();
          e.printStackTrace(new PrintWriter(sw));
          FileWriter w = new FileWriter(f, false);
          w.write("thread=" + t.getName() + "\\n" + sw.toString());
          w.close();
        } catch (Throwable x) { }
        if (prev != null) prev.uncaughtException(t, e);
      }
    });
    if (f.exists()) {
      String txt = "";
      try { Scanner sc = new Scanner(f, "UTF-8"); sc.useDelimiter("\\\\A"); txt = sc.hasNext() ? sc.next() : ""; sc.close(); } catch (Throwable x) { }
      f.delete();
      final String js = "try{localStorage.setItem('nui_native_crash'," + JSONObject.quote(txt) + ");if(window.nuiShowCrash)window.nuiShowCrash();}catch(e){}";
      final android.os.Handler h = new android.os.Handler(android.os.Looper.getMainLooper());
      for (int i = 1; i <= 3; i++) {
        h.postDelayed(new Runnable() { @Override public void run() {
          try { getBridge().getWebView().evaluateJavascript(js, null); } catch (Throwable x) { }
        } }, 1500L * i);
      }
    }
  }
  /* NUI: ให้แอปเต็มจอรวมพื้นที่ข้างรอยบากกล้อง (ไม่เหลือแถบเทาด้านซ้าย) แล้วส่งขนาดรอยบากให้หน้าเว็บเว้นขอบเอง */
  private void nuiCutout() {
    try {
      getWindow().getDecorView().setBackgroundColor(0xFF000000);
      getWindow().setBackgroundDrawable(new android.graphics.drawable.ColorDrawable(0xFF000000));
      if (android.os.Build.VERSION.SDK_INT >= 28) {
        android.view.WindowManager.LayoutParams lp = getWindow().getAttributes();
        lp.layoutInDisplayCutoutMode = android.os.Build.VERSION.SDK_INT >= 30
          ? android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_ALWAYS
          : android.view.WindowManager.LayoutParams.LAYOUT_IN_DISPLAY_CUTOUT_MODE_SHORT_EDGES;
        getWindow().setAttributes(lp);
      }
    } catch (Throwable x) { }
    final android.view.View dv = getWindow().getDecorView();
    final android.os.Handler h = new android.os.Handler(android.os.Looper.getMainLooper());
    final Runnable push = new Runnable() { @Override public void run() {
      try {
        getBridge().getWebView().setBackgroundColor(0xFF000000);
        float l = 0, r = 0;
        if (android.os.Build.VERSION.SDK_INT >= 28) {
          android.view.WindowInsets wi = dv.getRootWindowInsets();
          android.view.DisplayCutout dc = wi == null ? null : wi.getDisplayCutout();
          float d = getResources().getDisplayMetrics().density;
          if (dc != null) { l = dc.getSafeInsetLeft() / d; r = dc.getSafeInsetRight() / d; }
        }
        String js = "try{var e=document.documentElement.style;e.setProperty('--nui-sal','" + l + "px');e.setProperty('--nui-sar','" + r + "px');}catch(x){}";
        getBridge().getWebView().evaluateJavascript(js, null);
      } catch (Throwable x) { }
    } };
    dv.addOnLayoutChangeListener(new android.view.View.OnLayoutChangeListener() {
      @Override public void onLayoutChange(android.view.View v, int a, int b, int c, int d, int e, int f, int g, int hh) {
        h.removeCallbacks(push); h.postDelayed(push, 250);
      } });
    for (int i = 1; i <= 4; i++) h.postDelayed(push, 700L * i);
  }
}
"""

GNSS_JAVA = r"""package %PKG%;

import android.content.Context;
import android.location.GnssStatus;
import android.location.LocationManager;
import android.os.Build;
import android.os.Handler;
import android.os.Looper;
import android.webkit.JavascriptInterface;

/* NUI: สถานะดาวเทียม (GnssStatus) ให้หน้าเว็บอ่านผ่าน window.NuiGnss.get() -> JSON {ok,vis,used,cn0,max,s:[[cn0,used],...]} */
public class NuiGnss {
  private final Context ctx;
  private volatile String json = "{\"ok\":0}";
  private Object cb = null;

  public NuiGnss(Context c) { ctx = c; }

  @JavascriptInterface
  public String get() { start(); return json; }

  private synchronized void start() {
    if (cb != null || Build.VERSION.SDK_INT < 24) return;
    try {
      final LocationManager lm = (LocationManager) ctx.getSystemService(Context.LOCATION_SERVICE);
      if (lm == null) return;
      GnssStatus.Callback c = new GnssStatus.Callback() {
        @Override public void onSatelliteStatusChanged(GnssStatus st) {
          try {
            int n = st.getSatelliteCount(), used = 0;
            float sum = 0, max = 0;
            StringBuilder sb = new StringBuilder();
            for (int i = 0; i < n; i++) {
              float cn = st.getCn0DbHz(i);
              boolean u = st.usedInFix(i);
              if (u) { used++; sum += cn; }
              if (cn > max) max = cn;
              if (i > 0) sb.append(',');
              sb.append('[').append(Math.round(cn)).append(',').append(u ? 1 : 0).append(']');
            }
            float avg = used > 0 ? sum / used : 0;
            json = "{\"ok\":1,\"vis\":" + n + ",\"used\":" + used + ",\"cn0\":" + Math.round(avg * 10) / 10f + ",\"max\":" + Math.round(max) + ",\"s\":[" + sb + "]}";
          } catch (Throwable x) { }
        }
        @Override public void onStopped() { json = "{\"ok\":0}"; }
      };
      lm.registerGnssStatusCallback(c, new Handler(Looper.getMainLooper()));
      cb = c;
    } catch (Throwable t) { /* ยังไม่ได้รับสิทธิ์ตำแหน่ง -> ลองใหม่ในรอบถัดไป */ }
  }
}
"""

NET_JAVA = r"""package %PKG%;

import android.content.Context;
import android.net.ConnectivityManager;
import android.net.Network;
import android.net.NetworkCapabilities;
import android.os.Build;
import android.webkit.JavascriptInterface;

/* NUI: ผูกทราฟฟิกของแอปเข้ากับ Wi-Fi ที่ต่ออยู่ (Wi-Fi ของเกจไม่มีอินเทอร์เน็ต Android จึงอาจส่งข้อมูลทางเน็ตมือถือแทน -> ส่งเฟิร์มแวร์ไม่ถึงเกจ)
   เรียกจากหน้าเว็บ: window.NuiNet.bindWifi() ก่อนส่งไฟล์ / window.NuiNet.unbind() หลังส่งเสร็จ */
public class NuiNet {
  private final Context ctx;
  public NuiNet(Context c) { ctx = c; }

  @JavascriptInterface
  public String bindWifi() {
    try {
      if (Build.VERSION.SDK_INT < 23) return "old";
      ConnectivityManager cm = (ConnectivityManager) ctx.getSystemService(Context.CONNECTIVITY_SERVICE);
      if (cm == null) return "nocm";
      for (Network n : cm.getAllNetworks()) {
        NetworkCapabilities nc = cm.getNetworkCapabilities(n);
        if (nc != null && nc.hasTransport(NetworkCapabilities.TRANSPORT_WIFI)) return cm.bindProcessToNetwork(n) ? "ok" : "fail";
      }
      return "nowifi";
    } catch (Throwable t) { return "err"; }
  }

  @JavascriptInterface
  public String unbind() {
    try {
      if (Build.VERSION.SDK_INT < 23) return "old";
      ConnectivityManager cm = (ConnectivityManager) ctx.getSystemService(Context.CONNECTIVITY_SERVICE);
      if (cm != null) cm.bindProcessToNetwork(null);
      return "ok";
    } catch (Throwable t) { return "err"; }
  }
}
"""

def patch_main_activity():
    base = os.path.join(here, "android", "app", "src", "main", "java")
    for root, _, files in os.walk(base):
        if "MainActivity.java" in files:
            p = os.path.join(root, "MainActivity.java")
            s = open(p, encoding="utf-8").read()
            m = re.search(r"^package\s+([\w.]+);", s, re.M)
            if not m: print("MainActivity: ไม่พบ package"); return
            pkg = m.group(1)
            if "nui_crash.txt" not in s:
                s = MAIN_JAVA.replace("%PKG%", pkg); print("MainActivity: ติดตัวจดสาเหตุแอปหยุดทำงานแล้ว")
            if "NUI_CUTOUT2" not in s:
                s = MAIN_JAVA.replace("%PKG%", pkg); print("MainActivity: อัปเดตตัวกันรอยบากจอ/จดสาเหตุแอปหยุดทำงาน")
            if "NuiGnss" not in s:                                    # ต่อสถานะดาวเทียมเข้าหน้าเว็บ
                s = s.replace("super.onCreate(savedInstanceState);", "super.onCreate(savedInstanceState);\n    try { getBridge().getWebView().addJavascriptInterface(new NuiGnss(this), \"NuiGnss\"); } catch (Throwable x) { }", 1)
                print("MainActivity: ต่อสถานะดาวเทียม (NuiGnss) แล้ว")
            if "NuiNet" not in s:                                     # ผูกกับ Wi-Fi เกจตอนอัปเดตเฟิร์มแวร์
                s = s.replace("super.onCreate(savedInstanceState);", "super.onCreate(savedInstanceState);\n    try { getBridge().getWebView().addJavascriptInterface(new NuiNet(this), \"NuiNet\"); } catch (Throwable x) { }", 1)
                print("MainActivity: ต่อตัวผูก Wi-Fi เกจ (NuiNet) แล้ว")
            open(p, "w", encoding="utf-8").write(s)
            open(os.path.join(root, "NuiGnss.java"), "w", encoding="utf-8").write(GNSS_JAVA.replace("%PKG%", pkg))
            open(os.path.join(root, "NuiNet.java"), "w", encoding="utf-8").write(NET_JAVA.replace("%PKG%", pkg))
            return
    print("ข้าม MainActivity (ไม่พบไฟล์)")

def patch_ios():
    p = os.path.join(here, "ios", "App", "App", "Info.plist")
    if not os.path.exists(p): print("ข้าม iOS (ยังไม่มีโฟลเดอร์ ios)"); return
    s = open(p, encoding="utf-8").read(); o = s
    def add(key, xml):
        nonlocal s
        if "<key>%s</key>" % key not in s: s = s.replace("</dict>\n</plist>", "\t<key>%s</key>\n\t%s\n</dict>\n</plist>" % (key, xml))
    add("NSLocationWhenInUseUsageDescription", "<string>ใช้ GPS ของมือถือวัดความเร็วส่งให้เกจ</string>")
    add("NSBluetoothAlwaysUsageDescription", "<string>เชื่อมต่อกับเกจ NUI ผ่านบลูทูธ</string>")
    add("NSLocalNetworkUsageDescription", "<string>เชื่อมต่อกับเกจ NUI ผ่าน Wi-Fi</string>")
    add("NSAppTransportSecurity", "<dict><key>NSAllowsArbitraryLoads</key><true/><key>NSAllowsLocalNetworking</key><true/></dict>")
    add("UIRequiresFullScreen", "<true/>")
    land = "<array><string>UIInterfaceOrientationLandscapeLeft</string><string>UIInterfaceOrientationLandscapeRight</string></array>"
    s = re.sub(r"(<key>UISupportedInterfaceOrientations(?:~ipad)?</key>\s*)<array>.*?</array>", lambda m: m.group(1) + land, s, flags=re.S)
    if s != o: open(p, "w", encoding="utf-8").write(s)
    print("iOS: ok")

patch_android(); patch_main_activity(); patch_ios()
