package com.ducvd89.bloodborne;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.hardware.display.DisplayManager;
import android.hardware.usb.UsbDevice;
import android.hardware.usb.UsbManager;
import android.media.AudioManager;
import android.net.ConnectivityManager;
import android.net.NetworkCapabilities;
import android.net.TrafficStats;
import android.os.Build;
import android.os.Bundle;
import android.os.PowerManager;
import android.provider.Settings;
import android.view.Display;

import java.io.File;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;
import java.util.TreeSet;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.TimeUnit;

/** What the phone does besides the game, for the power log: a game that takes 6 W on a phone that gives 9 has company. The
 *  processor time of the whole phone, the data it sends and receives, the screen's brightness, what hangs on the USB port, a
 *  screen recording, other displays, and where Android 15 and newer tell it, the energy each part took. Everything here is
 *  open to any app; what a phone does not tell is left out. */
final class PhoneUse {
    private final Activity activity;
    private final byte[] buffer=new byte[256];
    private final List<List<File>> idle=new ArrayList<>(); // per core: the time spent in each idle state, in microseconds
    private long[] idleBefore;
    private long down, up, ownDown, ownUp, at;
    private Object monitors; // Monitors, on Android 15 and newer
    private volatile int recorded=-1; // -1: not known, 0: no, 1: the game is in a screen recording
    private volatile Object recording; // the callback that says so
    private String lastState="";

    PhoneUse(Activity activity) {
        this.activity=activity;
        for (int core=0;;++core) {
            File dir=new File("/sys/devices/system/cpu/cpu"+core);
            if (!dir.exists()) break;
            List<File> states=new ArrayList<>();
            for (int s=0;;++s) {
                File time=new File(dir,"cpuidle/state"+s+"/time");
                if (PowerLog.number(time,buffer)<0) break;
                states.add(time);
            }
            idle.add(states);
        }
    }

    /** Lines for the start of the log. */
    List<String> start() {
        List<String> lines=new ArrayList<>();
        try { start(lines); } catch (RuntimeException | LinkageError e) { lines.add("Phone: "+e); }
        return lines;
    }
    private void start(List<String> lines) {
        PowerManager pm=(PowerManager)activity.getSystemService(Context.POWER_SERVICE);
        StringBuilder s=new StringBuilder("Phone: ").append(state());
        try { if (pm!=null) s.append(pm.isPowerSaveMode() ? "; power saving on" : "; power saving off"); } catch (RuntimeException ignored) {}
        try {
            Object thresholds=PowerManager.class.getMethod("getThermalHeadroomThresholds").invoke(pm); // Android 16
            s.append("; headroom of each thermal status ").append(thresholds);
        } catch (Throwable ignored) {}
        s.append(knowsIdle() ? "; the whole processor's load can be read" : "; the whole processor's load is closed to apps");
        lines.add(s.toString());
        String extras=batteryExtras();
        if (extras!=null) lines.add("Phone: battery report: "+extras);
        if (Build.VERSION.SDK_INT>=35) {
            watchRecording();
            try {
                Monitors m=new Monitors(activity);
                if (m.names()>0) monitors=m;
                lines.add("Phone: energy meters: "+m.list());
            } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
            catch (RuntimeException | LinkageError e) { lines.add("Phone: energy meters: none ("+e+")"); }
        }
    }
    /** The log ends. */
    void stop() {
        final Object callback=recording;
        recording=null;
        if (callback!=null && Build.VERSION.SDK_INT>=35) activity.runOnUiThread(() -> {
            try { Recording.stop(activity,callback); } catch (RuntimeException | LinkageError ignored) {}
        });
    }

    private boolean knowsIdle() {
        for (List<File> states:idle) if (states.isEmpty()) return false;
        return !idle.isEmpty();
    }
    private long[] idleTimes() {
        long[] out=new long[idle.size()];
        for (int i=0;i<out.length;++i) for (File f:idle.get(i)) out[i]+=Math.max(0,PowerLog.number(f,buffer));
        return out;
    }

    /** A window begins. */
    void begin() {
        try { look(); } catch (RuntimeException | LinkageError e) { at=0; }
    }
    private void look() {
        at=System.nanoTime();
        idleBefore=knowsIdle() ? idleTimes() : null;
        down=TrafficStats.getTotalRxBytes(); up=TrafficStats.getTotalTxBytes();
        int uid=android.os.Process.myUid();
        ownDown=TrafficStats.getUidRxBytes(uid); ownUp=TrafficStats.getUidTxBytes(uid);
        if (monitors!=null && Build.VERSION.SDK_INT>=35) ((Monitors)monitors).begin();
    }

