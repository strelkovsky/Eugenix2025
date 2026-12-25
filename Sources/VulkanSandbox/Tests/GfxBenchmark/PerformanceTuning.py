"""Measure the Bistro performance preset and explicit submission:shading overrides on Windows."""

import argparse
import csv
import math
import os
from pathlib import Path
import re
import statistics
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroWindowTest import run_window


SUBMISSIONS = ("direct", "mdi", "compact", "bindless", "hiz", "temporal", "meshlets", "meshshader", "taskshader")
LIGHTING = ("forward", "deferred", "compute", "compute16")


def parse_case(value):
    if value == "performance":
        return value
    mode, _, shading = value.partition(":")
    if mode not in SUBMISSIONS or shading not in LIGHTING:
        raise argparse.ArgumentTypeError("Expected performance or submission:shading, e.g. meshshader:compute")
    return value


def environment(case, lighting=None, ibl=None, probes=None, ssr=None, temporal_ssr=None, ao=None, aa=None,
                contacts=None, volumetrics=None, sky=None, exposure=None, bloom=None, grade=None, dof=None,
                motion_blur=None, ssgi=None, shadows=None, csm=None, local_shadows=None, weather=None, clouds=None,
                god_rays=None, droplets=None, wind=None, shadow_cache=None, tsr=None, drs=None, stability=None,
                specular_aa=None, anisotropy=None, mip_bias=None, pom=None, pom_shadows=None):
    # Retain asset paths but isolate the comparison from previous experiments in this shell.
    paths = ("EUGENIX_BISTRO_DDS", "EUGENIX_BISTRO_GEOMETRY_DIR")
    env = {k: v for k, v in os.environ.items() if not k.startswith("EUGENIX_BISTRO_") or k in paths}
    env["EUGENIX_BISTRO_PROFILE"] = "performance"
    if lighting:
        env["EUGENIX_BISTRO_LIGHTING"] = lighting
    if ibl:
        env["EUGENIX_BISTRO_IBL"] = ibl
    if probes:
        env["EUGENIX_BISTRO_PROBES"] = probes
    if ssr:
        env["EUGENIX_BISTRO_SSR"] = ssr
    if temporal_ssr:
        env["EUGENIX_BISTRO_TEMPORAL_SSR"] = temporal_ssr
    if ao:
        env["EUGENIX_BISTRO_AO"] = ao
    if aa:
        env["EUGENIX_BISTRO_AA"] = aa
    if pom:
        env["EUGENIX_BISTRO_POM"] = pom
    if pom_shadows:
        env["EUGENIX_BISTRO_POM_SHADOWS"] = pom_shadows
    if anisotropy is not None:
        env["EUGENIX_BISTRO_ANISOTROPY"] = str(anisotropy)
    if mip_bias is not None:
        env["EUGENIX_BISTRO_MIP_BIAS"] = str(mip_bias)
    if specular_aa:
        env["EUGENIX_BISTRO_SPECULAR_AA"] = specular_aa
    if stability:
        env["EUGENIX_BISTRO_STABILITY"] = stability
    if drs:
        env["EUGENIX_BISTRO_DRS"] = str(drs)
    if tsr:
        env["EUGENIX_BISTRO_TSR"] = tsr
    if god_rays:
        env["EUGENIX_BISTRO_GOD_RAYS"] = god_rays
    if clouds:
        env["EUGENIX_BISTRO_CLOUDS"] = clouds
    if shadow_cache:
        env["EUGENIX_BISTRO_SHADOW_CACHE"] = shadow_cache
    if wind:
        env["EUGENIX_BISTRO_WIND"] = wind
    if droplets:
        env["EUGENIX_BISTRO_DROPLETS"] = droplets
    if weather:
        env["EUGENIX_BISTRO_WEATHER"] = weather
    if local_shadows:
        env["EUGENIX_BISTRO_LOCAL_SHADOWS"] = local_shadows
    if csm:
        env["EUGENIX_BISTRO_CSM"] = csm
    if shadows:
        env["EUGENIX_BISTRO_SHADOWS"] = shadows
    if contacts:
        env["EUGENIX_BISTRO_CONTACT_SHADOWS"] = contacts
    if volumetrics:
        env["EUGENIX_BISTRO_VOLUMETRICS"] = volumetrics
    if sky:
        env["EUGENIX_BISTRO_SKY"] = sky
    if exposure:
        env["EUGENIX_BISTRO_EXPOSURE"] = exposure
    if bloom:
        env["EUGENIX_BISTRO_BLOOM"] = bloom
    if ssgi:
        env["EUGENIX_BISTRO_SSGI"] = ssgi
    if motion_blur:
        env["EUGENIX_BISTRO_MOTION_BLUR"] = motion_blur
    if dof:
        env["EUGENIX_BISTRO_DOF"] = dof
    if grade:
        env["EUGENIX_BISTRO_GRADE"] = grade
    if case != "performance":
        env["EUGENIX_BISTRO_SUBMISSION"], env["EUGENIX_BISTRO_SHADING"] = case.split(":")
    return env


