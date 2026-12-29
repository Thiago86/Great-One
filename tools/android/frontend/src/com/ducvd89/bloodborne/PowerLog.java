package com.ducvd89.bloodborne;

import android.app.Activity;
import android.content.Context;
import android.content.Intent;
import android.content.IntentFilter;
import android.os.BatteryManager;
import android.os.Build;
import android.os.PowerManager;

import java.io.File;
import java.io.FileInputStream;
import java.io.IOException;
import java.nio.charset.StandardCharsets;
import java.util.ArrayList;
import java.util.HashMap;
import java.util.List;
import java.util.Locale;
import java.util.Map;

/** What the phone spends on the game: a line every 30 s in the game's log with the battery's power and temperature, the
 *  thermal status, the frames shown, the game's CPU use (by thread, and the share on the fastest cores) and the app's own,
 *  the CPU clocks, where the phone lets an app read it the GPU's load, the free memory and the display's refresh rate, and
 *  what else is going on (PhoneUse). With it a change can be judged by what it does to the heat.
 *  A few hundred small reads a minute on a thread of its own; nothing while the game is held (in the background).
 *  It also tells the player when the phone's heat control holds the GPU so low that no version of the game can run well. */
final class PowerLog {
    interface Sink { void line(String text); }
    interface Held { boolean held(); }

    private static final long SAMPLE_MS=5000;
    private static final int SAMPLES=6; // a line every 30 s
    private static final int TOP=8;
    private static final String CPU="/sys/devices/system/cpu", KGSL="/sys/class/kgsl/kgsl-3d0/";
    private static final String[] GPU_FILES={KGSL+"gpuclk",KGSL+"clock_mhz",KGSL+"devfreq/cur_freq","/sys/kernel/gpu/gpu_clock",
        KGSL+"max_gpuclk",KGSL+"max_clock_mhz",KGSL+"thermal_pwrlevel",KGSL+"num_pwrlevels",KGSL+"temp",KGSL+"gpu_busy_percentage",KGSL+"gpu_clock_stats"};
    /** The GPU's clocks, and what the phone's heat control holds it to: these change while the phone gets hot. */
    private static final String[] GPU_TABLES={KGSL+"freq_table_mhz",KGSL+"gpu_available_frequencies",KGSL+"devfreq/available_frequencies"};
    private static final String[] GPU_CAPS={KGSL+"thermal_pwrlevel",KGSL+"max_clock_mhz",KGSL+"max_pwrlevel",KGSL+"devfreq/max_freq",KGSL+"temp"};

    /** Below this share of its highest clock the GPU cannot draw 30 frames a second of this game: a Galaxy S25 Ultra on its
     *  charger at 43 C was held at 160 to 389 of 1200 MHz (16 to 29 frames), and off it at 389 it still played (version 21). */
    static final double CUT=0.30;
    private static final long TELL_AGAIN_NS=300_000_000_000L;

    private final Activity activity;
    private final int pid;
    private final Sink sink;
    private final Held held;
    private volatile boolean stopped;
    private Thread thread;

    PowerLog(Activity activity,int pid,Sink sink,Held held) {
        this.activity=activity; this.pid=pid; this.sink=sink; this.held=held;
    }

    void start() {
        if (pid<=0 || thread!=null) return;
        thread=new Thread(() -> {
            PhoneUse phone=null;
            try { phone=new PhoneUse(activity); run(phone); }
            catch (InterruptedException ignored) {}
            catch (RuntimeException e) { android.util.Log.w("Bloodborne","power log: "+e); }
            finally { if (phone!=null) phone.stop(); }
        },"Bloodborne-power");
        thread.setDaemon(true); thread.setPriority(Thread.MIN_PRIORITY);
        thread.start();
    }
    void stop() { stopped=true; Thread t=thread; if (t!=null) t.interrupt(); }

    // ---- /proc and /sys ----
    /** The start of a small file, or null when it cannot be read. */
    private static String read(File file,byte[] buffer) {
        try (FileInputStream in=new FileInputStream(file)) {
            int n=in.read(buffer);
            return n<=0 ? null : new String(buffer,0,n,StandardCharsets.UTF_8);
        } catch (IOException | RuntimeException e) { return null; }
    }
    /** The first whole number in the file, or -1. */
    static long number(File file,byte[] buffer) {
        String text=read(file,buffer);
        return text==null ? -1 : firstNumber(text);
    }
    static long firstNumber(String text) {
        int i=0; while (i<text.length() && !Character.isDigit(text.charAt(i))) ++i;
        int end=i; while (end<text.length() && end-i<18 && Character.isDigit(text.charAt(end))) ++end;
        return end==i ? -1 : Long.parseLong(text.substring(i,end));
    }

