#!/usr/bin/env python3
"""ctest biorand_tool: the standalone generator recvx-biorand (pc/biorand/tool/main.cpp).
 - usage errors exit 2; an unreadable config 3; a disc image that is not there 4, with the failure's
   generation.log in RUNS/failed-<id>/;
 - with RECVX_ISO (the user's disc, read only): a run (mod.ini, run.json, generation.log and the room files its items
   changed; ctest biorand_disc reads them back), "already generated" the second time, made again when it is damaged,
   every randomized item in its spoiler.
Usage: test_biorand_tool.py TOOL WORK_DIR [EMULATOR...]"""
import json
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
            # every randomized item is in the spoiler, at the place its decision names (door rando takes rooms out: a slot
            # two rooms share is named after the one that stays)
            with open(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "cvx_map.json")) as f:
                rmap = json.load(f)["rooms"]
            spoiler = open(os.path.join(folder, "spoiler.txt")).read()
            made = {k: v for k, v in json.load(open(os.path.join(folder, "run.json")))["decisions"].items()
                    if k.startswith("items/") and isinstance(v, dict) and "item" in v and "keep" not in v}
            missing = []
            for k in made:
                _, room, slot = k.split("/")
                spots = [f"{e.get('rdts', [room])[0]}:{e['id']}" for e in rmap[room]["items"]
                         if slot in (str(e.get("itFlg")), f"g{e.get('globalId')}")]
                if not any(f"Replaced {x} [" in spoiler for x in spots):
                    missing.append(k)
            check(len(made) > 100 and not missing, f"{len(made)} items randomized, not in the spoiler: {missing}")
            # a run that lost a room file, or part of one, is made again
            for damage in (os.remove, lambda f: open(f, "wb").close()):
                room = os.path.join(folder, rooms[0])
                size = os.path.getsize(room)
                damage(room)
                code, out = run("--iso", iso, "--seed", "4242", "--config", cfg, "--out", runs)
                check(code == 0 and "already generated" not in out and os.path.getsize(room) == size, f"a damaged run: exit {code}: {out}")
    else:
        print("(RECVX_ISO not set: the disc's run skipped)")
    shutil.rmtree(work, ignore_errors=True)
    print("FAIL" if fails else "ok")
    return 1 if fails else 0


if __name__ == "__main__":
    sys.exit(main())
