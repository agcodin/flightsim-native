#!/usr/bin/env python3
"""
Runs the game's headless checks one after another and writes a pass or fail report.

    python3 tools/suite.py                 # every case
    python3 tools/suite.py land rto        # only these
    python3 tools/suite.py --list
    python3 tools/suite.py --fast          # no frame cap and no rests, for when heat doesn't matter
    python3 tools/suite.py --jobs=3        # three cases at a time, each with its own log (needs about 4 GB each)

Each case starts the game offscreen (most of them with -NullRHI, so the GPU stays idle), waits for
it to quit or for its time limit, then checks the log. The report goes to Game/Saved/Suite/report.md,
with each case's log beside it. Runs are capped at 30 fps and the suite rests 20 s between them, so
a long run doesn't heat the laptop more than it needs to.
"""
import os
import re
import subprocess
import sys
import threading
import time
from concurrent.futures import ThreadPoolExecutor

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EDITOR = "/Users/Shared/Epic Games/UE_5.8/Engine/Binaries/Mac/UnrealEditor-Cmd"
PROJECT = os.path.join(ROOT, "Game", "FlightSim.uproject")
OUT = os.path.join(ROOT, "Game", "Saved", "Suite")
SHOTS = os.path.join(ROOT, "Game", "Saved", "Screenshots", "MacEditor")
REST_S = 20
FAST = "--fast" in sys.argv
if FAST:
    sys.argv.remove("--fast")
    REST_S = 0
JOBS = next((max(1, int(a.split("=")[1])) for a in sys.argv if a.startswith("--jobs=")), 1)


def last(log, pattern):
    found = re.findall(pattern, log)
    return found[-1] if found else None


def num(text, key):
    m = re.search(key + r"\s*=?\s*([-+]?\d+(?:\.\d+)?)", text or "")
    return float(m.group(1)) if m else None


# Each check takes the log text and returns (passed, detail).
def check_takeoff(log):
    t = last(log, r"TEST t=.*")
    agl = num(t, "AGL")
    return agl is not None and agl > 500, f"last AGL {agl} ft"


def check_rto(log):
    m = re.search(r"RTO stopped ([\d.]+) s after the abort, (\d+) m from brake release", log)
    return bool(m) and int(m.group(2)) < 1600, m.group(0) if m else "no RTO line"


def check_land(log):
    td = last(log, r"TOUCHDOWN t=.*")
    ld = last(log, r"LANDED t=.*")
    sink = num(td, "sink")
    return bool(ld) and sink is not None and sink < 600, f"{td or 'no touchdown'} | {ld or 'not stopped'}"


def check_autopilot(log):
    ap = last(log, r"AP t=.*")
    m = re.search(r"alt (\d+)/(\d+) ft IAS (\d+)/(\d+)", ap or "")
    ok = bool(m) and abs(int(m.group(1)) - int(m.group(2))) < 150 and abs(int(m.group(3)) - int(m.group(4))) < 15
    return ok, ap or "no AP line"


def check_pushback(log):
    p = last(log, r"PUSH t=.*")
    moved = num(p, "moved")
    return moved is not None and moved > 30, p or "no PUSH line"


def check_taxi(log):
    t = last(log, r"TAXI t=.*")
    return bool(t), t or "no TAXI line"


def check_cold(log):
    s = last(log, r"ColdStart: .*run \d/\d.*")
    return bool(s) and "run 1/1" in s, s or "no ColdStart line"


def check_metar(log):
    n = len(re.findall(r"METAR", log))
    return n >= 7, f"{n} METAR lines"


def grep_check(pattern, what):
    def check(log):
        m = re.search(pattern, log)
        return bool(m), m.group(0)[:200] if m else f"no {what}"
    return check


