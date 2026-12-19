"""Check Bistro lighting toggles, filtered probe reuse and scene-independent BRDF integration."""

from pathlib import Path
import re
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window
from PerformanceTuning import environment


def toggle(data, wait, press):
    if "Bistro IBL unavailable" in data:
        keys = ("B", "B")
    else:
        keys = ("R", "R", "R", "I", "I", "B", "B", 2)
    if "Bistro SSR on |" in data:
        keys += ("T", "T", "N", "N")
    keys += ("G", "G", "G", "Y", "Y", "X", "X", "F", "F")
    for count, key in enumerate(keys, 2):
        press(key)
        wait(" | 600 frames ", count)


def main():
    with tempfile.TemporaryDirectory(prefix="BistroLighting") as folder:
        log = run_window(sys.argv[1], Path(folder), environment("performance"), toggle)

    modes = re.findall(r"Bistro lighting model (\w+) \| (\d+) probe levels", log)
    # Spatial SSR adds a full-screen triangle. Only scene geometry must stay identical.
    counts = re.findall(r"Bistro culling .*? \| (\d+) scene triangles", log)
    bakes = re.findall(r"Bistro IBL (on|off) \| convolutions (\d+) \| LUT builds (\d+)", log)
    captures = re.findall(r"Bistro probes (\w+) \| local captures (\d+)", log)
    if "Bistro IBL unavailable" in log:
        expected = ["pbr", "legacy", "pbr"]
        history = [("off", "0", "0")] * 3
        probes = [("global", "0")] * 3
    else:
        expected = ["pbr"] * 6 + ["legacy", "pbr", "pbr"]
        # R and I keep cached maps. B invalidates captures but not the LUT. F2 reuses everything.
        history = [("on", "1", "1")] * 4 + [("off", "1", "1"), ("on", "1", "1"),
                                              ("off", "1", "1"), ("on", "2", "1"), ("on", "2", "1")]
        probes = [("corrected", "2"), ("global", "2"), ("local", "2"), ("corrected", "2"),
                  ("global", "2"), ("corrected", "2"), ("global", "2"), ("corrected", "4"),
                  ("corrected", "4")]
    reflections = re.findall(r"Bistro SSR (on|off|mask) ", log)
    available = "Bistro SSR unavailable" not in log and "Bistro IBL unavailable" not in log
    states = [state if available else "off" for state, _, _ in history]
    if available:
        expected += ["pbr"] * 4
        history += [history[-1]] * 4
        probes += [probes[-1]] * 4
        states += ["off", "on", "on", "on"]
    temporal = re.findall(r"Bistro temporal SSR (on|off) \| frames since cut (\d+)", log)
    expected_temporal = states[:-2] + ["off", "on"] if available else states.copy()
    ao = re.findall(r"Bistro AO (\w+) \| frames since cut (\d+)", log)
    contacts = re.findall(r"Bistro contacts (\w+) ", log)
    pbr = ["on" if m == "pbr" else "off" for m in expected]
    volumes = re.findall(r"Bistro volumetrics (\w+) ", log)
    expected_volumes = pbr + ["on"] * 7 + ["off", "on"]
    if volumes != expected_volumes:
        raise RuntimeError(f"Expected volumetrics {expected_volumes}, got {volumes}")
    expected_contacts = pbr + ["on"] * 5 + ["off", "on", "on", "on"]
    if contacts != expected_contacts:
        raise RuntimeError(f"Expected contact shadows {expected_contacts}, got {contacts}")
    expected_ao = ["temporal" if m == "pbr" else "ssao" for m in expected] + ["ssao", "gtao"] + ["temporal"] * 7
    if [mode for mode, _ in ao] != expected_ao:
        raise RuntimeError(f"Expected AO {expected_ao}, got {ao}")
    for mode, frames in ao:
        valid = 150 <= int(frames) <= 153 if mode == "temporal" else int(frames) == 0
        if not valid:
            raise RuntimeError(f"Unexpected AO history after the last camera cut: {ao}")
    aa = re.findall(r"Bistro AA (\w+) \| frames since cut (\d+)", log)
    expected_aa = ["taa"] * (len(expected_ao) - 6) + ["fxaa"] + ["taa"] * 5
    motion = re.findall(r"Bistro motion vectors (on|off) \| view (on|off) \| sphere (on|off)", log)
    # FXAA also needs velocity for motion blur. TAA stays enabled on the Legacy detour.
    expected_motion = [("on", "off", "off") for _ in expected_aa]
    if motion != expected_motion:
        raise RuntimeError(f"Unexpected motion vector modes: {motion}")
    if [mode for mode, _ in aa] != expected_aa:
        raise RuntimeError(f"Expected AA {expected_aa}, got {aa}")
    for mode, frames in aa:
        valid = 150 <= int(frames) <= 153 if mode == "taa" else int(frames) == 0
        if not valid:
            raise RuntimeError(f"Unexpected TAA history after the last camera cut: {aa}")
    # Repeating the tour with different AO and AA must not rebake lighting or change scene geometry.
    for values in (expected, history, probes, states, expected_temporal):
        values.extend([values[-1]] * 9)
    if [mode for mode, _ in temporal] != expected_temporal:
        raise RuntimeError(f"Expected temporal SSR {expected_temporal}, got {temporal}")
    for mode, frames in temporal:
        # The last shot occupies one quarter of the 600-frame tour, plus pending frames.
        valid = 150 <= int(frames) <= 153 if mode == "on" else int(frames) == 0
        if not valid:
            raise RuntimeError(f"Unexpected SSR history after the last camera cut: {temporal}")
    if reflections != states:
        raise RuntimeError(f"Expected SSR {states}, got {reflections}")
    if ([mode for mode, _ in modes] != expected or bakes != history or captures != probes or
            len({levels for _, levels in modes}) != 1 or modes[0][1] not in ("1", "10") or
            len(counts) != len(expected) or len(set(counts)) != 1 or int(counts[0]) == 0):
        raise RuntimeError(f"Unexpected lighting tours {modes}, IBL {bakes}, probes {captures}, counts {counts}")
    # Camera restarts, changing IBL mode and returning from Legacy reuse the same sky table.
    skies = re.findall(r"Bistro sky (\w+) \| LUT builds (\d+)", log)
    if skies != [("physical" if mode == "pbr" else "classic", "1") for mode in expected]:
        raise RuntimeError(f"Unexpected sky modes or rebakes {skies}")
    local = re.findall(r"Bistro local shadows (\w+) \| atlas (\d+x\d+) \| builds (\d+)", log)
    if local != [("on" if mode == "pbr" else "off", "1536x1536", "1") for mode in expected]:
        raise RuntimeError(f"Unexpected lamp shadow mode or rebake {local}")
    csm = re.findall(r"Bistro CSM (\w+) \| atlas (\d+x\d+) \| updates (\d+) (\d+)", log)
    available_csm = "Bistro CSM atlas unavailable" not in log
    if [row[0] for row in csm] != ["on" if mode == "pbr" and available_csm else "off" for mode in expected]:
        raise RuntimeError(f"Unexpected cascade modes {csm}")
    for mode, atlas, near, mid in csm:
        if mode == "on" and (atlas != "6144x4096" or not 0 < int(near) < 600 or not 0 < int(mid) < 600):
            raise RuntimeError(f"Expected cached cascades: {csm}")
        if mode == "off" and (near != "0" or mid != "0"):
            raise RuntimeError(f"Inactive cascades were updated: {csm}")
    shadows = re.findall(r"Bistro shadows (\w+) \|", log)
    if shadows != ["pcss" if mode == "pbr" else "pcf" for mode in expected]:
        raise RuntimeError(f"Unexpected sun shadows {shadows}")
    gi = re.findall(r"Bistro SSGI (\w+) \| frames since cut (\d+)", log)
    if [mode for mode, _ in gi] != ["temporal" if mode == "pbr" else "off" for mode in expected]:
        raise RuntimeError(f"Unexpected SSGI modes {gi}")
    for mode, frames in gi:
        valid = 150 <= int(frames) <= 153 if mode == "temporal" else int(frames) == 0
        if not valid:
            raise RuntimeError(f"Unexpected SSGI history after the last camera cut: {gi}")
    blur = re.findall(r"Bistro motion blur (\w+) ", log)
    if blur != ["cinema" if mode == "pbr" else "off" for mode in expected]:
        raise RuntimeError(f"Unexpected motion blur modes {blur}")
    focus = re.findall(r"Bistro DOF (\w+) ", log)
    if focus != ["tour" if mode == "pbr" else "off" for mode in expected]:
        raise RuntimeError(f"Unexpected depth of field modes {focus}")
    # Switching cameras, exposure-independent effects and lighting must preserve the display LUT.
    if "Bistro grading unavailable" not in log:
        grades = re.findall(r"Bistro grade (\w+) \| LUT builds (\d+)", log)
        if grades != [("cinema" if mode == "pbr" else "off", "1") for mode in expected]:
            raise RuntimeError(f"Unexpected grading or LUT rebuilds {grades}")
    print(modes, bakes, captures, counts, reflections, ao, aa)


if __name__ == "__main__":
    main()