    /** What the window that ends now adds to the power line; `game`: the CPU time of the game and this app in cores. */
    String end(double game) {
        if (at==0) return "";
        try { return used(game); } catch (RuntimeException | LinkageError e) { return "; phone: "+e; }
    }
    private String used(double game) {
        StringBuilder s=new StringBuilder();
        double seconds=(System.nanoTime()-at)/1e9;
        if (seconds<=0) return "";
        if (idleBefore!=null) {
            long[] now=idleTimes(); double busy=busy(idleBefore,now,seconds);
            s.append(String.format(Locale.ROOT,"; the whole phone's CPU %.0f%% of a core, %.0f of it not the game's",busy*100,Math.max(0,busy-game)*100));
        }
        long d=TrafficStats.getTotalRxBytes()-down, u=TrafficStats.getTotalTxBytes()-up;
        int uid=android.os.Process.myUid();
        long od=TrafficStats.getUidRxBytes(uid)-ownDown, ou=TrafficStats.getUidTxBytes(uid)-ownUp;
        if (d>=0 && u>=0) s.append(String.format(Locale.ROOT,"; network %.1f MB down, %.1f up (the game's %.1f and %.1f)",d/1e6,u/1e6,Math.max(0,od)/1e6,Math.max(0,ou)/1e6));
        String state=state();
        if (!state.equals(lastState)) { s.append("; ").append(state); lastState=state; }
        if (monitors!=null && Build.VERSION.SDK_INT>=35) {
            String used=((Monitors)monitors).end(seconds);
            if (used!=null) s.append("; energy meters: ").append(used);
        }
        return s.toString();
    }

    /** Cores' worth of work between two looks at the idle times (microseconds). A core whose time stood still slept through
     *  it all, or is switched off: it is counted when it wakes up. */
    static double busy(long[] before,long[] now,double seconds) {
        double busy=0;
        for (int i=0;i<now.length;++i) if (now[i]!=before[i]) busy+=Math.min(1,Math.max(0,1-(now[i]-before[i])/1e6/seconds));
        return busy;
    }

    /** Brightness, sound, network, USB, displays, recording: said again only when something changed. */
    private String state() {
        StringBuilder s=new StringBuilder();
        try {
            android.content.ContentResolver r=activity.getContentResolver();
            s.append("brightness ").append(Settings.System.getInt(r,Settings.System.SCREEN_BRIGHTNESS,-1))
             .append(Settings.System.getInt(r,Settings.System.SCREEN_BRIGHTNESS_MODE,0)==1 ? " of 255 (automatic)" : " of 255");
        } catch (RuntimeException e) { s.append("brightness unknown"); }
        try {
            AudioManager am=(AudioManager)activity.getSystemService(Context.AUDIO_SERVICE);
            if (am!=null) s.append(", volume ").append(am.getStreamVolume(AudioManager.STREAM_MUSIC)).append(" of ").append(am.getStreamMaxVolume(AudioManager.STREAM_MUSIC));
        } catch (RuntimeException ignored) {}
        try {
            ConnectivityManager cm=(ConnectivityManager)activity.getSystemService(Context.CONNECTIVITY_SERVICE);
            NetworkCapabilities c=cm==null ? null : cm.getNetworkCapabilities(cm.getActiveNetwork());
            s.append(", ").append(c==null ? "no network" : c.hasTransport(NetworkCapabilities.TRANSPORT_WIFI) ? "Wi-Fi"
                : c.hasTransport(NetworkCapabilities.TRANSPORT_CELLULAR) ? "mobile data" : "another network");
            if (c!=null && c.hasTransport(NetworkCapabilities.TRANSPORT_VPN)) s.append(" through a VPN");
        } catch (RuntimeException ignored) {}
        try {
            UsbManager usb=(UsbManager)activity.getSystemService(Context.USB_SERVICE);
            HashMap<String,UsbDevice> devices=usb==null ? null : usb.getDeviceList();
            TreeSet<String> names=new TreeSet<>();
            if (devices!=null) for (UsbDevice d:devices.values()) names.add(d.getProductName()!=null ? d.getProductName()
                : String.format(Locale.ROOT,"%04x:%04x",d.getVendorId(),d.getProductId()));
            s.append(names.isEmpty() ? ", nothing on USB" : ", on USB: "+names);
        } catch (RuntimeException ignored) {}
        try {
            DisplayManager dm=(DisplayManager)activity.getSystemService(Context.DISPLAY_SERVICE);
            Display[] all=dm==null ? new Display[0] : dm.getDisplays();
            if (all.length>1) { s.append(", displays:"); for (Display d:all) s.append(' ').append(d.getName()).append(';'); s.setLength(s.length()-1); }
        } catch (RuntimeException ignored) {}
        if (recorded==1) s.append(", THE SCREEN IS BEING RECORDED");
        return s.toString();
    }