CASES = [
    # name, seconds, flags, check
    ("takeoff", 160, "-NullRHI -FlightTest -FlightTestSeconds=90", check_takeoff),
    ("rto", 160, "-NullRHI -FlightTest -FlightTestRTO -FlightTestSeconds=80", check_rto),
    ("land", 260, "-NullRHI -FlightTest -Approach=5 -FlightTestSeconds=200", check_land),
    ("autopilot", 330, "-NullRHI -FlightTest -FlightTestAutopilot -FlightTestSeconds=260", check_autopilot),
    ("pushback", 170, "-NullRHI -FlightTest -FlightTestPushback -Gate=B12 -FlightTestSeconds=80", check_pushback),
    ("taxi", 150, "-NullRHI -FlightTest -FlightTestTaxi -FlightTestSeconds=60", check_taxi),
    ("land737", 260, "-NullRHI -FlightTest -Aircraft=737 -Approach=5 -FlightTestSeconds=200", check_land),
    ("takeoffA320", 160, "-NullRHI -FlightTest -Aircraft=A320 -FlightTestSeconds=75", check_takeoff),
    ("landA320", 260, "-NullRHI -FlightTest -Aircraft=A320 -Approach=5 -FlightTestSeconds=200", check_land),
    ("landC172", 260, "-NullRHI -FlightTest -Aircraft=C172 -Approach=3 -ApproachSpeed=70 -FlightTestSeconds=200", check_land),
    ("coldstart", 400, "-NullRHI -FlightTest -FlightTestColdStart -ColdDark -Gate=B12 -FlightTestSeconds=330", check_cold),
    ("metar", 90, "-NullRHI -MetarTest -FlightTest -FlightTestSeconds=20", check_metar),
    ("standin", 150, "-NullRHI -Airport=KATL -Gate=B10 -OverpassOfflineFor=99999 -FlightTest -FlightTestParked -FlightTestSeconds=60",
     grep_check(r"KATL: \d+ taxiways, aprons and buildings and \d+ stands from the vector tiles", "vector stand-in")),
    ("grass", 120, "-NullRHI -Aircraft=C172 -Airport=KN51 -Runway=13 -FlightTest -FlightTestParked -FlightTestSeconds=40",
     grep_check(r"KN51: \d+ white", "airport lights line")),
    ("door", 120, "-Airport=KATL -Gate=B10 -OverpassOfflineFor=99999 -LowerPage=DOOR -Cockpit -FlightTest -FlightTestParked -FlightTestSeconds=50",
     grep_check(r"DOOR page: open ENTRY 1L", "open 1L")),
    ("rtowet", 160, "-NullRHI -FlightTest -FlightTestRTO -FlightTestSeconds=80 -RunwayCondition=wet",
     grep_check(r"RTO stopped [\d.]+ s after the abort, 1[2-7]\d\d m from brake release", "longer wet stop")),
    ("rain", 160, "-NullRHI -FlightTest -Cockpit -Precip=+RA -Wipers=HIGH -FlightTestSeconds=60",
     grep_check(r"RAIN: ([1-9]|[1-9]\d) drops on the windshield at [12]\d\d kt, wipers HIGH", "rain kept clear by the wipers")),
    ("checklist", 160, "-NullRHI -FlightTest -FlightTestSeconds=90",
     grep_check(r"CHECKLIST AFTER TAKEOFF open items", "after take-off checklist")),
    ("overhead737", 160, "-NullRHI -FlightTest -Aircraft=737 -SwitchOff=GEN_1,GEN_2,APU_GEN -FlightTestSeconds=30",
     grep_check(r"\[ELEC GEN OFF L\] \[ELEC GEN OFF R\]", "737 generator cautions from its overhead")),
    ("contrail", 220, "-NullRHI -FlightTest -TcasTest -ContrailFt=0 -FlightTestSeconds=130",
     grep_check(r"Contrail: \w+, \d+ puffs, [\d.]+ km long", "contrail")),
    ("debrief", 260, "-NullRHI -FlightTest -Aircraft=737 -Approach=5 -FlightTestSeconds=150",
     grep_check(r"Debrief: Landing score \d+ of 100, grade [A-F]", "landing score")),
    ("tcas", 260, "-NullRHI -FlightTest -TcasTest -FlightTestSeconds=200",
     grep_check(r"TCAS RA: (CLIMB|DESCEND)", "resolution advisory")),
    ("windshear", 280, "-NullRHI -FlightTest -Aircraft=737 -Approach=8 -Windshear -FlightTestSeconds=220",
     grep_check(r"WINDSHEAR warning at \d+ ft", "windshear warning")),
]

# Lines that fail any case.
BAD = [r"Fatal error", r"Assertion failed", r"Ensure condition failed", r"Unhandled Exception"]


# Cesium's tile cache is one database for every running game, and two games opening it at once crash
# one of them, so a parallel run lets each game open it before the next one starts.
LAUNCH = threading.Lock()


def wait_for_cache(p, path):
    for _ in range(120):
        if p.poll() is not None:
            return
        if os.path.exists(path) and "Caching Cesium requests" in open(path, errors="ignore").read():
            time.sleep(3)
            return
        time.sleep(0.5)


def run(name, seconds, flags, check):
    path = os.path.join(OUT, name + ".log")
    if os.path.exists(path):
        os.remove(path)
    args = [EDITOR, PROJECT, "/Game/Maps/KSFO", "-game", "-RenderOffscreen", "-ResX=1280", "-ResY=720",
            "-unattended", "-nosplash", "-nosound", "-NoRadioCalls", "-NoTraffic", "-abslog=" + path] + ([] if FAST else ["-ExecCmds=t.MaxFPS 30"]) + flags.split()
    with open(os.devnull, "w") as null:
        with LAUNCH:
            start = time.time()
            p = subprocess.Popen(args, stdout=null, stderr=null)
            if JOBS > 1:
                wait_for_cache(p, path)
        try:
            p.wait(timeout=seconds)
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
    took = time.time() - start
    log = open(path, errors="ignore").read() if os.path.exists(path) else ""
    bad = next((b for b in BAD if re.search(b, log)), None)
    ok, detail = check(log) if log else (False, "no log")
    if bad:
        ok, detail = False, f"log has '{bad}'. " + detail
    return ok, detail, took


def main():
    if "--list" in sys.argv:
        for c in CASES:
            print(f"{c[0]:12} {c[2]}")
        return
    want = [a for a in sys.argv[1:] if not a.startswith("-")]
    cases = [c for c in CASES if not want or c[0] in want]
    os.makedirs(OUT, exist_ok=True)

    def one(case):
        name = case[0]
        ok, detail, took = run(*case)
        print(f"{'PASS' if ok else 'FAIL'} {name:12} {took:4.0f} s  {detail}", flush=True)
        if case is not cases[-1]:
            time.sleep(REST_S)
        return name, ok, detail, took

    with ThreadPoolExecutor(JOBS) as pool:
        rows = list(pool.map(one, cases))
    commit = subprocess.run(["git", "-C", ROOT, "log", "--oneline", "-1"], capture_output=True, text=True).stdout.strip()
    with open(os.path.join(OUT, "report.md"), "w") as f:
        f.write(f"# Suite report\n\n{time.strftime('%Y-%m-%d %H:%M')}, at {commit}\n\n")
        f.write(f"{sum(r[1] for r in rows)} of {len(rows)} passed.\n\n| Case | Result | Time | Detail |\n|---|---|---|---|\n")
        for name, ok, detail, took in rows:
            f.write(f"| {name} | {'pass' if ok else '**FAIL**'} | {took:.0f} s | {detail.replace('|', '/')} |\n")
    sys.exit(0 if all(r[1] for r in rows) else 1)


if __name__ == "__main__":
    main()
