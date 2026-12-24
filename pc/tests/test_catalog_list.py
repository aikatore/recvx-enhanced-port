# ctest catalog_list: the model catalog's export (recvx-model-catalog, docs/MODEL_CATALOG.md).
# - the frozen list tests/model_catalog.txt: every number, ID and disc key in it is still in the table, unchanged; rows after them are
#   allowed, with CATALOG_VERSION one higher than the list's
# - every model the importers' tables have (uc.c, dsc.c, dc.c, ob2.c's survivors) has a row, with the same person's name
# - the JSON parses and its references hold
# - with RECVX_TEST_MODS (a mods folder with imports): every usable model of its manifests has a row
import json, os, re, subprocess, sys
pc = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..")
tool = sys.argv[1:]
run = lambda *a: subprocess.run(tool + list(a), capture_output=True, text=True, check=True).stdout
fails = []
def check(ok, what):
    if not ok: fails.append(what)

head, *rows = run("--list").split("\n")[:-1]
fhead, *frozen = open(os.path.join(pc, "tests", "model_catalog.txt")).read().split("\n")[:-1]
num = lambda h: [int(x) for x in re.fullmatch(r"version (\d+) models (\d+)", h).groups()]
check(rows[:len(frozen)] == frozen, "a released number, ID or key changed or is gone: " +
      str([(a, b) for a, b in zip(frozen, rows + [None] * len(frozen)) if a != b][:5]))
check(num(fhead)[1] == len(frozen) and num(head)[1] == len(rows), "the counts")
check(num(head)[0] == num(fhead)[0] + (len(rows) > len(frozen)), "CATALOG_VERSION: one higher than tests/model_catalog.txt's exactly when there are new rows")

j = json.loads(run())
by_key = {r.split()[2]: j["models"][i] for i, r in enumerate(rows)}
chars, sources = {c["id"]: c for c in j["characters"]}, {s["id"] for s in j["sources"]}
check([m["id"] for m in j["models"]] == [r.split()[1] for r in rows], "the JSON's models")
check(len({m["name"] + "|" + m["source"] for m in j["models"]}) == len(rows), "two models of a game with one name")
for m in j["models"]:
    check(m["character"] in chars and m["source"] in sources and m["id"].startswith(m["source"] + "/") and m["tags"], m["id"])
    check("sameAs" not in m or m["sameAs"] in {x["id"] for x in j["models"] if "sameAs" not in x}, m["id"] + ": sameAs")

RENAMED = {"umbrella/EZ01": "Crimson Head", "darkside/EZ01": "Crimson Head",   # the catalog says more than the importer's table
           "darkside/EGF1": "William Birkin", "darkside/EGF2": "William Birkin", "darkside/EGF3": "William Birkin"}
def table(name, start):   # an importer's own table: (id, name)
    t = open(os.path.join(pc, "src", "import", name), encoding="utf-8").read()
    t = t[t.index(start):]
    t = re.sub(r"/\*.*?\*/", "", t[:t.index("\n};")], flags=re.S)
    return re.findall(r'\{ ("\w+"|DC_PART_ID), "([^"]+)"', t), t.count("{") - 1
for src, name, start, least in (("umbrella", "uc.c", "UcChar players[]", 62), ("darkside", "dsc.c", "UcChar chars[]", 71), ("dreamcast", "dc.c", "struct DcModel {", 3)):
    got, braces = table(name, start)
    check(len(got) >= least and len(got) == braces - (src == "dreamcast"), "%s: its table is read as %d models" % (name, len(got)))
    for i, who in got:
        i = "STEVE_PLAYER" if i == "DC_PART_ID" else i.strip('"')
        who = RENAMED.get(src + "/" + i, who)
        m = by_key.get(src + "/" + i)
        check(m and chars[m["character"]]["name"].startswith(who), "%s/%s %s: no row, or another name" % (src, i, who))
t = open(os.path.join(pc, "src", "import", "ob2.c")).read()
cast = re.findall(r'"([^"]+)"', re.search(r"cast\[8\] = \{(.*?)\}", t, re.S).group(1))
for i, who in enumerate(cast):
    for c in range(3 if i < 5 else 5):
        m = by_key.get("outbreak2/P%02d_%02d" % (i, c))
        check(m and chars[m["character"]]["name"] == who, "outbreak2/P%02d_%02d %s" % (i, c, who))

mods, n = os.environ.get("RECVX_TEST_MODS"), 0
for src in sorted(sources) if mods else []:
    p = os.path.join(mods, "import", src, "manifest.txt")
    for l in open(p, encoding="utf-8") if os.path.exists(p) else []:
        f = l.rstrip("\n").split("|")
        if f[0] == "item" and f[10] != "0":
            n += 1
            check(src + "/" + f[1] in by_key, "%s/%s (%s) is imported and has no row" % (src, f[1], f[2]))
print("\n".join("FAIL " + f for f in fails) or "catalog_list: ok, %d models, %d imported ones checked" % (len(rows), n))
sys.exit(bool(fails))