    /** The highest clock of a table of them in MHz (or in Hz), or -1. */
    static long topMhz(String table) {
        long top=-1;
        if (table!=null) for (String word:table.trim().split("[^0-9]+")) if (!word.isEmpty() && word.length()<16) top=Math.max(top,Long.parseLong(word));
        return top>=1000000 ? top/1000000 : top;
    }
    /** What the player reads while the heat control holds the GPU below CUT of its highest clock; null when it does not. */
    static String heat(long capMhz,long topMhz,double batteryC,boolean plugged,boolean portuguese) {
        if (capMhz<=0 || topMhz<=0 || capMhz>=topMhz*CUT) return null;
        String at=batteryC>0 ? String.format(Locale.ROOT,"%.0f °C",batteryC) : null;
        return portuguese
            ? "Celular quente"+(at==null ? "" : " ("+at+")")+": o Android segurou o chip gráfico em "+capMhz+" MHz, e ele vai até "+topMhz+". O jogo pode travar até esfriar. "
              +(plugged ? "Tire da tomada e espere uns minutos." : "Dê uma pausa de uns minutos.")
            : "Hot phone"+(at==null ? "" : " ("+at+")")+": Android holds the graphics chip at "+capMhz+" MHz, and it can do "+topMhz+". The game may stutter until it cools down. "
              +(plugged ? "Unplug it and wait a few minutes." : "Give it a break of a few minutes.");
    }
    private void tell(String text) {
        sink.line("Heat notice: "+text);
        activity.runOnUiThread(() -> { if (!activity.isFinishing()) android.widget.Toast.makeText(activity,text,android.widget.Toast.LENGTH_LONG).show(); });
    }
    private Intent battery() {
        try { return activity.registerReceiver(null,new IntentFilter(Intent.ACTION_BATTERY_CHANGED)); } catch (RuntimeException e) { return null; }
    }
    /** heat() with what the phone says now. */
    private String heatNow(long top,Intent battery,byte[] buffer) {
        return heat(number(new File(KGSL+"max_clock_mhz"),buffer),top,battery==null ? 0 : battery.getIntExtra(BatteryManager.EXTRA_TEMPERATURE,0)/10.0,
            battery!=null && battery.getIntExtra(BatteryManager.EXTRA_PLUGGED,0)!=0,"pt".equals(Locale.getDefault().getLanguage()));
    }

    /** A line of /proc/meminfo in MB ("MemAvailable:   1195008 kB"), or -1. */
    static long megabytes(String meminfo,String key) {
        int at=meminfo==null ? -1 : meminfo.indexOf(key+":");
        long kb=at<0 ? -1 : firstNumber(meminfo.substring(at+key.length()));
        return kb<0 ? -1 : kb/1024;
    }
    /** The display's refresh rate now, in Hz, or 0. */
    private int refreshRate() {
        try {
            android.view.Display d=Build.VERSION.SDK_INT>=30 ? activity.getDisplay() : activity.getWindowManager().getDefaultDisplay();
            return d==null ? 0 : Math.round(d.getMode().getRefreshRate());
        } catch (RuntimeException e) { return 0; }
    }

    /** One line of /proc/<pid>/task/<tid>/stat. */
    static final class Stat {
        final String name; final long ticks; final int core;
        Stat(String name,long ticks,int core) { this.name=name; this.ticks=ticks; this.core=core; }
        /** Null for a line that is not one. The name stands in parentheses and may hold spaces and parentheses. */
        static Stat parse(String line) {
            int open=line.indexOf('('), close=line.lastIndexOf(')');
            if (open<0 || close<open) return null;
            String[] f=line.substring(close+1).trim().split(" +");
            if (f.length<37) return null;
            // f[0] is field 3 (the state): utime is field 14, stime 15, the core it last ran on 39.
            try { return new Stat(line.substring(open+1,close),Long.parseLong(f[11])+Long.parseLong(f[12]),Integer.parseInt(f[36].trim())); }
            catch (NumberFormatException e) { return null; }
        }
    }
    /** Threads of one job count together: "GXWorker:3" and "GXWorker:4" are GXWorker. */
    static String group(String name) {
        int end=name.length();
        while (end>1 && (Character.isDigit(name.charAt(end-1)) || name.charAt(end-1)==':' || name.charAt(end-1)=='-')) --end;
        return name.substring(0,end);
    }

