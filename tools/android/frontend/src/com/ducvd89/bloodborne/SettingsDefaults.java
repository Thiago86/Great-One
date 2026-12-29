package com.ducvd89.bloodborne;

import java.io.BufferedReader;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.IOException;
import java.io.InputStreamReader;
import java.io.OutputStreamWriter;
import java.io.Writer;
import java.util.ArrayList;
import java.util.HashSet;
import java.util.LinkedHashMap;
import java.util.List;
import java.util.Map;
import java.util.Set;

/** The Android default settings (bbport.default.ini, from tools/android/thor.ini) applied to bbport.ini
 *  by revision: on a first install (no bbport.ini), and once when updating from before the revision
 *  (a bbport.ini and no settings_defaults marker). Later updates find the marker and leave the player's
 *  settings alone. The marker holds the revision number; a revision above the stored one applies the
 *  defaults once more (raise REVISION only for that). Runs after RuntimeInstaller extracted the runtime
 *  (that is what brings the defaults file) and before run-bionic.sh reads bbport.ini.
 *  When updating, every key of the defaults file takes its default value, except the player's own: the
 *  controller mapping (pad.*), the GPU driver, the mods menu position and language, the mods switch and the game's language.
 *  Keys that are not in the defaults file stay as they are, as do the comments. */
final class SettingsDefaults {
    static final int REVISION=1;
    private static final String MARKER="settings_defaults";
    private static final String[] KEPT={"gpu_driver","menu_pos","menu_language","mods_enabled","language"};

    private SettingsDefaults() {}

    private static boolean kept(String key) {
        if (key.startsWith("pad.")) return true;
        for (String k:KEPT) if (k.equals(key)) return true;
        return false;
    }
    /** The key of a "key=value" line (not a comment), else null; as SettingsDialog reads the file. */
    private static String keyOf(String line) {
        int eq=line.indexOf('=');
        return eq>0 && !line.startsWith("#") ? line.substring(0,eq).trim() : null;
    }
    /** The lines of the file; none when it is NUL bytes only (see SafeWrite). */
    private static List<String> lines(File file) throws IOException { return SafeWrite.readLines(file); }
    /** key=value pairs, the last of a key winning (as run-bionic.sh's setting()). */
    private static Map<String,String> values(List<String> lines) {
        Map<String,String> out=new LinkedHashMap<>();
        for (String line:lines) {
            String key=keyOf(line);
            if (key!=null) out.put(key,line.substring(line.indexOf('=')+1).trim());
        }
        return out;
    }
    /** Written whole beside the file and synced, then renamed over it. */
    private static void write(File file,List<String> lines) throws IOException { SafeWrite.writeLines(file,lines); }
    private static int revision(File marker) {
        try {
            List<String> lines=lines(marker);
            return lines.isEmpty() ? 0 : Integer.parseInt(lines.get(0).trim());
        } catch (Exception e) { return 0; }
    }

    /** 0.9.4: the write-fault fixes (Debug options) are on for everyone. Test builds before it could save them
     *  off (debug_fault_* = 0); once, those lines are removed so the defaults (on) apply. The marker holds 1. */
    private static final String FAULT_MARKER="debug_fault_defaults";
    static void resetFaultSwitches(File base) throws IOException {
        File marker=new File(base,FAULT_MARKER), ini=new File(base,"bbport.ini");
        if (revision(marker)>=1) return;
        if (ini.isFile()) {
            List<String> out=new ArrayList<>();
            int removed=0;
            for (String line:lines(ini)) {
                String key=keyOf(line);
                if (key!=null && key.startsWith("debug_fault_")) { ++removed; continue; }
                out.add(line);
            }
            if (removed>0) {
                write(ini,out);
                android.util.Log.i("Bloodborne","write-fault fixes back on by default ("+removed+" debug_fault_* settings removed)");
            }
        }
        List<String> mark=new ArrayList<>(); mark.add("1");
        write(marker,mark);
    }

    /** 0.11.0: Snapdragon GSR 2 is the default upscaler. Once, every bbport.ini from before it switches
     *  to upscaler=gsr2; FSR 3.1 frame generation (frame_generation=1) goes off with it, as it works with
     *  FSR 3.1 only. Bloodframe (lsfg_*) stays as it is. The marker holds 1. */
    private static final String GSR2_MARKER="upscaler_gsr2_default";
    static void switchToGsr2(File base) throws IOException {
        File marker=new File(base,GSR2_MARKER), ini=new File(base,"bbport.ini");
        if (revision(marker)>=1) return;
        if (ini.isFile()) {
            List<String> out=new ArrayList<>();
            boolean upscaler=false;
            for (String line:lines(ini)) {
                String key=keyOf(line);
                if ("upscaler".equals(key)) { if (!upscaler) out.add("upscaler=gsr2"); upscaler=true; continue; }
                if ("frame_generation".equals(key)) { out.add("frame_generation=0"); continue; }
                out.add(line);
            }
            if (!upscaler) out.add("upscaler=gsr2");
            write(ini,out);
            android.util.Log.i("Bloodborne","upscaler set to Snapdragon GSR 2 (0.11.0 default)");
        }
        List<String> mark=new ArrayList<>(); mark.add("1");
        write(marker,mark);
    }

