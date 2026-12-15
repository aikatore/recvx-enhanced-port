# ctest voice_plan: recvx --voice-plan SEED --out FILE (cast_glue.c voice_plan_export; docs/ACTORS.md "Voice plan"). Without a
# disc image it refuses cleanly (exit 2, nothing written); with RECVX_ISO: the JSON's shape (the voice tool reads exactly
# this), every line once, the same file twice, the save folder untouched, and the voice tool's joined sets said as one line (below).
# Skipped (77) without RECVX_ISO.
import json, os, re, subprocess, sys, tempfile
recvx = sys.argv[1:]   # (a cross build: the emulator first)
KINDS = {"line", "grunt", "quiet", "enemy", "original", "group_silent"}

def run(tmp, iso, seed, out, ini="", mods=None):
    save = os.path.join(tmp, "save")
    os.makedirs(save, exist_ok=True)
    for f in os.listdir(save): os.remove(os.path.join(save, f))   # (a fresh save folder each run: no plan cache)
    open(os.path.join(save, "recvx.ini"), "w").write(ini)
    env = dict(os.environ, SDL_VIDEO_DRIVER="offscreen", SDL_AUDIO_DRIVER="dummy", RECVX_UPDATE_CHECK="0", RECVX_MODS=mods or os.path.join(tmp, "mods"))
    env.pop("RECVX_ISO", None)
    r = subprocess.run([*recvx, iso, "--save-dir", save, "--voice-plan", str(seed), "--out", out], env=env, capture_output=True, timeout=300)
    assert sorted(os.listdir(save)) == ["recvx.ini"] and open(os.path.join(save, "recvx.ini")).read() == ini, os.listdir(save)   # (nothing written there)
    return r.returncode