    /** CPU time of the game's threads between two looks. */
    static final class Cpu {
        private final Map<Integer,Long> last=new HashMap<>();
        final Map<String,Long> byName=new HashMap<>();
        long total, fast;
        private boolean primed;
        /** The stat lines of every thread by thread id; fastest: whether a core is one of the fastest ones. */
        void add(Map<Integer,Stat> now,boolean[] fastest) {
            for (Map.Entry<Integer,Stat> e:now.entrySet()) {
                Stat s=e.getValue();
                Long before=last.get(e.getKey());
                // A thread that is new since the last look started from zero in between.
                long used=before==null ? (primed ? s.ticks : 0) : Math.max(0,s.ticks-before);
                if (used==0) continue;
                total+=used;
                if (s.core>=0 && s.core<fastest.length && fastest[s.core]) fast+=used;
                String key=group(s.name); Long sum=byName.get(key);
                byName.put(key,(sum==null ? 0 : sum)+used);
            }
            last.clear();
            for (Map.Entry<Integer,Stat> e:now.entrySet()) last.put(e.getKey(),e.getValue().ticks);
            primed=true;
        }
        void clear() { byName.clear(); total=0; fast=0; }
        /** "bb:DrawRec 61, GXWorker 40": % of one core over `seconds`. */
        String top(double seconds,double tickHz,int count) {
            List<Map.Entry<String,Long>> all=new ArrayList<>(byName.entrySet());
            all.sort((a,b) -> Long.compare(b.getValue(),a.getValue()));
            StringBuilder s=new StringBuilder();
            for (int i=0;i<all.size() && i<count;++i) {
                long percent=Math.round(all.get(i).getValue()/tickHz/seconds*100);
                if (percent<1) break;
                if (s.length()>0) s.append(", ");
                s.append(all.get(i).getKey()).append(' ').append(percent);
            }
            return s.length()==0 ? "none" : s.toString();
        }
    }
    private Map<Integer,Stat> threads(byte[] buffer) {
        Map<Integer,Stat> out=new HashMap<>();
        File dir=new File("/proc/"+pid+"/task");
        String[] ids=dir.list();
        if (ids==null) return out;
        for (String id:ids) {
            String line=read(new File(dir,id+"/stat"),buffer);
            Stat s=line==null ? null : Stat.parse(line);
            if (s!=null) try { out.put(Integer.parseInt(id),s); } catch (NumberFormatException ignored) {}
        }
        return out;
    }

    // ---- battery ----
    /** Milliamperes from BATTERY_PROPERTY_CURRENT_NOW: microamperes by the documentation, milliamperes on some phones.
     *  A phone playing a game draws hundreds of milliamperes, so a small number can only be milliamperes. */
    static double milliamps(long raw) { return Math.abs(raw)>=20000 ? raw/1000.0 : raw; }

