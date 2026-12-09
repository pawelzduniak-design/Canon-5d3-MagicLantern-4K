"""
PC test of the test module's picture logic, on the REAL code of uhd32.c: preview_apply, the update function of the menu
entry "UHD32 preview fix" and pic_task (the step after power-on), cut out and run against a model of the camera
(tools/pc_test_mod25.c).

usage: pc_test_mod25.py <work dir> <uhd32.c> [<out file>]

On version 25's uhd32.c it has to FAIL (the menu puts the fix back on), on 25.1's too (LiveView set up anew more than
once), on 25.2's it has to pass.
"""
import os
import re
import subprocess
import sys
from pathlib import Path

HERE = Path(__file__).resolve().parent
WORK = Path(sys.argv[1]).resolve()
SRC = Path(sys.argv[2]).resolve()
OUT = Path(sys.argv[3]).resolve() if len(sys.argv) > 3 else None
WORK.mkdir(parents=True, exist_ok=True)
src = SRC.read_text(encoding="utf-8")
lines = src.split("\n")


def cut_from(start_pat):
    for i, l in enumerate(lines):
        if re.match(start_pat, l):
            j = i
            while "{" not in lines[j]:
                j += 1
            depth = 0
            for k in range(j, len(lines)):
                depth += lines[k].count("{") - lines[k].count("}")
                if depth == 0:
                    return "\n".join(lines[i:k + 1]) + "\n"
    raise SystemExit("not found: %s" % start_pat)


defs = [l for l in lines if re.match(r"#define PREVIEW_(OFF|ON|MIDDLE)\b", l)]
decl = [l for l in lines if re.match(r"static int preview_applied\b", l)]
# version 27.6 (E118): the start screen's default, R_SIZE (the step goes on with it), the capture trial's variables
m = re.search(r'^static CONFIG_INT\("uhd32\.pic_hold", pic_hold_on, (\d+)\);', src, re.M)
if m:
    defs.append("#define PIC_HOLD_DEFAULT %s" % m.group(1))
defs += [re.sub(r"\s*/\*.*$", "", l) for l in lines if re.match(r"#define R_SIZE\s", l)]
decl += [re.sub(r"\s*/\*.*$", "", l) for l in lines
         if re.match(r"static int cap_probed = 0, cap_ok_saved = 0;", l) or re.match(r"static int cap_ok = 0;", l)]
code = cut_from(r"static void preview_apply\(void\)") + cut_from(r"static MENU_UPDATE_FUNC\(preview_update\)")
if re.search(r"^static void pic_message\(void\)", src, re.M):
    code += cut_from(r"static void pic_message\(void\)")     # version 27 (C4)
if re.search(r"^static void pic_hold\(int on\)", src, re.M):
    code += cut_from(r"static void pic_hold\(int on\)")
    if "/* ---- version 27.6: the start screen." in src:         # version 27.6: the start screen, as one block
        a = src.index("/* ---- version 27.6: the start screen.")
        b = src.index("/* ---- end of the start screen (version 27.6) */", a)
        code += "#define HAVE_COVER 1\n" + src[a:b]
    code += cut_from(r"static void pic_wait\(int ms\)")    # version 26.1
code += cut_from(r"static void pic_task\(void \* arg\)")
(WORK / "mod_defs.inc").write_text("\n".join(defs + decl) + "\n", encoding="utf-8")
(WORK / "mod_code.inc").write_text(code, encoding="utf-8")
# the end conditions of a clip's watch (run_clip): from "e = 0;" to the time limit, and the constants they use
first = "            e = 0;\n            if (st.state != 2 || st.buffer_full)"
if src.count(first) != 1:
    raise SystemExit("the watch's end conditions: found %d times" % src.count(first))
i = src.index(first)
j = src.index("            else if (el >= limit_ms)", i)
j = src.index("\n", j) + 1
(WORK / "mod_watch.inc").write_text(src[i:j], encoding="utf-8")
wdefs = [re.sub(r"\s*/\*.*$", "", l) for l in lines              # without their comments (some go on in the next line)
         if re.match(r"#define (E_[A-Z]+|GATE_TEST|GATE_NORMAL|FAST_LIMIT_MS|B1_SECONDS|SAT_SECONDS|BTN_SECONDS|TEMP_STOP_C)\s", l)
         or re.match(r"#define TEMP_C\(", l)]
(WORK / "mod_watch_defs.inc").write_text("\n".join(wdefs) + "\n", encoding="utf-8")
# version 26: the REC button's key function (where there), and test B2's records with the verdict's line
btn = ""
if re.search(r"^static int uhd32_rec_key\(void\)", src, re.M):
    btn = "#define HAVE_REC_KEY 1\n" + cut_from(r"static int uhd32_rec_key\(void\)")