    /** 1.2.0: online play exists, so "Skip the online/offline screen" (skip_network_choice) is off by default (the game shows
     *  its screen). Once, every bbport.ini from before it gets skip_network_choice=0, even where the player had it on; the
     *  player may turn it back on afterwards. The marker holds 1 and is written last (a crash before it repeats the step). */
    private static final String SKIP_MARKER="skip_network_choice_off";
    static void switchOffSkipNetworkChoice(File base) throws IOException {
        File marker=new File(base,SKIP_MARKER), ini=new File(base,"bbport.ini");
        if (revision(marker)>=1) return;
        if (ini.isFile()) {
            List<String> out=new ArrayList<>();
            boolean changed=false;
            for (String line:lines(ini)) {
                if ("skip_network_choice".equals(keyOf(line))) { // the last line of a key wins: every one is set
                    String fixed="skip_network_choice=0";
                    if (!fixed.equals(line.trim())) changed=true;
                    out.add(fixed);
                    continue;
                }
                out.add(line);
            }
            if (changed) {
                write(ini,out);
                android.util.Log.i("Bloodborne","online/offline screen shown by default (skip_network_choice set to 0, 1.2.0)");
            }
        }
        List<String> mark=new ArrayList<>(); mark.add("1");
        write(marker,mark);
    }

    /** 2.5.2: the game's own model detail is the default. "Lowest" (the default until then) drew the ground from its far
     *  model, above the one walked on. Once, every bbport.ini from before it gets model_lod=0, whatever was chosen; the
     *  player may change it afterwards. The marker holds 1 and is written last (a crash before it repeats the step). */
    private static final String LOD_MARKER="model_lod_default";
    static void resetModelDetail(File base) throws IOException {
        File marker=new File(base,LOD_MARKER), ini=new File(base,"bbport.ini");
        if (revision(marker)>=1) return;
        if (ini.isFile()) {
            List<String> out=new ArrayList<>();
            boolean changed=false;
            for (String line:lines(ini)) {
                if ("model_lod".equals(keyOf(line))) { // the last line of a key wins: every one is set
                    String fixed="model_lod=0";
                    if (!fixed.equals(line.trim())) changed=true;
                    out.add(fixed);
                    continue;
                }
                out.add(line);
            }
            if (changed) {
                write(ini,out);
                android.util.Log.i("Bloodborne","model detail set to the game's own (model_lod set to 0, 2.5.2)");
            }
        }
        List<String> mark=new ArrayList<>(); mark.add("1");
        write(marker,mark);
    }