def extract(pattern, text):
    match = re.search(pattern, text)
    if not match:
        raise RuntimeError(f"Missing benchmark result {pattern}\n{text[-2200:]}")
    return match


def resolution_stats(tour, tsr, drs):
    resolution = extract(r"Bistro TSR (\d+)% \| render (\d+x\d+) \| output (\d+x\d+)", tour)
    scale = int(resolution[1])
    expected = "x".join(str((n * scale + 50) // 100) for n in (1920, 1080))
    if resolution.group(2, 3) != (expected, "1920x1080") or scale not in (100, 85, 75, 67):
        raise RuntimeError(f"Unexpected rendering resolution {resolution[0]}")
    values = dict(render_size=resolution[2], output_size=resolution[3], drs_fps=drs)
    if not drs:
        if scale != (100 if tsr == "off" else int(tsr)) or "Bistro DRS " in tour:
            raise RuntimeError(f"Unexpected fixed scale {resolution[0]}")
        return values

    stats = extract(r"Bistro DRS (\d+) FPS \| budget ([\d.]+) ms \| frames 100/85/75/67 "
                    r"(\d+) (\d+) (\d+) (\d+) \| changes (\d+) \| over budget (\d+)/(\d+)", tour)
    counts = list(map(int, stats.group(3, 4, 5, 6)))
    changes, over, timed = map(int, stats.group(7, 8, 9))
    if (int(stats[1]) != drs or abs(float(stats[2]) - 1000 / drs) > .00051 or
            sum(counts) != 600 or over > timed or timed != 600 or changes > 600 // 16 + 1):
        raise RuntimeError(f"Inconsistent DRS statistics {stats[0]}")
    values.update(drs_budget_ms=float(stats[2]), drs_changes=changes, drs_over_budget=over,
                  frames_100=counts[0], frames_85=counts[1], frames_75=counts[2], frames_67=counts[3])
    return values


def parse_log(log, case, warmup, runs, lighting, ibl, probes, ssr, temporal_ssr, ao, aa, contacts,
              volumetrics, sky, exposure, bloom, grade, dof, motion_blur, ssgi, shadows, csm, local_shadows, weather, clouds,
              god_rays, droplets, wind, shadow_cache, tsr="off", drs=None, stability="on",
              specular_aa=None, anisotropy=4, mip_bias="auto", pom=None, pom_shadows=None):
    header, *tours = log.split("Bistro camera run | tour")
    if "Bistro GPU passes: N/A" in log and " queries)" not in log:
        print("GPU timestamps unavailable")
        sys.exit(77)
    if "Bistro startup profile performance" not in header or len(tours) != warmup + runs:
        raise RuntimeError(f"Unexpected profile or tour count for {case}\n{log[-1800:]}")
    gpu = extract(r"\[Info\] GPU: (.+)", header)[1]
    maps = extract(r"Bistro textures full \| (.+?) \| 0 fallback \|", header)[1]
    heap = "heaps" if "Bistro descriptor heaps on" in header else "sets"
    if "Bistro packing full |" not in header:
        raise RuntimeError(f"Unexpected packing for {case}")
    rows = []
    for index, tour in enumerate(tours, 1):
        mode = extract(r"Bistro submission (\w+) \| ([\d.]+) camera calls", tour)
        shading = extract(r"Bistro shading (\w+) \|", tour)[1]
        actual = f"{mode[1]}:{shading}"
        if case != "performance" and actual != case:
            print(f"Skipping {case}, device selected {actual}", flush=True)
            return []
        actual_ibl = extract(r"Bistro IBL (on|off) ", tour)[1]
        if actual_ibl != ibl:
            print(f"Skipping {case}, requested IBL {ibl}, device selected {actual_ibl}", flush=True)
            return []
        actual_probes = extract(r"Bistro probes (global|local|corrected) ", tour)[1]
        if actual_probes != probes:
            raise RuntimeError(f"Expected {probes} probes, got {actual_probes}")
        actual_ssr = extract(r"Bistro SSR (on|off|mask) ", tour)[1]
        if ssr != actual_ssr:
            print(f"Skipping {case}, requested SSR {ssr}, device selected {actual_ssr}", flush=True)
            return []
        actual_temporal = extract(r"Bistro temporal SSR (on|off) ", tour)[1]
        if actual_temporal != temporal_ssr:
            raise RuntimeError(f"Expected temporal SSR {temporal_ssr}, got {actual_temporal}")
        actual_ao = extract(r"Bistro AO (ssao|gtao|temporal) ", tour)[1]
        if actual_ao != ao:
            raise RuntimeError(f"Expected AO {ao}, got {actual_ao}")
        actual_contacts = extract(r"Bistro contacts (on|off) ", tour)[1]
        if actual_contacts != contacts:
            raise RuntimeError(f"Expected contact shadows {contacts}, got {actual_contacts}")
        gi = extract(r"Bistro SSGI (off|spatial|temporal) \| frames since cut (\d+)", tour)
        if gi[1] != ssgi or (int(gi[2]) > 0) != (ssgi == "temporal"):
            raise RuntimeError(f"Expected SSGI {ssgi}, got {gi[1]} with {gi[2]} history frames")
        actual_blur = extract(r"Bistro motion blur (off|short|cinema|long) ", tour)[1]
        if actual_blur != motion_blur:
            raise RuntimeError(f"Expected motion blur {motion_blur}, got {actual_blur}")
        actual_dof = extract(r"Bistro DOF (off|tour|close|bokeh) ", tour)[1]
        if actual_dof != dof:
            raise RuntimeError(f"Expected DOF {dof}, got {actual_dof}")
        actual_grade = extract(r"Bistro grade (off|neutral|cinema|golden|noir) ", tour)[1]
        if actual_grade != grade:
            if "Bistro grading unavailable" in log:
                print(f"Skipping {case}, 3D LUT unavailable", flush=True)
                return []
            raise RuntimeError(f"Expected grade {grade}, got {actual_grade}")
        actual_bloom = extract(r"Bistro bloom (classic|advanced|lens) ", tour)[1]
        if actual_bloom != bloom:
            raise RuntimeError(f"Expected bloom {bloom}, got {actual_bloom}")
        actual_exposure = extract(r"Bistro exposure (manual|auto) ", tour)[1]
        if actual_exposure != exposure:
            raise RuntimeError(f"Expected exposure {exposure}, got {actual_exposure}")
        actual_sky = extract(r"Bistro sky (classic|physical|sunset|night) ", tour)[1]
        if actual_sky != sky:
            raise RuntimeError(f"Expected sky {sky}, got {actual_sky}")
        actual_volume = extract(r"Bistro volumetrics (on|off) ", tour)[1]
        if actual_volume != volumetrics:
            raise RuntimeError(f"Expected volumetrics {volumetrics}, got {actual_volume}")
        actual_aa = extract(r"Bistro AA (fxaa|taa) ", tour)[1]
        active = extract(r"Bistro temporal stability (on|off)", tour)[1]
        if active != (stability if aa == "taa" else "off"):
            raise RuntimeError(f"Unexpected temporal stability setting {active}")
        resolution = resolution_stats(tour, tsr, drs)
        relief = extract(r"Bistro POM (\w+) \| (\d+) height maps \| (\d+) bakes", tour)
        expected_pom = pom or ("on" if lighting == "pbr" else "off")
        if relief[1] != expected_pom or int(relief[2]) != int(relief[3]):
            raise RuntimeError(f"Unexpected parallax configuration: {relief[0]}")
        actual_shadows = extract(r"Bistro POM shadows (on|off)", tour)[1]
        expected_shadows = "off" if expected_pom == "off" else (pom_shadows or "on")
        if actual_shadows != expected_shadows:
            raise RuntimeError(f"Unexpected POM self-shadowing: {actual_shadows}")
        filtering = extract(r"Bistro filtering \| AF ([\d.]+)x requested (\d+) \| bias (\S+) effective ([-\d.]+)", tour)
        af, effective = float(filtering[1]), float(filtering[4])
        scale = int(extract(r"Bistro TSR (\d+)%", tour)[1])
        target = .5 * math.log2(scale / 100) if mip_bias == "auto" else float(mip_bias)
        if (int(filtering[2]) != anisotropy or filtering[3] != mip_bias or
                not 1 <= af <= anisotropy or abs(effective - target) > .0001):
            raise RuntimeError(f"Unexpected texture filtering {filtering[0]}")
        if af < anisotropy:
            print(f"Requested AF {anisotropy}x, device selected {af:g}x")
        actual_specular = extract(r"Bistro specular AA (off|classic|filtered)", tour)[1]
        expected = specular_aa or ("filtered" if lighting == "pbr" else "off")
        if actual_specular != expected:
            raise RuntimeError(f"Expected specular AA {expected}, got {actual_specular}")
        if actual_aa != aa:
            raise RuntimeError(f"Expected AA {aa}, got {actual_aa}")
        required = (f"Bistro lighting model {lighting} |", "Bistro camera LOD budget | 1 px", "Bistro LOD auto |",
                    f"Bistro shadows {shadows} |", "Bistro visibility tests | frustum on", "Bistro GPU passes (600 frames)")
        if not all(token in tour for token in required):
            raise RuntimeError(f"Unexpected scene settings or missing timestamps for {case}\n{tour}")
        frame = extract(r"Bistro 1920x1080 \| 600 frames [\d.]+ s \| ([\d.]+) FPS \| CPU record ([\d.]+) ms "
                        r"\| [\d.]+ draws \| (\d+) triangles \| GPU ([\d.]+) ms p95 ([\d.]+) ms "
                        r"p99 ([\d.]+) ms \(600 queries\)", tour)
        vram = extract(r"Bistro VRAM .*?resources ([\d.]+) \|", tour)
        passes = extract(r"Bistro GPU passes \(600 frames\)(.*)", tour)[1]
        timings = re.findall(r"\| ([^|]+?) ([\d.]+) ms", passes)
        for name in ("SSR depth", "SSR trace + resolve"):
            if (name in dict(timings)) != (ssr == "on"):
                raise RuntimeError(f"Unexpected {name} timing for SSR {ssr}")
        for name in ("SSR temporal", "SSR spatial"):
            if (name in dict(timings)) != (temporal_ssr == "on"):
                raise RuntimeError(f"Unexpected {name} timing for temporal SSR {temporal_ssr}")
        for name in ("SSGI trace", "SSGI filter", "SSGI resolve"):
            if (name in dict(timings)) != (ssgi != "off"):
                raise RuntimeError(f"Unexpected {name} timing for SSGI {ssgi}")
        ao_passes = {"GTAO horizons": ao != "ssao", "GTAO temporal": ao == "temporal",
                     "Atmosphere": ao != "ssao" and volumetrics == "off",
                     "SSAO + atmosphere": ao == "ssao" and volumetrics == "off",
                     "Volumetric lighting": ao != "ssao" and volumetrics == "on",
                     "SSAO + volumetric lighting": ao == "ssao" and volumetrics == "on"}
        for name, enabled in ao_passes.items():
            if (name in dict(timings)) != enabled:
                raise RuntimeError(f"Unexpected {name} timing for AO {ao}")
        bloom_passes = {"Bloom (4 levels)": bloom == "classic", "Advanced bloom": bloom != "classic",
                        "Lens effects": bloom == "lens"}
        for name, enabled in bloom_passes.items():
            if (name in dict(timings)) != enabled:
                raise RuntimeError(f"Unexpected {name} timing for bloom {bloom}")
        if ("Auto exposure" in dict(timings)) != (exposure == "auto"):
            raise RuntimeError(f"Unexpected auto exposure timing for {exposure}")
        if ("Physical sky" in dict(timings)) != (sky != "classic"):
            raise RuntimeError(f"Unexpected physical sky timing for {sky}")
        local = extract(r"Bistro local shadows (\w+) \| atlas (\d+x\d+) \| builds (\d+)", tour)
        shafts = extract(r"Bistro god rays (on|off) \| cloud shadow (\d+) \| builds (\d+)", tour)
        mapped = god_rays == "on" and clouds != "off"
        if shafts.groups() != (god_rays, "512" if mapped else "0", "1" if mapped else "0"):
            raise RuntimeError(f"Unexpected god rays or cloud shadow rebuild {shafts[0]}")
        layer = extract(r"Bistro clouds (\w+) \| noise builds (\d+)", tour)
        if layer.groups() != (clouds, "0" if clouds == "off" else "1"):
            raise RuntimeError(f"Unexpected cloud mode or noise rebuild {layer[0]}")
        rain = extract(r"Bistro weather (\w+) \| drops (\d+) \| shelter (\d+)", tour)
        lens = extract(r"Bistro droplets (on|off) \|", tour)
        if lens[1] != droplets or ("Lens droplets" in dict(timings)) != (droplets == "on"):
            raise RuntimeError(f"Unexpected lens droplets or timing {lens[0]}")
        foliage = extract(r"Bistro wind (on|off) \| amplitude ([\d.]+) \| margin ([\d.]+) m", tour)
        amplitude = (1.5 if weather == "rain" else 1.0) if wind == "on" else 0.0
        if foliage.groups() != (wind, f"{amplitude:.2f}", f"{amplitude * .13:.3f}"):
            raise RuntimeError(f"Unexpected wind or culling margin {foliage[0]}")
        drops = 42000 if weather == "rain" else 0
        shelter = 1024 if weather != "off" else 0
        if rain.groups() != (weather, str(drops), str(shelter)) or ("Rain streaks" in dict(timings)) != bool(drops):
            raise RuntimeError(f"Unexpected weather or rain timing {rain[0]}")
        height = (3072 if sky == "night" else 1536) if local_shadows == "on" else 0
        height += shelter
        expected = (local_shadows, f"1536x{height}", "1") if height else ("off", "0x0", "0")
        if local.groups() != expected:
            raise RuntimeError(f"Unexpected local shadow mode, allocation or bake count {local[0]}")
        atlas = extract(r"Bistro CSM (\w+) \| atlas (\d+x\d+) \| updates (\d+) (\d+)", tour)
        if atlas[1] != csm or ("CSM update" in dict(timings)) != (csm == "on"):
            raise RuntimeError(f"Unexpected cascade mode or timing for {csm}")
        cache = extract(r"Bistro shadow cache (on|off) \| static updates (\d+) (\d+) \| resident ([\d.]+) MiB", tour)
        cached = shadow_cache == "on" and csm == "on" and wind == "on"
        allocated = float(cache[4])
        if (cache[1] == "on") != cached or (allocated < 32 if cached else allocated != 0):
            raise RuntimeError(f"Unexpected shadow cache activation or allocation {cache[0]}")
        expected = range(1, 600) if cached else (0,)
        if any(int(count) not in expected for count in cache.group(2, 3)):
            raise RuntimeError(f"Unexpected static cascade refresh count {cache[0]}")
        updates = range(1, 600) if csm == "on" else range(1)
        if csm == "on" and wind == "on":
            updates = (600,)
        if (atlas[2] != ("6144x4096" if csm == "on" else "4096x4096") or
                any(int(count) not in updates for count in atlas.group(3, 4))):
            raise RuntimeError(f"Unexpected cascade allocation or refresh count {atlas[0]}")
        if ("Contact shadows" in dict(timings)) != (contacts == "on"):
            raise RuntimeError(f"Unexpected contact shadows timing for {contacts}")
        motion = aa == "taa" or motion_blur != "off"
        hdr_composite = motion or dof != "off"
        graded = grade != "off"
        upscale = tsr != "off" or drs is not None
        aa_passes = {"Motion vectors": motion, "TAA resolve": aa == "taa" and not upscale,
                     "TSR resolve": upscale,
                     "HDR composite": hdr_composite, "Composite + tone map": not hdr_composite,
                     "Depth of field": dof != "off", "Motion blur": motion_blur != "off",
                     "Tone map + debug": aa == "taa" and not graded, "Tone map + LUT": aa == "taa" and graded,
                     "FXAA + debug": aa == "fxaa" and not graded, "FXAA + LUT": aa == "fxaa" and graded}
        for name, enabled in aa_passes.items():
            if (name in dict(timings)) != enabled:
                raise RuntimeError(f"Unexpected {name} timing for AA {aa}")
        if abs(sum(float(ms) for _, ms in timings) - float(frame[4])) > .00051 + .00005 * len(timings):
            raise RuntimeError(f"Incomplete GPU pass timings for {case}")
        rows.append(dict(case=case, actual=actual, lighting=lighting, ibl=actual_ibl, probes=actual_probes, shadows=shadows,
                         ssr=actual_ssr, temporal_ssr=actual_temporal, ao=actual_ao, aa=actual_aa, contacts=actual_contacts,
                         volumetrics=actual_volume, sky=actual_sky, exposure=actual_exposure, bloom=actual_bloom,
                         grade=actual_grade, dof=actual_dof, motion_blur=actual_blur, ssgi=gi[1],
                         god_rays=shafts[1], cloud_shadow=int(shafts[2]), cloud_shadow_builds=int(shafts[3]),
                         tsr="auto" if drs else tsr, stability=active, specular_aa=actual_specular, **resolution,
                         requested_af=anisotropy, actual_af=af, mip_bias=mip_bias, effective_bias=effective,
                         pom=relief[1], pom_shadows=actual_shadows, height_maps=int(relief[2]), height_bakes=int(relief[3]),
                         wind=wind, wind_amplitude=amplitude, wind_margin=float(foliage[3]),
                         clouds=clouds, weather=weather, droplets=lens[1], drops=drops, shelter=shelter,
                         local_shadows=local[1], local_atlas=local[2], local_builds=int(local[3]),
                         shadow_cache=cache[1], static_near_updates=int(cache[2]), static_mid_updates=int(cache[3]),
                         shadow_cache_mib=float(cache[4]),
                         csm=csm, shadow_atlas=atlas[2], near_updates=int(atlas[3]), mid_updates=int(atlas[4]),
                         tour=index, warmup=index <= warmup,
                         gpu_ms=float(frame[4]), p95_ms=float(frame[5]), p99_ms=float(frame[6]),
                         fps=float(frame[1]), cpu_record_ms=float(frame[2]), camera_calls=float(mode[2]),
                         triangles=int(frame[3]), resources_mib=float(vram[1]),
                         descriptors=heap, textures=maps, device=gpu, **dict(timings)))
    return rows


def measure(case, args):
    def repeat(data, wait, press):
        for index in range(2, args.warmup + args.runs + 1):
            press(2)
            wait(" | 600 frames ", index)

    with tempfile.TemporaryDirectory(prefix="BistroTuning") as folder:
        env = environment(case, args.lighting, args.ibl, args.probes, args.ssr, args.temporal_ssr,
                          args.ao, args.aa, args.contacts, args.volumetrics, args.sky, args.exposure, args.bloom,
                          args.grade, args.dof, args.motion_blur, args.ssgi, args.shadows, args.csm,
                          args.local_shadows, args.weather, args.clouds, args.god_rays, args.droplets, args.wind,
                          args.shadow_cache, args.tsr, args.drs, args.stability, args.specular_aa,
                          args.anisotropy, args.mip_bias, args.pom, args.pom_shadows)
        env["EUGENIX_BISTRO_BARRIERS"] = args.barriers
        log = run_window(args.exe, Path(folder), env, repeat)
        if f"Bistro barriers {args.barriers}" not in log:
            raise RuntimeError("Unexpected barrier mode")
    return parse_log(log, case, args.warmup, args.runs, args.lighting, args.ibl, args.probes,
                     args.ssr, args.temporal_ssr, args.ao, args.aa, args.contacts, args.volumetrics,
                     args.sky, args.exposure, args.bloom, args.grade, args.dof, args.motion_blur, args.ssgi,
                     args.shadows, args.csm, args.local_shadows, args.weather, args.clouds, args.god_rays,
                     args.droplets, args.wind, args.shadow_cache, args.tsr, args.drs, args.stability,
                     args.specular_aa, args.anisotropy, args.mip_bias, args.pom, args.pom_shadows)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("exe")
    parser.add_argument("--barriers", choices=("batched", "scoped", "broad"), default="batched")
    parser.add_argument("--cases", nargs="+", type=parse_case, default=["direct:forward", "performance"])
    parser.add_argument("--lighting", choices=("legacy", "pbr"), default="legacy",
                        help="Default to stage 64 lighting for historical comparisons")
    parser.add_argument("--ibl", choices=("on", "off"), help="Default on for PBR, off for legacy")
    parser.add_argument("--probes", choices=("global", "local", "corrected"), help="Default corrected with IBL")
    parser.add_argument("--ssr", choices=("on", "off"), help="Default on with IBL")
    parser.add_argument("--temporal-ssr", choices=("on", "off"), help="Default on with SSR")
    parser.add_argument("--ao", choices=("ssao", "gtao", "temporal"), help="Default temporal for PBR, SSAO for legacy")
    parser.add_argument("--pom", choices=("off", "low", "on", "high"),
                        help="Parallax depth preset, default on for PBR and off for legacy")
    parser.add_argument("--pom-shadows", choices=("off", "on"), default="on",
                        help="Directional self-shadowing when parallax is active")
    parser.add_argument("--anisotropy", type=int, choices=(1, 2, 4, 8, 16), default=4,
                        help="Maximum material anisotropy, 1 for trilinear")
    parser.add_argument("--mip-bias", choices=("auto", "0", "-0.5", "-1", "0.5", "1"), default="auto",
                        help="Camera mip bias, auto follows render scale")
    parser.add_argument("--specular-aa", choices=("off", "classic", "filtered"),
                        help="Specular filtering, default filtered for PBR and off for legacy")
    parser.add_argument("--stability", choices=("on", "off"), default="on",
                        help="Temporal stability and anti-ghosting for TAA and TSR")
    parser.add_argument("--drs", type=int, metavar="FPS", help="Dynamic resolution GPU target, 30 to 360 FPS")
    parser.add_argument("--tsr", choices=("off", "85", "75", "67"), default="off")
    parser.add_argument("--aa", choices=("fxaa", "taa"), help="Default TAA for PBR, FXAA for legacy")
    parser.add_argument("--contacts", choices=("on", "off"), help="Default on for PBR, off for legacy")
    parser.add_argument("--volumetrics", choices=("on", "off"), help="Default on for PBR, off for legacy")
    parser.add_argument("--god-rays", choices=("off", "on"), default="off")
    parser.add_argument("--clouds", choices=("off", "scattered", "overcast"), default="off")
    parser.add_argument("--shadow-cache", choices=("off", "on"), default="on",
                        help="Cache static casters when wind and CSM are enabled")
    parser.add_argument("--wind", choices=("off", "on"), default="off")
    parser.add_argument("--droplets", choices=("off", "on"), default="off")
    parser.add_argument("--weather", choices=("off", "rain", "wet"), default="off")
    parser.add_argument("--sky", choices=("classic", "physical", "sunset", "night"),
                        help="Default physical for PBR, classic for legacy")
    parser.add_argument("--exposure", choices=("manual", "auto"), help="Default auto for PBR, manual for legacy")
    parser.add_argument("--bloom", choices=("classic", "advanced", "lens"),
                        help="Default lens for PBR, classic for legacy")
    parser.add_argument("--local-shadows", choices=("on", "off"), help="Default on for PBR, off for legacy")
    parser.add_argument("--csm", choices=("on", "off"), help="Default on for PBR, off for legacy")
    parser.add_argument("--shadows", choices=("pcf", "pcss"), help="Default PCSS for PBR, PCF for legacy")
    parser.add_argument("--ssgi", choices=("off", "spatial", "temporal"),
                        help="Default temporal for PBR, off for legacy")
    parser.add_argument("--motion-blur", choices=("off", "short", "cinema", "long"),
                        help="Default cinema for PBR, off for legacy")
    parser.add_argument("--dof", choices=("off", "tour", "close", "bokeh"),
                        help="Default tour for PBR, off for legacy")
    parser.add_argument("--grade", choices=("off", "neutral", "cinema", "golden", "noir"),
                        help="Default cinema for PBR, off for legacy")
    parser.add_argument("--warmup", type=int, choices=range(0, 6), default=2)
    parser.add_argument("--runs", type=int, choices=range(1, 16), default=5)
    parser.add_argument("--csv", type=Path, help="New CSV file including warmup tours")
    args = parser.parse_args()
    if args.lighting == "legacy" and args.pom not in (None, "off"):
        parser.error("--pom low/on/high requires --lighting pbr")
    args.pom = args.pom or ("on" if args.lighting == "pbr" else "off")
    if args.pom == "off":
        args.pom_shadows = "off"
    if args.lighting == "legacy" and args.specular_aa not in (None, "off"):
        parser.error("--specular-aa classic/filtered requires --lighting pbr")
    args.specular_aa = args.specular_aa or ("filtered" if args.lighting == "pbr" else "off")
    if args.ibl == "on" and args.lighting == "legacy":
        parser.error("--ibl on requires --lighting pbr")
    args.ibl = args.ibl or ("on" if args.lighting == "pbr" else "off")
    args.probes = args.probes or ("corrected" if args.ibl == "on" else "global")
    if args.ibl == "off" and args.probes != "global":
        parser.error("Local probes require --lighting pbr --ibl on")
    args.ssr = args.ssr or args.ibl
    if args.ssr == "on" and args.ibl == "off":
        parser.error("--ssr on requires --lighting pbr --ibl on")
    args.temporal_ssr = args.temporal_ssr or args.ssr
    if args.temporal_ssr == "on" and args.ssr == "off":
        parser.error("--temporal-ssr on requires --ssr on")
    args.ao = args.ao or ("temporal" if args.lighting == "pbr" else "ssao")
    if args.ao != "ssao" and args.lighting != "pbr":
        parser.error("GTAO requires --lighting pbr")
    args.aa = args.aa or ("taa" if args.lighting == "pbr" else "fxaa")
    if args.drs is not None and (not 30 <= args.drs <= 360 or args.tsr != "off" or args.aa != "taa"):
        parser.error("--drs needs 30 to 360 FPS, --aa taa and --tsr off")
    if args.tsr != "off" and args.aa != "taa":
        parser.error("--tsr requires --aa taa")
    args.contacts = args.contacts or ("on" if args.lighting == "pbr" else "off")
    if args.contacts == "on" and args.lighting != "pbr":
        parser.error("Contact shadows require --lighting pbr")
    args.volumetrics = args.volumetrics or ("on" if args.lighting == "pbr" else "off")
    if args.volumetrics == "on" and args.lighting != "pbr":
        parser.error("Volumetric lighting requires --lighting pbr")
    if args.god_rays == "on" and args.volumetrics != "on":
        parser.error("God rays require volumetric lighting")
    if args.wind == "on" and args.lighting != "pbr":
        parser.error("--wind on requires --lighting pbr")
    if args.droplets == "on" and args.weather != "rain":
        parser.error("--droplets on requires --weather rain")
    if args.weather != "off" and args.lighting != "pbr":
        parser.error("Rain and wet surfaces require --lighting pbr")
    args.sky = args.sky or ("physical" if args.lighting == "pbr" else "classic")
    if args.clouds != "off" and args.sky == "classic":
        parser.error("Volumetric clouds require a physical sky")
    if args.sky != "classic" and args.lighting != "pbr":
        parser.error("Physical sky requires --lighting pbr")
    args.exposure = args.exposure or ("auto" if args.lighting == "pbr" else "manual")
    if args.exposure == "auto" and args.lighting != "pbr":
        parser.error("Auto exposure requires --lighting pbr")
    args.bloom = args.bloom or ("lens" if args.lighting == "pbr" else "classic")
    if args.bloom != "classic" and args.lighting != "pbr":
        parser.error("Advanced bloom requires --lighting pbr")
    args.local_shadows = args.local_shadows or ("on" if args.lighting == "pbr" else "off")
    if args.local_shadows == "on" and args.lighting != "pbr":
        parser.error("Local shadows require --lighting pbr")
    args.csm = args.csm or ("on" if args.lighting == "pbr" else "off")
    if args.csm == "on" and args.lighting != "pbr":
        parser.error("CSM requires --lighting pbr")
    args.shadows = args.shadows or ("pcss" if args.lighting == "pbr" else "pcf")
    if args.shadows == "pcss" and args.lighting != "pbr":
        parser.error("PCSS requires --lighting pbr")
    args.ssgi = args.ssgi or ("temporal" if args.lighting == "pbr" else "off")
    if args.ssgi != "off" and args.lighting != "pbr":
        parser.error("SSGI requires --lighting pbr")
    args.motion_blur = args.motion_blur or ("cinema" if args.lighting == "pbr" else "off")
    if args.motion_blur != "off" and args.lighting != "pbr":
        parser.error("Motion blur requires --lighting pbr")
    args.dof = args.dof or ("tour" if args.lighting == "pbr" else "off")
    if args.dof != "off" and args.lighting != "pbr":
        parser.error("Depth of field requires --lighting pbr")
    args.grade = args.grade or ("cinema" if args.lighting == "pbr" else "off")
    if args.grade != "off" and args.lighting != "pbr":
        parser.error("Color grading requires --lighting pbr")
    if args.csv and args.csv.exists():
        parser.error(f"{args.csv} already exists")
    results = []
    for case in args.cases:
        print(f"Measuring {case} ({args.barriers} barriers, {args.lighting}, IBL {args.ibl}, probes {args.probes}, "
              f"SSR {args.ssr}, temporal SSR {args.temporal_ssr}, AO {args.ao}, AA {args.aa}, TSR {args.tsr}, DRS {args.drs}, "
              f"AF {args.anisotropy}x, mip bias {args.mip_bias}, POM {args.pom}, self-shadowing {args.pom_shadows}, "
              f"stability {args.stability}, specular AA {args.specular_aa}, contacts {args.contacts}, "
              f"volumetrics {args.volumetrics}, god rays {args.god_rays}, sky {args.sky}, clouds {args.clouds}, weather {args.weather}, "
              f"wind {args.wind}, shadow cache {args.shadow_cache}, droplets {args.droplets}, exposure {args.exposure}, bloom {args.bloom}, "
              f"grade {args.grade}, DOF {args.dof}, motion blur {args.motion_blur}, SSGI {args.ssgi}, shadows {args.shadows}, CSM {args.csm}, local shadows {args.local_shadows})", flush=True)
        rows = measure(case, args)
        if not rows:
            continue
        for row in rows:
            row["barriers"] = args.barriers
        samples = rows[args.warmup:]
        metrics = ("gpu_ms", "p95_ms", "p99_ms", "fps", "cpu_record_ms", "camera_calls", "resources_mib")
        print(case, rows[0]["actual"], "medians",
              " ".join(f"{key}={statistics.median(r[key] for r in samples):.4f}" for key in metrics), flush=True)
        results.extend(rows)
    if not results:
        sys.exit(77)
    if args.csv:
        with args.csv.open("x", encoding="utf-8", newline="") as stream:
            writer = csv.DictWriter(stream, fieldnames=dict.fromkeys(k for row in results for k in row))
            writer.writeheader()
            writer.writerows(results)


if __name__ == "__main__":
    main()