(WORK / "mod_btn.inc").write_text(btn, encoding="utf-8")
# version 27: the journal (A3), the key callback (C3), the picture-lost rule (A1)
ev = ""
if "#define EV_N" in src:
    a = src.index("#define EV_N")
    b = src.index("/* version 27 (C1): the 4K state for the screen", a)
    ev = "#define HAVE_EV 1\n" + src[a:b]
(WORK / "mod_ev.inc").write_text(ev, encoding="utf-8")
keys = ""
if re.search(r"^static unsigned int uhd32_keypress_cbr\(unsigned int key\)", src, re.M):
    keys = "#define HAVE_KEYS 1\n" + cut_from(r"static unsigned int uhd32_keypress_cbr\(unsigned int key\)")
(WORK / "mod_keys.inc").write_text(keys, encoding="utf-8")
# version 27.1 (E106): the exposure as text and the calibration clip
cal = ""
if re.search(r"^static void cal_task\(void \* arg\)", src, re.M):
    a = src.index("#define CAL_SECONDS")
    b = src.index("/* the mean of 32 rows of the raw frame", a)
    cal = ("#define HAVE_CAL 1\n" + src[a:b] + cut_from(r"static void expo_text\(char \* buf, int size\)")
           + cut_from(r"static void expo_box\(int ms\)") + cut_from(r"static int expo_box_wanted\(int first\)")
           + cut_from(r"static int cal_verdict\(int bright, int mid(, int sat)?\)")     # 27.3: the white measured
           + cut_from(r"static int cal_ev_up\(int bright, int sat\)") + cut_from(r"static int cal_iso_num\(int raw\)")
           + cut_from(r"static void cal_look\(const char \* when\)")         # version 28.6
           + cut_from(r"static void cal_task\(void \* arg\)") + cut_from(r"static MENU_SELECT_FUNC\(cal_select\)"))
(WORK / "mod_cal.inc").write_text(cal, encoding="utf-8")
# version 28 (E119): the final test run - its declarations (before the real code that reads them) and its functions
fdecl = ""
ffun = ""
if "/* ---- version 28: the final test run (declarations)." in src:
    a = src.index("/* ---- version 28: the final test run (declarations).")
    b = src.index("/* ---- end of the final test run's declarations (version 28) */", a)
    rdefs28 = [re.sub(r"\s*/\*.*$", "", l) for l in lines if re.match(r"#define (R_GP|R_GATE|R_FAST|GP_FRAMES)\s", l)]
    fdecl = "#define HAVE_FINAL 1\n" + "\n".join(rdefs28) + "\n" + src[a:b]
    a = src.index("/* ---- version 28: the final test run (E119) ---- */")
    b = src.index("/* ---- end of the final test run (version 28) */", a)
    ffun = src[a:b]
    if "/* ---- version 28.1: three more tests of the final run (E123)." in src:
        # version 28.1 (E123): its declarations, and its tests without their camera parts (stand-ins in pc_test_mod25.c)
        a = src.index("/* ---- version 28.1: three more tests of the final run (E123).")
        b = src.index("/* ---- end of version 28.1's declarations */", a)
        fdecl += "#define HAVE_V281 1\n" + src[a:b]
        a = ffun.index("/* ---- version 28.1: what the three new tests need of the camera")
        b = ffun.index("/* ---- end of version 28.1's camera parts */", a)
        ffun = ffun[:a] + ffun[b:]
        # clock_on and frames_coming are stand-ins here; on the camera they count frames only with `running` or frames_free
        t5 = ffun[ffun.index("static int t5_run(struct t5r * r)"):]
        t5 = t5[:t5.index("\n}\n") + 3]
        if "frames_free = 1;" not in t5 or "frames_free = 0;" not in t5 or "if (running || frames_free)" not in src:
            raise SystemExit("version 28.1: T5 runs outside a clip - t5_run has to set frames_free and the vsync callback count with it")
        print("version 28.1: t5_run counts frames outside a clip (frames_free on, off; the vsync callback counts with it)")
(WORK / "mod_final_decl.inc").write_text(fdecl, encoding="utf-8")
(WORK / "mod_final.inc").write_text(ffun, encoding="utf-8")
# version 27.4 (E114): the real btn_where under another name (the harness keeps its stand-in for the older cases)
where = ""
if re.search(r"^static int btn_where\(const char \*\* why\)$", src, re.M):
    rdefs = [re.sub(r"\s*/\*.*$", "", l) for l in lines if re.match(r"#define R_(ZOOM|REGS|WINDOW|SIZE)\s", l)]
    where = ("#define HAVE_WHERE 1\n" + "\n".join(rdefs) + "\n#define btn_where btn_where_real\n"
             + cut_from(r"static int btn_where\(const char \*\* why\)$") + "#undef btn_where\n")