    /** This fork (Great-One): the settings the game was played with on a Galaxy S25 Ultra (12 GB of RAM), written once over
     *  bbport.ini; the player may change any of them afterwards. Model detail stays the game's own (resetModelDetail): "Lowest"
     *  bent the scenery. The marker holds the revision and is written last. Revision 2: VSync off (a late frame must not wait for
     *  the next refresh). Revision 4: the frame statistics and the GPU profile off, they cost CPU time (PowerLog stays). Revision 5:
     *  frame generation's flow scale from its default 0.75 to 0.60: at 1560x720 the motion is then searched at 936x432, the size the
     *  game draws the scene in (918x424); above that there is no more detail to find, only more pixels. Another value is the player's own.
     *  Revision 6: the switches of versions 14 to 16 of this fork that are gone from Debug options, or got another name, start from
     *  their defaults again. Three had "(cooler)" in their names, which reads as "for playing with a cooler" in Portuguese; with one of
     *  them off the GPU made every frame, the generated ones too, at the display's 3120x1440 instead of 1560x720. Revision 7: the
     *  same once more, with the two switches of versions 17 and 18: version 19 has version 15's engine. Revision 8: frame generation
     *  off, as the player asked for the steadiness of our Dark Souls 3 build, which shows 30 real frames a second and generates none.
     *  With it on, a Galaxy S25 Ultra whose GPU the heat holds at 443 MHz needs 35 to 37 ms for a frame of the game and its generated
     *  one, and 30 a second leave it 33; the game's own frame alone takes 28.5 to 30. True when this start switched it off. */
    private static final String PROFILE_MARKER="nosso_performance";
    private static final Set<String> RESET=new HashSet<>(java.util.Arrays.asList(
        "cpu_ceiling","heat_pace","heat_mode","steady_screen","display_scaler","whole_passes","small_steps"));
    static boolean performanceProfile(File base) throws IOException {
        File marker=new File(base,PROFILE_MARKER), ini=new File(base,"bbport.ini");
        int done=revision(marker);
        if (done>=8 || !ini.isFile()) return false;
        Map<String,String> profile=new LinkedHashMap<>(), before=values(lines(ini));
        if (done<1) {
            profile.put("output_res","1560x720"); profile.put("preset","2"); profile.put("fps_limit","30");
            profile.put("texture_quality","auto"); profile.put("effect_motion_blur","0");
            profile.put("frame_generation","0"); profile.put("lsfg_multiplier","0");
        }
        if (done<2) profile.put("vsync","0");
        if (done<4) { profile.put("debug_frame_stats","0"); profile.put("debug_gpu_profile","0"); }
        profile.put("lsfg_multiplier","0");
        String flow=before.get("lsfg_flow_scale");
        if (done<5 && (flow==null || flow.equals("0.75"))) profile.put("lsfg_flow_scale","0.60");
        List<String> out=new ArrayList<>(); Set<String> seen=new HashSet<>();
        for (String line:lines(ini)) {
            String key=keyOf(line);
            if (key!=null && RESET.contains(key)) continue;
            if (key!=null && profile.containsKey(key)) { seen.add(key); out.add(key+"="+profile.get(key)); }
            else out.add(line);
        }
        for (Map.Entry<String,String> e:profile.entrySet()) if (!seen.contains(e.getKey())) out.add(e.getKey()+"="+e.getValue());
        write(ini,out);
        List<String> mark=new ArrayList<>(); mark.add("8");
        write(marker,mark);
        android.util.Log.i("Bloodborne","performance profile applied: "+profile);
        String frames=before.get("lsfg_multiplier");
        return frames!=null && frames.matches("[234]");
    }

    /** Applies the defaults in base (the bbport directory) when this revision has not been yet. Does
     *  nothing, and writes no marker, while the defaults file is missing. Throws when the files cannot
     *  be written; the marker is last, so the next start tries again. */
    static void apply(File base) throws IOException {
        // A hard reset can leave files of NUL bytes (written, never synced): settings and markers of that kind
        // are taken as missing, so the defaults apply as on a first install.
        for (String name:new String[]{"bbport.ini",MARKER,FAULT_MARKER,GSR2_MARKER,SKIP_MARKER,LOD_MARKER}) SafeWrite.repair(new File(base,name));
        resetFaultSwitches(base);
        switchToGsr2(base);
        switchOffSkipNetworkChoice(base);
        resetModelDetail(base);
        File marker=new File(base,MARKER), ini=new File(base,"bbport.ini"), defaults=new File(base,"bbport.default.ini");
        if (revision(marker)>=REVISION || !defaults.isFile()) return;
        List<String> wantedLines=lines(defaults);
        Map<String,String> wanted=values(wantedLines);
        if (wanted.isEmpty()) return;
        boolean first=!ini.isFile();
        List<String> out;
        int changed=0;
        if (first) out=wantedLines; // what run-bionic.sh would copy
        else {
            List<String> current=lines(ini);
            Map<String,String> before=values(current);
            out=new ArrayList<>(); Set<String> seen=new HashSet<>();
            for (String line:current) {
                String key=keyOf(line);
                if (key != null && wanted.containsKey(key)) {
                    seen.add(key);
                    if (!kept(key)) { // the last line wins in the file: every line of the key gets the default
                        out.add(key+"="+wanted.get(key));
                        if (!wanted.get(key).equals(before.get(key))) ++changed;
                        continue;
                    }
                }
                out.add(line);
            }
            for (Map.Entry<String,String> e:wanted.entrySet())
                if (!seen.contains(e.getKey())) { out.add(e.getKey()+"="+e.getValue()); ++changed; }
        }
        write(ini,out);
        // The cheats follow cheats.state while the game runs (run-bionic.sh writes it at start too).
        Map<String,String> now=values(out);
        List<String> state=new ArrayList<>();
        state.add(("1".equals(now.get("cheat_health")) ? "1" : "0")+("1".equals(now.get("cheat_items")) ? "1" : "0"));
        write(new File(base,"cheats.state"),state);
        List<String> mark=new ArrayList<>(); mark.add(String.valueOf(REVISION));
        write(marker,mark);
        android.util.Log.i("Bloodborne","default settings applied ("+(first ? "first install"
            : "update from before 0.8.0, "+changed+" settings changed, controller mapping and GPU driver kept")+")");
    }
}