    private String batteryExtras() {
        try {
            Intent battery=activity.registerReceiver(null,new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
            Bundle extras=battery==null ? null : battery.getExtras();
            if (extras==null) return null;
            StringBuilder s=new StringBuilder();
            for (String key:new TreeSet<>(extras.keySet())) {
                Object value=extras.get(key);
                if (key.contains("icon") || !(value instanceof Number || value instanceof Boolean)) continue; // numbers only: no serial numbers
                s.append(s.length()==0 ? "" : ", ").append(key).append(' ').append(value);
                if (s.length()>1500) break;
            }
            return s.toString();
        } catch (RuntimeException e) { return null; }
    }

    private void watchRecording() {
        activity.runOnUiThread(() -> {
            try { recording=Recording.start(activity,this); } catch (RuntimeException | LinkageError ignored) {} // a phone without it
        });
    }
    /** Android 15's word on whether the game's window is in a screen recording. */
    @android.annotation.TargetApi(35)
    private static final class Recording {
        static Object start(Activity activity,PhoneUse phone) {
            java.util.function.Consumer<Integer> callback=state -> phone.recorded=
                state==android.view.WindowManager.SCREEN_RECORDING_STATE_VISIBLE ? 1 : 0;
            callback.accept(activity.getWindowManager().addScreenRecordingCallback(activity.getMainExecutor(),callback));
            return callback;
        }
        @SuppressWarnings("unchecked") static void stop(Activity activity,Object callback) {
            activity.getWindowManager().removeScreenRecordingCallback((java.util.function.Consumer<Integer>)callback);
        }
    }

    /** Android 15's energy meters: rails measured on the board, or what the maker's model says a part took. */
    @android.annotation.TargetApi(35)
    private static final class Monitors {
        private final android.os.health.SystemHealthManager health;
        private List<android.os.PowerMonitor> all=new ArrayList<>();
        private long[] before;
        Monitors(Context context) throws InterruptedException {
            health=(android.os.health.SystemHealthManager)context.getSystemService(Context.SYSTEM_HEALTH_SERVICE);
            CountDownLatch done=new CountDownLatch(1);
            health.getSupportedPowerMonitors(Runnable::run,list -> { all=new ArrayList<>(list); done.countDown(); });
            done.await(3,TimeUnit.SECONDS);
        }
        int names() { return all.size(); }
        String list() {
            StringBuilder s=new StringBuilder();
            for (android.os.PowerMonitor m:all) s.append(s.length()==0 ? "" : ", ").append(m.getName())
                .append(m.getType()==android.os.PowerMonitor.POWER_MONITOR_TYPE_CONSUMER ? "" : " (rail)");
            return s.length()==0 ? "none" : s.toString();
        }
        /** Microjoules since the phone started, -1 where one does not say. */
        private long[] read() {
            final long[][] out={null};
            CountDownLatch done=new CountDownLatch(1);
            try {
                health.getPowerMonitorReadings(all,Runnable::run,new android.os.OutcomeReceiver<android.os.PowerMonitorReadings,RuntimeException>() {
                    @Override public void onResult(android.os.PowerMonitorReadings r) {
                        long[] v=new long[all.size()];
                        for (int i=0;i<v.length;++i) v[i]=r.getConsumedEnergy(all.get(i));
                        out[0]=v; done.countDown();
                    }
                    @Override public void onError(RuntimeException e) { done.countDown(); }
                });
                done.await(3,TimeUnit.SECONDS);
            } catch (InterruptedException e) { Thread.currentThread().interrupt(); }
            catch (RuntimeException ignored) {}
            return out[0];
        }
        void begin() { before=read(); }
        String end(double seconds) {
            long[] now=read();
            if (now==null || before==null) return null;
            List<Map.Entry<String,Double>> watts=new ArrayList<>();
            for (int i=0;i<now.length;++i) if (now[i]>=0 && before[i]>=0) {
                double w=(now[i]-before[i])/1e6/seconds;
                if (w>=0.02) watts.add(new java.util.AbstractMap.SimpleEntry<>(all.get(i).getName(),w));
            }
            watts.sort((a,b) -> Double.compare(b.getValue(),a.getValue()));
            StringBuilder s=new StringBuilder();
            for (int i=0;i<watts.size() && i<16;++i) s.append(i==0 ? "" : ", ").append(watts.get(i).getKey())
                .append(String.format(Locale.ROOT," %.2f W",watts.get(i).getValue()));
            return s.length()==0 ? "nothing" : s.toString();
        }
    }
}