(WORK / "mod_where.inc").write_text(where, encoding="utf-8")
# version 27.5 (E114): the journal task's look at the display filter's buffers - the lines of ev_task from
# display_filter_get_buffers to the RAM words, as a function of its own (ev_task's two variables under other names)
filt = ""
ft = src.find("static void ev_task(void * arg)\n{")
fa = src.find("        display_filter_get_buffers(&s, &d);\n", ft) if ft >= 0 else -1
fb = src.find("        if (MEM(ev_low) != w38", fa) if fa >= 0 else -1
if fa >= 0 and fb > fa and fb - fa < 2000:
    filt = ("#define HAVE_EVFILT 1\nstatic uint32_t evf_src = 1, evf_dst = 1;\n#define src evf_src\n#define dst evf_dst\n"
            "static void ev_filter_look(void)\n{\n    uint32_t * s = 0, * d = 0;\n" + src[fa:fb] + "}\n#undef src\n#undef dst\n")
(WORK / "mod_evfilt.inc").write_text(filt, encoding="utf-8")
lost = re.search(r"\n(    c->picture_lost = c->ran && \(cap_trace_dead\(\).*?\);\n)", src, re.S)
if not lost:
    raise SystemExit("the picture-lost rule: not found")
(WORK / "mod_lost.inc").write_text("static int lost_rule(struct clip * c, int frames_back)\n{\n" + lost.group(1)
                                   + "    return c->picture_lost;\n}\n", encoding="utf-8")
b2a = src.index("struct pause25\n{")
b2b = src.index("/* after a clip of the run: what version 25 changed, as the recorder counted it */", b2a)
vline = re.search(r'\n(\s*LOG\("800 ms: free %d, fewest %d.*?\);\n)', src, re.S)
if not vline:
    raise SystemExit("the B2 verdict line: not found")
(WORK / "mod_b2.inc").write_text(src[b2a:b2b] + "static void b2_verdict_line(void)\n{\n" + vline.group(1) + "}\n",
                                 encoding="utf-8")
# version 25.4: does the run of version 25 go on after a clip that was not ok (uhd32_task: the condition above
# "finished = c->ran; ... the run ends here", with sound() and, where there, sound25())
end_line = "                finished = c->ran;      /* the camera is not as it should be: the run ends here */"
k = [n for n, l in enumerate(lines) if l == end_line]
if len(k) != 1 or lines[k[0] - 1].strip() != "{":
    raise SystemExit("the run's end after a clip: found %d times" % len(k))
cond = re.match(r"^\s*if \((.*)\)\s*$", lines[k[0] - 2])
if not cond:
    raise SystemExit("the run's end after a clip: no condition in %r" % lines[k[0] - 2])
cont = cut_from(r"static int sound\(const struct clip \* c\)")
if re.search(r"^static int sound25\(const struct clip \* c\)", src, re.M):
    cont = cut_from(r"static int sound25\(const struct clip \* c\)") + cont
cont += "static int run_ends(const struct clip * c)\n{\n    return %s;\n}\n" % cond.group(1)
(WORK / "mod_run_end.inc").write_text(cont, encoding="utf-8")
print("cut out of %s: preview_apply, preview_update, pic_task (%d lines), the watch's end conditions (%d lines), "
      "the run's end after a clip (%s)" % (SRC, code.count("\n"), src[i:j].count("\n"), cond.group(1)))
SIL = SRC.parent.parent / "silent"         # lossless_test.h of the same version

exe = WORK / "pc_test_mod25.exe"
bats = list(Path(os.environ["ProgramFiles(x86)"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
bats += list(Path(os.environ["ProgramFiles"]).glob("Microsoft Visual Studio/*/*/VC/Auxiliary/Build/vcvars64.bat"))
cmd = WORK / "build_pc_test_mod25.cmd"
cmd.write_text('@call "%s" >nul\n@if errorlevel 1 exit /b 1\n'
               '@cl /nologo /O1 /W3 /D_CRT_SECURE_NO_WARNINGS /I"%s" /I"%s" /Fe:"%s" /Fo:"%s\\\\" "%s"\n'
               % (bats[0], WORK, SIL, exe, WORK, HERE / "pc_test_mod25.c"))
b = subprocess.run(["cmd.exe", "/d", "/c", str(cmd)], cwd=WORK, capture_output=True, text=True, errors="replace",
                   stdin=subprocess.DEVNULL)
print("build:", "ok" if b.returncode == 0 else "FAILED")
for line in [x for x in (b.stdout + b.stderr).split("\n") if " error" in x][:30]:
    print("  ", line.strip()[-220:])
if b.returncode:
    sys.exit(2)
r = subprocess.run([str(exe)], capture_output=True, text=True, stdin=subprocess.DEVNULL, timeout=120)
print(r.stdout)
if OUT:
    OUT.write_text(r.stdout, encoding="utf-8", newline="\n")
sys.exit(r.returncode)
