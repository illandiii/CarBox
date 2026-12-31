"""Runs the app against a small simulated game. Needs luau.exe (github.com/luau-lang/luau).

    python tests/run.py <luau.exe> [--pages pages.jsonl] [--car <folder>]

Every test file runs in a process of its own, all at the same time. The app has no cars of its
own, so the Cadillac's package plays with it: `cadillac(w)` starts it next to `app(w)`.
"""
import re
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SCRIPTS = ROOT / "package/carbox/scripts"
CARS = [ROOT.parent / "VehicleAddons/cadvsr23/mod", ROOT / "mods/vehicles/Cadillac-V-Series-R/cadvsr23/mod"]
if "--car" in sys.argv:
    CARS = [Path(sys.argv[sys.argv.index("--car") + 1])]
CAR = next((p for p in CARS if p.is_dir()), CARS[-1]) / "scripts"


def package(name, main, modules):
    """A package as one function, every module inside it, new for each simulated game."""
    out = [f"local function {name}(w)", "local vise,math=w.api,w.math", "local require", "local source,made={},{}"]
    for f in modules:
        text = f.read_text(encoding="utf-8")
        if f.stem == "core":
            # Release builds ship Core.debug=false and Core.testing=false; enable trace logs in the test harness.
            assert re.search(r"Core\.debug=(?:true|false)", text)
            assert re.search(r"Core\.testing=(?:true|false)", text)
            text = re.sub(r"Core\.debug=(?:true|false)", "Core.debug=true", text, count=1)
            text = re.sub(r"Core\.testing=(?:true|false)", "Core.testing=w.testing==true", text, count=1)
        if f.stem == "card":
            # A test can take colours away from the car's card.
            text = "local card=(function()\n" + text + "\nend)()\nif w.without then card.without=w.without end\nif w.testing and card.testPrice==nil then card.testPrice=0 end\nreturn card"
        out += [f'source["@/{f.stem}"]=function()', text, "end"]
    return out + ["require=function(n) if made[n]==nil then made[n]=assert(source[n],n)() end return made[n] end",
                  "do", main.read_text(encoding="utf-8"), "end", "end"]


def bundle():
    out = package("app", SCRIPTS / "main.luau", sorted((SCRIPTS / "lib").glob("*.luau")))
    out += package("cadillac", CAR / "main.luau", [SCRIPTS / f"lib/{n}.luau" for n in ("core", "words", "cards")]
                   + [ROOT / "kit/livery.luau", CAR / "lib/card.luau"])
    # The example from the documentation has to work as well.
    out += ["local function example(w)", "local vise=w.api",
            (ROOT / "examples/my-car/scripts/main.luau").read_text(encoding="utf-8"), "end"]
    return "\n".join(out) + "\n"


def run(luau, test, folder):
    code = (ROOT / "tests/world.luau").read_text(encoding="utf-8") + bundle() + test.read_text(encoding="utf-8")
    f = Path(folder) / test.name
    f.write_text(code + '\nprint("ALL\\t"..checks)\n', encoding="utf-8")
    return subprocess.run([luau, f], capture_output=True, text=True, encoding="utf-8")


if __name__ == "__main__":
    luau = Path(sys.argv[1]).resolve()
    tests = sorted((ROOT / "tests").glob("*.test.luau"))
    pages, bad = [], False
    with tempfile.TemporaryDirectory() as d, ThreadPoolExecutor() as pool:
        for test, r in zip(tests, pool.map(lambda t: run(luau, t, d), tests)):
            pages += re.findall(r"^PAGE\t(.*)$", r.stdout, re.M)
            total = re.search(r"^ALL\t(\d+)", r.stdout, re.M)
            if r.returncode or not total:
                bad = True
                lines = [x for x in r.stdout.splitlines() if not x.startswith("PAGE")]
                print(test.name, "FAILED\n", "\n".join(lines[-45:]), "\n", r.stderr[-1500:])
            else:
                print(f"{test.name}: {total[1]} passed")
    if "--pages" in sys.argv:
        Path(sys.argv[sys.argv.index("--pages") + 1]).write_text("\n".join(pages) + "\n", encoding="utf-8")
        print(len(pages), "pages")
    sys.exit(bad)
