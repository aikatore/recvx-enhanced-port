#!/usr/bin/env python3
"""ctest biorand_tool: the standalone generator recvx-biorand (pc/biorand/tool/main.cpp).
 - usage errors exit 2; an unreadable config 3; a disc image that is not there 4, with the failure's
   generation.log in RUNS/failed-<id>/;
 - with RECVX_ISO (the user's disc, read only): a run (mod.ini, run.json, generation.log and the room files its items
   changed; ctest biorand_disc reads them back), "already generated" the second time.
Usage: test_biorand_tool.py TOOL WORK_DIR [EMULATOR...]"""
import os
import shutil
import subprocess
import sys


def main():
    tool, work, emu = sys.argv[1], sys.argv[2], sys.argv[3:]
    shutil.rmtree(work, ignore_errors=True)
    os.makedirs(work)
    runs = os.path.join(work, "runs")
    fails = 0

    def run(*args):
        p = subprocess.run(emu + [tool] + list(args), capture_output=True, text=True, timeout=240)
        return p.returncode, p.stdout + p.stderr

    def check(cond, what):
        nonlocal fails
        if not cond:
            fails += 1
            print("FAIL", what)

    code, out = run()
    check(code == 2, f"no arguments: exit {code}")
    code, out = run("--iso", "x.iso", "--seed", "-1", "--out", runs)
    check(code == 2, f"a negative seed: exit {code}")
    code, out = run("--iso", "x.iso", "--seed", "1", "--config", os.path.join(work, "missing.json"), "--out", runs)
    check(code == 3, f"a missing config: exit {code}")
    code, out = run("--iso", os.path.join(work, "missing.iso"), "--seed", "1", "--out", runs)
    check(code == 4 and "NTSC-U" in out, f"a missing disc image: exit {code}: {out}")
    failed = [d for d in os.listdir(runs)] if os.path.isdir(runs) else []
    check(len(failed) == 1 and failed[0].startswith("failed-"), f"the failure's folder: {failed}")
    if failed:
        log = open(os.path.join(runs, failed[0], "generation.log"), encoding="utf-8").read()
        check("result: failed: This is not the NTSC-U disc" in log and "time: all" in log, "the failure's log")

    iso = os.environ.get("RECVX_ISO")
    if iso and os.path.isfile(iso):
        cfg = os.path.join(work, "cfg.json")
        open(cfg, "w").write('{"doors/random": true, // a comment\n}')
        code, out = run("--iso", iso, "--seed", "4242", "--config", cfg, "--out", runs)
        folder = out.strip().split("\n")[-1]
        check(code == 0 and os.path.isdir(folder), f"the disc's run: exit {code}: {out}")
        if code == 0:
            names = sorted(os.listdir(folder))
            rooms = [n for n in names if n.startswith("RM_") and n.endswith(".RDX")]
            check(sorted(set(names) - set(rooms)) == ["generation.log", "hints.html", "mod.ini", "run.json", "spoiler.txt"] and "RM_0000.RDX" in rooms and len(rooms) > 50,
                  f"the run's files: {names}")
            ini = open(os.path.join(folder, "mod.ini")).read()
            check("disc = SLUS-20184 " in ini and "seed = 4242" in ini, "mod.ini")
            log = open(os.path.join(folder, "generation.log")).read()
            check("disc: SLUS_201.84" in log and "result: ok" in log and f"room files: {len(rooms)} changed" in log, "the log")
            code, out = run("--iso", iso, "--seed", "4242", "--config", cfg, "--out", runs)
            check(code == 0 and "already generated" in out, f"again: exit {code}: {out}")
    else:
        print("(RECVX_ISO not set: the disc's run skipped)")
    shutil.rmtree(work, ignore_errors=True)
    print("FAIL" if fails else "ok")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