with tempfile.TemporaryDirectory() as tmp:
    out = os.path.join(tmp, "plan.json")
    assert run(tmp, os.path.join(tmp, "none.iso"), 1, out) == 2 and not os.path.exists(out)
    iso = os.environ.get("RECVX_ISO")
    if not iso or not os.path.exists(iso): print("voice_plan: no RECVX_ISO, skipped"); sys.exit(77)
    assert run(tmp, iso, 7, out, "cast_random = 1\ncast_assign = 1\n") == 0
    d = json.load(open(out))
    assert d["version"] == 2 and d["seed"] == 7 and d["options"]["voices"] == 1 and d["options"]["cast"] == 1, d["options"]
    n = 0
    for s in d["scenes"]:
        assert s["room"].startswith("RM_") and isinstance(s["script"], str) and s["disc"] in (1, 2) and s["lines"]
        for i, l in enumerate(s["lines"]):
            n += 1
            assert l["order"] == i and l["disc"] == s["disc"] and l["orig_ms"] > 0 and l["played_ms"] >= 0, l
            assert isinstance(l["played_known"], bool) and (l["group"] is None or isinstance(l["group"], int)) and l["group_part"] >= 0
            assert l["drawn_as"] is None or isinstance(l["drawn_as"], str), l   # (version 2: the model the speaker is drawn as)
            r = l["repl"]
            assert r["kind"] in KINDS and isinstance(r["fade"], bool) and isinstance(r["why"], str), r
            if r["kind"] in ("line", "grunt", "original"): assert r["disc"] in (1, 2) and r["vid"] >= 0 and r["ms"] > 0, r
            else: assert r["disc"] is None and r["vid"] is None and r["ms"] is None, r
            assert (r["cut_ms"] is None) == (not r["fade"]), r
            if r["kind"] == "original": assert (r["disc"], r["vid"]) == (l["disc"], l["vid"])
            if r["kind"] == "group_silent": assert l["group"] is not None and l["group_part"] > 0
    assert n > 600, n
    # a line checked by hand as one Ashford twin's, said by the other's record (cast.h voice_twin: Alexia's by Alfred's record type 96 in
    # 3240 and 6060, Alfred's by Alexia's in 2030), has its speaker: replaced where that record is drawn as another
    tw = {(s["room"], l["vid"]): l for s in d["scenes"] for l in s["lines"] if (s["room"], l["disc"], l["vid"]) in {("RM_3240", 1, 324), ("RM_6060", 2, 35), ("RM_2030", 1, 237)}}
    assert len(tw) == 3 and tw[("RM_3240", 324)]["speaker"] == tw[("RM_6060", 35)]["speaker"] == "Alexia" and tw[("RM_2030", 237)]["speaker"] == "Alfred", tw
    bad = [(s["room"], l["vid"]) for s in d["scenes"] for l in s["lines"] if l["repl"]["kind"] == "original" and l["drawn_as"] not in (None, l["speaker"])]
    assert not bad, bad   # (never the original's voice from a speaker drawn as another character: without imports every pick has lines)
    kinds = {l["repl"]["kind"] for s in d["scenes"] for l in s["lines"]}
    assert {"line", "original"} <= kinds, kinds   # (the cast on: replaced lines and kept ones)
    first = open(out).read()
    assert run(tmp, iso, 7, out, "cast_random = 1\ncast_assign = 1\n") == 0 and open(out).read() == first   # (the same again)

    # The voice tool's joined sets (groups: lines said as one, voice_curation.inc's next part and VOICE_PART; docs/ACTORS.md
    # "Groups"): wherever a group's parts follow one another in a script, ONE line stands for all of them. A first part said as a
    # line, a grunt, quiet or an enemy's sounds: every later part group_silent (its "group" the first's file, "group_part" 1, 2, ...), never a line of
    # its own; a first part kept: the later parts kept too. A later part is never put in another line's place, and group_silent
    # only ever follows the part before it. Across seeds and casts (each record swapped, the voice_plan_game cast; the ini's
    # Randomize Voice Lines on or off: the export plans as on either way) and, with RECVX_TEST_MODS (a mods folder whose import/
    # holds Umbrella Chronicles / Darkside Chronicles imports, e.g. a copy of the user's), with the imported models and lines.
    # A speaker drawn as an enemy (Cutscene Models "All models", a custom list with monsters) makes that enemy's sounds ONCE for
    # the set, filling all its parts' time: before 0.8.5 each part made its own (RM_0030 Steve's 1/43..47: five bursts of up to
    # three monster sounds); the casts below with enemies must have such sets (en: their count).
    inc = open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "src", "host", "voice_curation.inc")).read().split("#else")[0]
    nxt, part = {}, set()
    for disc, vid, fl, nx in re.findall(r"\{ (\d+), (\d+), -?\d+, (\d+), (0x[0-9A-F]+) \}", inc):
        if int(nx, 16) != 0xFFFF: nxt[(int(disc), int(vid))] = int(nx, 16)
        if int(fl) & 8: part.add((int(disc), int(vid)))
    heads = [k for k in nxt if k not in part]
    assert len(heads) >= 40 and all((k[0], v) in part for k, v in nxt.items()), (len(heads), "a next part not marked VOICE_PART")

    def groups(d, label, enemies=False):
        n, en, bad = 0, 0, []
        for s in d["scenes"]:
            L = s["lines"]
            for i, l in enumerate(L):
                k, r = (l["disc"], l["vid"]), l["repl"]
                if r["kind"] in ("line", "grunt") and (r["disc"], r["vid"]) in part: bad.append("%s %s: a later part %d/%d inserted on its own" % (s["room"], s["script"], r["disc"], r["vid"]))
                if r["kind"] == "group_silent" and not (i and k in part and nxt.get((L[i - 1]["disc"], L[i - 1]["vid"])) == l["vid"]):
                    bad.append("%s %s %d/%d: group_silent without the part before it" % (s["room"], s["script"], *k))
                if k not in heads: continue
                seq, c = [l], k
                while c in nxt and i + len(seq) < len(L) and (L[i + len(seq)]["disc"], L[i + len(seq)]["vid"]) == (c[0], nxt[c]):
                    seq.append(L[i + len(seq)]); c = (c[0], nxt[c])
                if len(seq) < 2: continue
                n += 1; en += r["kind"] == "enemy"
                want = "group_silent" if r["kind"] in ("line", "grunt", "quiet", "enemy") else "original"
                got = [(p["vid"], p["repl"]["kind"], p["group"], p["group_part"]) for p in seq]
                if l["group"] != l["vid"] or any(p[1] != want or p[2] != l["vid"] or p[3] != j + 1 for j, p in enumerate(got[1:])):
                    bad.append("%s %s: the joined set %s said as %s (one %s line wanted): %s" % (s["room"], s["script"], [p[0] for p in got], r["kind"], want, got))
        print("voice_plan: %s: %d joined sets (%d of them an enemy's sounds), %d wrong" % (label, n, en, len(bad)))
        for b in bad[:20]: print("  " + b)
        assert not bad and n >= 30 and (en >= 10 or not enemies), (label, n, en)

    groups(d, "seed 7, swapped")
    # (the cutscene cast of voice_plan_game: custom models, enemies too, Claire's look another's)
    GAME = ("cast_random = 1\ncast_models = 2\ncast_assign = 0\ncast_custom_set = 1\ncast_enemy_models = 2\nappear_per_char = 1\nappear_claire = 4095\n"
            "appear_chris = 1\n")
    tm = os.environ.get("RECVX_TEST_MODS")
    ALL = "cast_random = 1\ncast_models = 1\nvoice_random = 1\n"   # (Cutscene Models "All models", the other options as a fresh ini's)
    for seed, ini, mods, label in ([(s, "cast_random = 1\ncast_assign = 1\nvoice_random = %d\n" % v, None, "seed %d, swapped, voices %s" % (s, "on" if v else "off"))
                                     for s, v in ((70671, 1), (30576, 0))] +
                                   [(30576, ALL, None, "seed 30576, all models"), (7, ALL + "cast_assign = 1\n", None, "seed 7, all models per cutscene")] +
                                   [(s, GAME + "enemy_seed = %d\nvoice_random = 1\n" % s, None, "seed %d, the game test's cast" % s) for s in (70671, 11)] +
                                   ([(s, GAME + "enemy_seed = %d\nvoice_random = 1\ncast_imports = 1\n" % s, tm, "seed %d, imports" % s) for s in (30576, 44)] if tm else [])):
        assert run(tmp, iso, seed, out, ini, mods) == 0, label
        groups(json.load(open(out)), label, "all models" in label)
    if not tm: print("voice_plan: no RECVX_TEST_MODS, the joined sets not checked with imports")
print("voice_plan: ok")
