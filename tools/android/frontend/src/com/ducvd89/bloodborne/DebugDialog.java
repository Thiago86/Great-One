package com.ducvd89.bloodborne;

import android.app.Activity;
import android.app.AlertDialog;
import android.graphics.Typeface;
import android.view.View;
import android.widget.Button;
import android.widget.LinearLayout;
import android.widget.RadioButton;
import android.widget.RadioGroup;
import android.widget.ScrollView;
import android.widget.Switch;
import android.widget.TextView;
import java.util.LinkedHashMap;
import java.util.Map;

/** Debug options: switches for testing, kept in bbport.ini (run-bionic.sh turns them into BB_* environment
 *  variables at start). Written only on Apply, which restarts the game when something changed. A missing
 *  key is its default. */
final class DebugDialog {
    /** {key, title, note, default}. */
    private static final String[][] FAULT={
        {"debug_fault_prepare","Announce copies before writing","The game tells the GPU side before it writes, so fewer writes are caught late.","1"},
        {"debug_fault_smart_drain","Wait for the GPU only when needed","Off: wait for the GPU on every caught write.","1"},
        {"debug_fault_sleep_lock","Sleeping lock in the fault handler","Off: a spinning lock instead.","1"},
    };
    private static final String[][] EXPERIMENTAL={
        {"cpu_ceiling","CPU clock ceiling (cooler)","While the game holds its FPS limit the CPU's clocks stay at 1.6 to 2.6 GHz, where they cost the least heat, and go up by themselves where frames would be lost. Needs Android 17, a chip without slow cores (Snapdragon 8 Elite), an FPS limit of 45 or less and a phone that lets a game do it: Samsung's Galaxy S25 Ultra refuses, and the game then looks for the Android hint that keeps the clocks lowest. Turn off to compare.","1"},
        {"steady_screen","A new frame at every refresh (steady 60)","When a frame of the game is late, Bloodframe makes one generated frame more, so the screen keeps its 60 instead of falling to 50 and coming back all the time. And the game is held just below what the GPU can do, so that its frames do not queue up and the controls answer sooner. Needs Bloodframe on, an FPS limit and Android 12. Turn off to compare.","1"},
        {"heat_mode","Keep 60 on the screen when hot","Without a cooler the phone lowers its clocks after some minutes, and the frame rate falls with them. Before that the game makes fewer frames of its own, a little at a time and never below 20 a second, and Bloodframe fills the screen up to 60: less work and less heat. It goes back up as the phone cools. The controls answer a little later meanwhile. Needs Bloodframe on, the 30 FPS limit and the switch above. Turn off to compare.","1"},
        {"whole_passes","Drawing steps in one piece (cooler)","The game's copies cut its big drawing steps into about 25 pieces a frame, and every cut is extra work for the GPU. With this on they stay in one piece: the copies go first. In the first two minutes the app compares both ways, a few frames each, and keeps the one that costs less (the log says which). Turn off if the picture flickers or parts of it are missing.","1"},
        {"small_steps","Memory work in small steps","Frames that had to move, share or give back a lot of memory at once came late. With this on that work is done a little at a time, freeing memory has a thread of its own, and the game's code stays in memory when the phone runs short of it. It comes from our Dark Souls 3 build in Bonfire. Turn off to compare, or if parts of the picture are missing or wrong.","1"},
        {"display_scaler","Display enlarges the picture (cooler)","The game's frames keep the size of the chosen resolution and the display hardware enlarges them, instead of the GPU: less GPU work, heat and memory, most of all with Bloodframe. Turn off if the picture looks worse.","1"},
        {"unified_memory","Unified memory","The game's buffers (vertex and index data) are shared with the GPU in place instead of copied: less RAM; textures stay copies. Adreno only; other GPUs and drivers that fail the start-up checks keep copies (see the log). Turn off if you see crashes or glitches.","1"},
        {"debug_vram_copy_queue","Free old GPU memory (FIFO)","Keeps GPU copies of game memory under a cap: once it is reached, throws away the oldest copies not used for 20 s, so memory stops growing on long sessions. Turn off if you see missing geometry or stutter.","1"},
        {"debug_shader_v2","Shader translator v2","The new translator for the game's compute shaders; a shader it cannot handle keeps the old one. Turn this off first if the game crashes, stays black or shows wrong lighting or effects.","1"},
    };
    /** The cap of the FIFO above, in MB: a single choice, used only while that switch is on. */
    private static final String CAP_KEY="debug_vram_copy_cap_mb", CAP_SWITCH="debug_vram_copy_queue", CAP_DEFAULT="512";
    private static final String[] CAP_VALUES={"512","768","1024","1536","2048","3072"};
    private static final String CAP_TITLE="GPU memory cap (FIFO)";
    private static final String CAP_NOTE="Only with Free old GPU memory on. Lower = less RAM but more re-copying (stutter).";
    private static final String[][] DIAGNOSTICS={
        {"debug_frame_stats","Frame statistics in the log","Timing and counters per second.","0"},
        {"gpu_breadcrumbs","GPU hang markers (costs FPS)","The GPU notes every draw it starts and finishes, so a report about a GPU hang names the draw. Only for such a report.","0"},
        {"debug_gpu_profile","GPU time per pass in the log (costs FPS)","Each pass is timed: the game runs slower.","0"},
    };

    private final Activity activity;
    private final SettingsDialog settings;
    private final Runnable restart;

    DebugDialog(Activity activity,SettingsDialog settings,Runnable restart) {
        this.activity=activity; this.settings=settings; this.restart=restart;
    }