    private void run(PhoneUse phone) throws InterruptedException {
        byte[] buffer=new byte[1024];
        long hz=100;
        try { hz=android.system.Os.sysconf(android.system.OsConstants._SC_CLK_TCK); } catch (RuntimeException ignored) {}
        if (hz<=0) hz=100;
        // Core classes by their highest clock: the fastest ones, when not all are the same.
        int cores=Math.max(1,Runtime.getRuntime().availableProcessors());
        while (new File(CPU+"/cpu"+cores).exists()) ++cores;
        long[] max=new long[cores]; long fastestClock=0, slowestClock=Long.MAX_VALUE;
        for (int i=0;i<cores;++i) {
            max[i]=number(new File(CPU+"/cpu"+i+"/cpufreq/cpuinfo_max_freq"),buffer);
            if (max[i]>0) { fastestClock=Math.max(fastestClock,max[i]); slowestClock=Math.min(slowestClock,max[i]); }
        }
        boolean[] fastest=new boolean[cores]; StringBuilder classes=new StringBuilder();
        for (int i=0;i<cores;++i) {
            fastest[i]=fastestClock>slowestClock && max[i]==fastestClock;
            if (i==0 || max[i]!=max[i-1])
                classes.append(i==0 ? "" : ", ").append("from core ").append(i).append(": ")
                       .append(max[i]>0 ? String.format(Locale.ROOT,"%.2f GHz",max[i]/1e6) : "unknown");
        }
        List<File> clocks=new ArrayList<>();
        File[] policies=new File(CPU+"/cpufreq").listFiles((d,n) -> n.startsWith("policy"));
        if (policies!=null) { java.util.Arrays.sort(policies); for (File p:policies) clocks.add(new File(p,"scaling_cur_freq")); }
        PowerManager pm=(PowerManager)activity.getSystemService(Context.POWER_SERVICE);
        BatteryManager bm=(BatteryManager)activity.getSystemService(Context.BATTERY_SERVICE);
        String sustained="unknown";
        try { sustained=pm!=null && pm.isSustainedPerformanceModeSupported() ? "yes" : "no"; } catch (RuntimeException ignored) {}
        sink.line("Power log: "+cores+" cores ("+classes+"); sustained performance mode offered: "+sustained);
        // Where this phone shows its GPU's clock: the file differs, and most are closed to apps.
        StringBuilder open=new StringBuilder(); File gpuClockFile=null;
        for (String name:GPU_FILES) {
            long value=number(new File(name),buffer);
            if (value<0) continue;
            open.append(open.length()==0 ? "" : ", ").append(name.substring(name.lastIndexOf('/')+1)).append(' ').append(value);
            if (gpuClockFile==null && name.matches(".*(gpuclk|clock_mhz|cur_freq|gpu_clock)")) gpuClockFile=new File(name);
        }
        sink.line("Power log: GPU files an app can read here: "+(open.length()==0 ? "none" : open));
        long top=-1;
        for (String name:GPU_TABLES) {
            String table=read(new File(name),buffer);
            if (table!=null) { sink.line("Power log: "+name.substring(name.lastIndexOf('/')+1)+": "+table.trim()); top=topMhz(table); break; }
        }

        for (String line:phone.start()) sink.line(line);

        Cpu cpu=new Cpu();
        double watts=0, amps=0, volts=0, seconds=0, gpu=0, gpuClock=0;
        double[] clock=new double[clocks.size()];
        int samples=0, powered=0, gpus=0, gpuClocks=0;
        java.util.TreeSet<Integer> rates=new java.util.TreeSet<>();
        long frames=BbPresent.framesIfLoaded(), at=System.nanoTime(), own=android.os.Process.getElapsedCpuTime();
        cpu.add(threads(buffer),fastest); cpu.clear();
        phone.begin();
        // Said at the start of a game when it holds already, later after two looks in a row, and again after five minutes.
        int cut=0; boolean told=false; long toldAt=0;
        String hot=heatNow(top,battery(),buffer);
        if (hot!=null) { tell(hot); told=true; toldAt=System.nanoTime(); }
        while (!stopped) {
            Thread.sleep(SAMPLE_MS);
            if (held.held()) {
                // Held: this window is dropped, the next starts when the game goes on.
                do Thread.sleep(1000); while (!stopped && held.held());
                cpu.add(threads(buffer),fastest); cpu.clear();
                watts=amps=volts=seconds=gpu=gpuClock=0; samples=powered=gpus=gpuClocks=0; java.util.Arrays.fill(clock,0); rates.clear();
                frames=BbPresent.framesIfLoaded(); at=System.nanoTime(); own=android.os.Process.getElapsedCpuTime();
                phone.begin();
                continue;
            }
            Map<Integer,Stat> now=threads(buffer);
            if (now.isEmpty()) return; // the game ended
            cpu.add(now,fastest);
            for (int i=0;i<clock.length;++i) clock[i]+=Math.max(0,number(clocks.get(i),buffer))/1e6;
            long busy=number(new File(KGSL+"gpu_busy_percentage"),buffer), hertz=gpuClockFile==null ? -1 : number(gpuClockFile,buffer);
            if (busy>=0) { gpu+=busy; ++gpus; }
            if (hertz>0) { gpuClock+=hertz>=1000000 ? hertz/1e6 : hertz; ++gpuClocks; } // Hz, or MHz already
            int rate=refreshRate();
            if (rate>0) rates.add(rate);
            Intent battery=battery();
            hot=heatNow(top,battery,buffer);
            cut=hot==null ? 0 : cut+1;
            if (cut>=2 && (!told || System.nanoTime()-toldAt>=TELL_AGAIN_NS)) { tell(hot); told=true; toldAt=System.nanoTime(); }
            int millivolts=battery==null ? 0 : battery.getIntExtra(BatteryManager.EXTRA_VOLTAGE,0);
            long raw=bm==null ? 0 : bm.getIntProperty(BatteryManager.BATTERY_PROPERTY_CURRENT_NOW);
            if (raw!=0 && raw!=Integer.MIN_VALUE && millivolts>0) {
                double ma=milliamps(raw);
                amps+=ma; volts+=millivolts/1000.0; watts+=Math.abs(ma)/1000.0*millivolts/1000.0; ++powered;
            }
            if (++samples<SAMPLES) continue;

            long end=System.nanoTime(), shown=BbPresent.framesIfLoaded();
            seconds=(end-at)/1e9;
            StringBuilder s=new StringBuilder();
            s.append(String.format(Locale.ROOT,"Power %.0f s: %.1f frames/s shown",seconds,Math.max(0,shown-frames)/seconds));
            boolean plugged=battery!=null && battery.getIntExtra(BatteryManager.EXTRA_PLUGGED,0)!=0;
            if (powered>0) s.append(String.format(Locale.ROOT,"; battery %.1f W (%.0f mA, %.2f V)",watts/powered,amps/powered,volts/powered));
            else s.append("; battery power unknown");
            if (battery!=null) s.append(String.format(Locale.ROOT,", %.1f C, %d%%, %s",battery.getIntExtra(BatteryManager.EXTRA_TEMPERATURE,0)/10.0,
                100*battery.getIntExtra(BatteryManager.EXTRA_LEVEL,0)/Math.max(1,battery.getIntExtra(BatteryManager.EXTRA_SCALE,100)),
                plugged ? "PLUGGED IN (the power is not the phone's use)" : "on battery"));
            if (Build.VERSION.SDK_INT>=29 && pm!=null) try {
                s.append("; thermal status ").append(pm.getCurrentThermalStatus());
                if (Build.VERSION.SDK_INT>=30) s.append(String.format(Locale.ROOT,", headroom %.2f",pm.getThermalHeadroom(0)));
            } catch (RuntimeException ignored) {}
            s.append(String.format(Locale.ROOT,"; CPU %.0f%% of a core",cpu.total/(double)hz/seconds*100));
            if (cpu.total>0 && fastestClock>slowestClock) s.append(String.format(Locale.ROOT," (%.0f%% of it on the fastest cores)",100.0*cpu.fast/cpu.total));
            if (clock.length>0 && clock[0]>0) {
                s.append(", clocks ");
                for (int i=0;i<clock.length;++i) s.append(i==0 ? "" : "/").append(String.format(Locale.ROOT,"%.2f",clock[i]/samples));
                s.append(" GHz");
            }
            if (gpus>0 || gpuClocks>0) {
                s.append("; GPU");
                if (gpus>0) s.append(String.format(Locale.ROOT," %.0f%% busy",gpu/gpus));
                if (gpuClocks>0) s.append(String.format(Locale.ROOT," at %.0f MHz",gpuClock/gpuClocks));
                String sep=" (";
                for (String name:GPU_CAPS) {
                    long value=number(new File(name),buffer);
                    if (value<0) continue;
                    s.append(sep).append(name.substring(name.lastIndexOf('/')+1)).append(' ').append(value); sep=", ";
                }
                if (sep.equals(", ")) s.append(")");
            }
            long ownNow=android.os.Process.getElapsedCpuTime(), free=megabytes(read(new File("/proc/meminfo"),buffer),"MemAvailable");
            s.append(String.format(Locale.ROOT,"; the app itself %.0f%%",(ownNow-own)/10.0/seconds));
            if (free>=0) s.append("; ").append(free).append(" MB of memory free");
            if (!rates.isEmpty()) {
                s.append("; display ");
                String sep="";
                for (int r:rates) { s.append(sep).append(r); sep="/"; }
                s.append(" Hz");
            }
            s.append(phone.end(cpu.total/(double)hz/seconds+(ownNow-own)/1000.0/seconds));
            phone.begin();
            s.append("; threads: ").append(cpu.top(seconds,hz,TOP));
            sink.line(s.toString());
            own=ownNow; rates.clear();
            cpu.clear(); java.util.Arrays.fill(clock,0);
            watts=amps=volts=gpu=gpuClock=0; samples=powered=gpus=gpuClocks=0;
            frames=shown; at=end;
        }
    }
}