    private int dp(float n) { return Math.round(n*activity.getResources().getDisplayMetrics().density); }
    private static boolean on(Map<String,String> ini,String[] item) {
        String v=ini.get(item[0]);
        return (v==null || v.isEmpty() ? item[3] : v).equals("1");
    }
    private static String capValue(Map<String,String> ini) {
        String v=ini.get(CAP_KEY);
        for (String c:CAP_VALUES) if (c.equals(v)) return c;
        return CAP_DEFAULT;
    }
    private static int capIndex(String value) {
        for (int i=0;i<CAP_VALUES.length;++i) if (CAP_VALUES[i].equals(value)) return i;
        return 2;
    }
    /** The cap choice, greyed out while the FIFO switch is off. */
    private RadioGroup addCap(LinearLayout box,Map<String,String> ini,final Switch fifo) {
        TextView title=new TextView(activity); title.setText(CAP_TITLE); title.setTextSize(15);
        title.setPadding(0,dp(6),0,dp(2)); box.addView(title);
        final RadioGroup g=new RadioGroup(activity);
        for (int i=0;i<CAP_VALUES.length;++i) {
            RadioButton b=new RadioButton(activity); b.setId(View.generateViewId());
            b.setText(CAP_VALUES[i]+" MB"); b.setTextSize(15); g.addView(b);
            if (i==capIndex(capValue(ini))) g.check(b.getId());
        }
        box.addView(g);
        final TextView hint=note(box,CAP_NOTE);
        final Runnable grey=() -> {
            boolean enabled=fifo.isChecked();
            for (int i=0;i<g.getChildCount();++i) g.getChildAt(i).setEnabled(enabled);
            g.setAlpha(enabled ? 1f : 0.4f); hint.setAlpha(enabled ? 0.7f : 0.4f);
        };
        fifo.setOnCheckedChangeListener((b,c) -> grey.run());
        grey.run();
        return g;
    }
    private static String capChosen(RadioGroup g) {
        for (int i=0;i<g.getChildCount();++i) if (((RadioButton)g.getChildAt(i)).isChecked()) return CAP_VALUES[i];
        return CAP_DEFAULT;
    }
    private TextView heading(LinearLayout box,String title) {
        TextView t=new TextView(activity); t.setText(title); t.setTextSize(15);
        t.setTypeface(Typeface.DEFAULT,Typeface.BOLD); t.setPadding(0,dp(14),0,dp(2));
        box.addView(t); return t;
    }
    private TextView note(LinearLayout box,String text) {
        TextView t=new TextView(activity); t.setTextSize(13); t.setAlpha(0.7f); t.setText(text);
        t.setPadding(0,0,0,dp(4)); box.addView(t); return t;
    }
    private void add(LinearLayout box,String[][] items,Map<String,String> ini,Map<String,Switch> out) {
        for (String[] item:items) {
            Switch s=new Switch(activity); s.setText(item[1]); s.setTextSize(15); s.setChecked(on(ini,item));
            s.setPadding(0,dp(6),0,dp(2)); box.addView(s); out.put(item[0],s);
            note(box,item[2]);
        }
    }

    void show() {
        final Map<String,String> ini=settings.read();
        LinearLayout box=new LinearLayout(activity); box.setOrientation(LinearLayout.VERTICAL);
        box.setPadding(dp(24),dp(4),dp(24),dp(8));
        final Map<String,Switch> switches=new LinkedHashMap<>();

        note(box,"For testing. Changes apply after a restart.");
        heading(box,"Write-fault tracking");
        note(box,"How the game's writes to GPU memory are tracked.");
        add(box,FAULT,ini,switches);
        heading(box,"Experimental");
        add(box,EXPERIMENTAL,ini,switches);
        final RadioGroup cap=addCap(box,ini,switches.get(CAP_SWITCH));
        heading(box,"Diagnostics");
        add(box,DIAGNOSTICS,ini,switches);

        Button reset=new Button(activity); reset.setText("Reset to defaults"); reset.setAllCaps(false);
        reset.setOnClickListener(v -> {
            for (String[][] group:new String[][][]{FAULT,EXPERIMENTAL,DIAGNOSTICS})
                for (String[] item:group) switches.get(item[0]).setChecked(item[3].equals("1"));
            ((RadioButton)cap.getChildAt(capIndex(CAP_DEFAULT))).setChecked(true);
        });
        LinearLayout.LayoutParams lp=new LinearLayout.LayoutParams(-2,-2); lp.topMargin=dp(16);
        box.addView(reset,lp);

        ScrollView scroll=new ScrollView(activity); scroll.addView(box);
        new AlertDialog.Builder(activity).setTitle("Debug options").setView(scroll)
            .setNegativeButton("Cancel",null)
            .setPositiveButton("Apply & restart",(d,w) -> {
                Map<String,String> changed=new LinkedHashMap<>();
                boolean same=true;
                for (Map.Entry<String,Switch> e:switches.entrySet()) {
                    String value=e.getValue().isChecked() ? "1" : "0";
                    changed.put(e.getKey(),value);
                    String[] item=find(e.getKey());
                    if (!(on(ini,item) ? "1" : "0").equals(value)) same=false;
                }
                String chosen=capChosen(cap);
                changed.put(CAP_KEY,chosen);
                if (!capValue(ini).equals(chosen)) same=false;
                if (same) return;
                if (settings.setAll(changed)) restart.run();
                else new AlertDialog.Builder(activity).setMessage("The settings could not be saved.")
                    .setPositiveButton("OK",null).show();
            }).show();
    }

    private static String[] find(String key) {
        for (String[][] group:new String[][][]{FAULT,EXPERIMENTAL,DIAGNOSTICS})
            for (String[] item:group) if (item[0].equals(key)) return item;
        throw new IllegalArgumentException(key);
    }
}
