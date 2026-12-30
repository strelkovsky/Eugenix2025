"""Exercise the real glTF loader, GPU upload and rasterization without third-party test assets."""
from copy import deepcopy
import json
import math
import os
import re
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import zlib

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).parent / "Benchmark"))
from Visual import difference


def png_chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def fixture(folder, name, embedded=False, mask=False, blend=False):
    # A single mesh referenced twice, one mirrored. Bake the equivalent world transforms
    # directly in the GLB to test both multiplication order and texture source.
    vertices = struct.pack("<9f", -.5, -.5, 0, .5, -.5, 0, 0, .5, 0)
    uv = struct.pack("<6f", 0, 0, 1, 0, .5, 1)
    image = (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", struct.pack(">2I5B", 2, 1, 8, 6, 0, 0, 0))
             + png_chunk(b"IDAT", zlib.compress(bytes([0, 220, 40, 35, 255, 40, 90, 200, 255])))
             + png_chunk(b"IEND", b""))
    data = vertices + uv
    nodes = [{"translation": [-1, 0, 0], "mesh": 0},
             {"translation": [1, 0, 0], "mesh": 0, "scale": [-1, 1, 1]}]
    if not embedded:
        nodes[0]["translation"][0] = -.5
        nodes[1]["translation"][0] = .5
        nodes.append({"children": [0, 1], "scale": [2, 1, 1]})
        for child in nodes[:2]:
            child["scale"] = [child.get("scale", [1])[0] * .5, 1, 1]
    description = {
        "asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": [0, 1] if embedded else [2]}],
        "nodes": nodes, "meshes": [{"primitives": [{"attributes": {"POSITION": 0, "TEXCOORD_0": 1},
                                                  "material": 0}]}],
        "materials": [{"alphaMode": "BLEND" if blend else "MASK" if mask else "OPAQUE",
                       "pbrMetallicRoughness": {"baseColorTexture": {"index": 0},
                                               "baseColorFactor": [1, 1, 1, 0], "metallicFactor": 0}}],
        "textures": [{"source": 0}], "images": [{"uri": "color%20stripe.png"}],
        "buffers": [{"uri": "geometry.bin", "byteLength": len(data)}],
        "bufferViews": [{"buffer": 0, "byteLength": len(vertices)},
                        {"buffer": 0, "byteOffset": len(vertices), "byteLength": len(uv)}],
        "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3, "type": "VEC3",
                       "min": [-.5, -.5, 0], "max": [.5, .5, 0]},
                      {"bufferView": 1, "componentType": 5126, "count": 3, "type": "VEC2"}]
    }
    path = folder / name
    if not embedded:
        (folder / "geometry.bin").write_bytes(data)
        (folder / "color stripe.png").write_bytes(image)
        path.write_text(json.dumps(description))
        return path

    description["bufferViews"].append({"buffer": 0, "byteOffset": len(data), "byteLength": len(image)})
    description["images"] = [{"bufferView": 2, "mimeType": "image/png"}]
    data += image
    description["buffers"] = [{"byteLength": len(data)}]
    header = json.dumps(description).encode()
    header += b" " * (-len(header) % 4)
    data += bytes(-len(data) % 4)
    chunks = struct.pack("<I4s", len(header), b"JSON") + header + struct.pack("<I4s", len(data), b"BIN\0") + data
    path.write_bytes(struct.pack("<4sII", b"glTF", 2, len(chunks) + 12) + chunks)
    return path


def layers(folder, reverse):
    path = fixture(folder, "reversed.gltf" if reverse else "layers.gltf", blend=True)
    data = json.loads(path.read_text())
    data["meshes"].append(deepcopy(data["meshes"][0]))
    data["meshes"][1]["primitives"][0]["material"] = 1
    data["materials"].append(deepcopy(data["materials"][0]))
    for material, factor in zip(data["materials"], ([1, .2, .2, .6], [.2, .2, 1, .6])):
        material["pbrMetallicRoughness"]["baseColorFactor"] = factor
    data["nodes"] = [{"mesh": 0, "translation": [0, 0, -.2]},
                     {"mesh": 1, "translation": [0, 0, .2]}]
    data["scenes"][0]["nodes"] = [1, 0] if reverse else [0, 1]
    path.write_text(json.dumps(data))
    return path


def render(exe, path, error=None, meshes=1, *, variant="", options=(), expected=(),
           instances=2, materials=None, commands=0, multi_draw=None, bindless=(), hiz=(), lod=None,
           frame=8, fade=None, shadow_lod=None, ssr_cuts=1, meter=None, filtering=None, gpu_expected=(), forest_counts=None,
           reflection_counts=None, updates=None, underwater=None, resolution=None, images=1, buoyancy=None, drift=None,
           collisions=None, helm=None, engine=None):
    target = path.with_name(path.stem + variant + ".png")
    if "--grid" in options:
        instances *= 9
    process = subprocess.run([exe, "84", "--scene", path.name, "--no-ui", "--visual-test",
                              "--frames", str(frame + 2), "--screenshot", target, "--shot-frame", str(frame), *options],
                             cwd=path.parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=30)
    log = process.stdout.decode(errors="replace")
    if any(token in log for token in ("VUID-", "SYNC-HAZARD", "ERROR VALIDATION")):
        raise RuntimeError(log[-3000:])
    if "--local-shadows" in options and "--spin" in options and re.search(r"glTF local shadows .*\| cached 1 \|", log):
        raise RuntimeError("Reused a stale shadow atlas for a rotating caster")
    if filtering is not None:
        match = re.search(r"glTF filtering \| AF (\d+)x requested (\d+) \| bias (\w+) effective (\S+) \| raster (\d+)x(\d+)", log)
        size = re.search(r"Capture PNG \| (\d+) x (\d+)", log)
        if not match or not size:
            raise RuntimeError(log[-2000:])
        af, request, mode, bias, w, h = match.groups()
        width, height = map(int, size.groups())
        bias_option = options[options.index("--mip-bias") + 1] if "--mip-bias" in options else "auto"
        shift = .25 * math.log2(int(w) * int(h) / (width * height)) if bias_option == "auto" else float(bias_option)
        if (int(af) not in (1, 2, 4, 8, 16) or int(af) > int(request) or
                (mode == "auto") != (bias_option == "auto") or abs(float(bias) - shift) > .0001):
            raise RuntimeError(f"Incorrect material filtering: {match.group()}")
        filtering.append(int(af))
    if meter is not None:
        pattern = r"glTF meter (\d+) \| EV (\S+) \| target (\S+) \| logL (\S+) \| multiplier (\S+)"
        meter.extend((int(i), float(ev), float(target), float(luma), float(gain))
                     for i, ev, target, luma, gain in re.findall(pattern, log))
    if "--ssgi" in options and "--ssr-temporal" in options and process.returncode and \
            "Insufficient color attachments for SSGI" in log:
        print("Skipping combined SSGI on a device with fewer than eight color attachments", flush=True)
        return None
    if "--contact-shadows" in options and "--ssr-temporal" in options and process.returncode and \
            "Insufficient color attachments for contact shadows" in log:
        print("No seventh color attachment, skipping combined contact shadows", flush=True)
        return None
    if "--gtao" in options and process.returncode and "GTAO with SSR and velocity requires six color attachments" in log:
        print("No sixth color attachment, skipping combined GTAO, SSR and TAA", flush=True)
        return None
    if "--motion-view" in options and process.returncode and "Motion view requires SSR and five color attachments" in log:
        print("No fifth color attachment, skipping motion visualization", flush=True)
        return None
    if error:
        if not process.returncode or error not in log:
            raise RuntimeError(log[-2000:])
    else:
        scene = f"{meshes} meshes | {instances} instances | {materials or meshes} materials | {images} images"
        if drift is not None:
            result = re.search(r"first drift ([-\d.]+) ([-\d.]+) \| speed ([-\d.]+) ([-\d.]+)", log)
            if not result:
                raise RuntimeError(f"Missing drift telemetry ({variant}): {log[-1500:]}")
            drift.append(tuple(map(float, result.groups())))
        if collisions is not None:
            response = re.search(r"impacts (\d+) \| splashes (\d+) \| peak closing ([\d.]+)", log)
            hull = re.search(r"second hull \| drift ([-\d.]+) ([-\d.]+) \| speed ([-\d.]+) ([-\d.]+) "
                             r"\| turn ([-\d.]+) \| overlap ([\d.]+)", log)
            if not response or not hull:
                raise RuntimeError(f"Missing collision telemetry ({variant}): {log[-1500:]}")
            collisions.append(tuple(map(float, response.groups() + hull.groups())))
        if engine is not None:
            result = re.search(r"glTF engine \| emitted (\d+) \| active (\d+) \| load ([\d.]+) "
                               r"\| jet ([-\d.]+) ([-\d.]+) \| turn ([-\d.]+)", log)
            if not result:
                raise RuntimeError(f"Missing engine telemetry ({variant}): {log[-1500:]}")
            engine.append(tuple(map(float, result.groups())))
        if helm is not None:
            result = re.search(r"glTF helm \| boat 1 \| turn ([-\d.]+) deg \| yaw ([-\d.]+) deg/s", log)
            if not result:
                raise RuntimeError(f"Missing steering telemetry ({variant}): {log[-1500:]}")
            helm.append(tuple(map(float, result.groups())))
        if buoyancy is not None:
            result = re.search(r"peak heave ([\d.]+) \| tilt ([\d.]+) deg", log)
            if not result:
                raise RuntimeError(f"Missing buoyancy telemetry ({variant}): {log[-1500:]}")
            buoyancy.append(tuple(map(float, result.groups())))
        if commands:
            if "GPU supported 1" in log:
                expected += (f"glTF culling | GPU indirect | commands per view {commands} |",)
                if multi_draw and "multi-draw 1" in log:
                    expected += (multi_draw,)
                    print(f"Multi-draw and transparent tail match ({multi_draw})", flush=True)
            else:
                expected += ("glTF culling | CPU direct | commands per view 0 | GPU supported 0",)
        if commands and "--no-bindless" not in options and "glTF bindless | supported 1" in log:
            expected += ("| enabled 1 |", *bindless)
            if bindless:
                print(next(line for line in log.splitlines() if "glTF bindless |" in line), flush=True)
        ibl = any(str(arg).startswith(("--ibl", "--cloud")) or arg in ("--physical-sky", "--sky-no-disc", "--night")
                  for arg in options)
        if ibl and log.count("glTF IBL |") != 1:
            raise RuntimeError(f"Unexpected IBL bake count ({variant}): {log[-1600:]}")
        if "--god-rays" in options or "--shaft-strength" in options:
            mapped = "glTF cloud shadow | builds 1 | map 512x512" in expected
            if log.count("glTF cloud shadow |") != int(mapped):
                raise RuntimeError(f"Unexpected cloud shadow rebuild ({variant}): {log[-1500:]}")
        temporal = any(arg in options for arg in ("--ssr-temporal", "--ssr-camera-only", "--motion-view"))
        if temporal or any(arg in options for arg in ("--ssr", "--ssr-view", "--ssr-spatial")):
            mode = "temporal" if temporal else "spatial" if "--ssr-spatial" in options else "off"
            expected += (f"glTF SSR filter | {mode}",)
            if mode == "temporal":
                if log.count("glTF temporal SSR | history reset") != ssr_cuts:
                    raise RuntimeError(f"Unexpected SSR history resets ({variant}): {log[-1600:]}")
                supported = "glTF motion | supported 1" in log
                enabled = supported and "--ssr-camera-only" not in options
                view = "--motion-view" in options
                expected += ("glTF temporal SSR | reprojecting",
                             f"glTF motion | supported {int(supported)} | enabled {int(enabled)} | view {int(view)}")
            view = "confidence" if "--ssr-view" in options else "resolve"
            expected += (f"glTF SSR | {view} | min depth levels 7",)
        if any(str(arg).startswith("--volume") for arg in options):
            view = options[options.index("--volume-view") + 1] if "--volume-view" in options else "scene"
            mode = ("scene", "scatter", "transmittance", "visibility", "local").index(view)
            expected += (f"glTF volumetrics | view {mode}",)
        if any(str(arg).startswith("--contact-") for arg in options):
            expected += (f"glTF contact shadows | view {int('--contact-view' in options)}",)
        if any(str(arg).startswith("--gtao") for arg in options):
            enabled = ("--gtao-view" in options or "--gtao-strength" not in options or
                       float(options[options.index("--gtao-strength") + 1]) > 0)
            temporal_ao = "--gtao-spatial" not in options
            resets = log.count("glTF temporal GTAO | history reset")
            if resets != (ssr_cuts if temporal_ao and enabled else 0):
                raise RuntimeError(f"Unexpected GTAO resets ({variant}): {log[-1600:]}")
            expected += (f"glTF GTAO | temporal {int(temporal_ao)} | view {int('--gtao-view' in options)}",)
            if temporal_ao and enabled:
                expected += ("glTF temporal GTAO | accumulating",)
        if any(str(arg).startswith("--ssgi") for arg in options):
            enabled = ("--ssgi-view" in options or "--ssgi-strength" not in options or
                       float(options[options.index("--ssgi-strength") + 1]) > 0)
            accumulate = enabled and "--ssgi-spatial" not in options
            if log.count("glTF temporal SSGI | history reset") != (ssr_cuts if accumulate else 0):
                raise RuntimeError(f"Unexpected SSGI resets ({variant}): {log[-1600:]}")
            if enabled:
                expected += (f"glTF SSGI | temporal {int(accumulate)} | view {int('--ssgi-view' in options)}",)
            if accumulate:
                expected += ("glTF temporal SSGI | accumulating",)
        taa = any(arg in options for arg in ("--taa", "--taa-sharpness", "--taa-anti-ghost",
                                              "--taa-history", "--taa-weights", "--taa-stability"))
        scale = int(options[options.index("--tsr") + 1]) if "--tsr" in options else 100
        if (taa or "--tsr" in options) and "--motion-view" not in options and "--ssr-view" not in options:
            resets = log.count("glTF TAA | history reset")
            if resets != ssr_cuts:
                raise RuntimeError(f"TAA resets {resets}/{ssr_cuts} ({variant}, exit {process.returncode}): {log[-1600:]}")
            phases = 8 if scale == 100 else 16
            expected += (f"glTF TAA | accumulating | Halton {phases}", f"| weights {int('--taa-weights' in options)}")
            if scale != 100:
                capture_size = re.search(r"Capture PNG \| (\d+) x (\d+)", log)
                if not capture_size:
                    raise RuntimeError(log[-2000:])
                width, height = map(int, capture_size.groups())
                raster = f"{(width * scale + 50) // 100}x{(height * scale + 50) // 100}"
                expected += (f"glTF TSR | {scale}% | raster {raster} | display {width}x{height}",)
        if "--probes" in options:
            mode = options[options.index("--probes") + 1]
            if log.count("glTF probes |") != int(mode != "global"):
                raise RuntimeError(f"Unexpected probe rebuild ({variant}): {log[-1600:]}")
            if mode != "global":
                expected += (f"glTF probes | {mode} | refreshed 3 | captures 1/1",)
        if "--csm" in options and "--shadow-cache" in options:
            expected += ("| rebuild mask 7 | updates near/mid/far 1/1/1", "| rebuild mask 0 |")
            cascade_updates = [line for line in log.splitlines() if "glTF CSM |" in line]
            if not cascade_updates or any(not line.endswith("/1") for line in cascade_updates):
                raise RuntimeError(f"Camera invalidated the far tile: {cascade_updates}")
        elif "--shadow-cache" in options:
            expected += ("glTF shadow cache | render | hits 0 | builds 1 |",)
            if "--spin" in options:
                expected += ("glTF shadow cache | render | hits 0 | builds 2 |",)
                if "glTF shadow cache | reuse" in log:
                    raise RuntimeError(f"Stale shadow map during rotation ({variant})")
            else:
                expected += ("glTF shadow cache | reuse | hits 1 | builds 1 | shadow draws 0",)
                if "glTF culling | GPU indirect" in log:
                    draws = next(line for line in log.splitlines() if "glTF draws |" in line)
                    if "| shadow 0/0" not in draws:
                        raise RuntimeError(f"Stale shadow commands in frame slot ({variant}): {draws}")
                if "builds 2 |" in log:
                    raise RuntimeError(f"Unexpected shadow map rebuild ({variant})")
        if "GPU supported 1" in log:
            expected += gpu_expected
        if updates is not None:
            match = re.search(r"glTF reflection updates \| captures (\d+) \| reused (\d+) "
                              r"\| outside (\d+) \| occluded (\d+) \| reprojected (\d+)", log)
            if not match:
                raise RuntimeError(f"Missing mirror counters ({variant}): {log[-1500:]}")
            updates.extend(map(int, match.groups()))
            if updates[0] == 0 and "glTF planar water |" in log:
                raise RuntimeError(f"Allocated a skipped mirror ({variant})")
            print(variant, match.group(), flush=True)
        if resolution is not None:
            match = re.search(r"glTF water resolution \| bottom half (\d+) quarter (\d+) "
                              r"\| shore half (\d+) quarter (\d+) \| pixels (\d+)", log)
            size = re.search(r"Capture PNG \| (\d+) x (\d+)", log)
            if not match or not size:
                raise RuntimeError(f"Missing capture resolution statistics ({variant}): {log[-1500:]}")
            bottom, low_bottom, shore, low_shore, pixels = map(int, match.groups())
            w, h = ((int(v) * scale + 50) // 100 for v in size.groups())
            half = ((w + 1) // 2) * ((h + 1) // 2)
            quarter = ((w + 3) // 4) * ((h + 3) // 4)
            if pixels != (bottom + shore) * half + (low_bottom + low_shore) * quarter:
                raise RuntimeError(f"Incorrect raster size ({variant}): {match.group()}")
            resolution.extend([bottom, low_bottom, shore, low_shore])
            print(variant, match.group(), flush=True)
        if underwater is not None:
            match = re.search(r"glTF underwater captures \| bottom (\d+) \| reused (\d+) "
                              r"\| shore (\d+) \| reused (\d+)", log)
            if not match:
                raise RuntimeError(f"Missing underwater counters ({variant}): {log[-1500:]}")
            underwater.extend(map(int, match.groups()))
            print(variant, match.group(), flush=True)
            gpu = "glTF culling | GPU indirect" in log and "--water-reflection-cpu" not in options
            if underwater[2]:
                path_kind = "GPU" if gpu else "CPU"
                if not re.search(r"glTF air capture \| .+ \| " + path_kind, log):
                    raise RuntimeError(f"Unexpected shore path ({variant}): {log[-1500:]}")
                if gpu and underwater[2] > 2 and "glTF shore LOD |" not in log:
                    raise RuntimeError(f"Missing GPU shore feedback ({variant})")
        if reflection_counts is not None and "GPU supported 1" in log:
            if "glTF culling | GPU indirect" not in log:
                raise RuntimeError(f"Unexpected fallback to CPU culling ({variant})")
            match = re.search(r"glTF reflection LOD \| pixels (\S+) \| levels (\d+)/(\d+)/(\d+) "
                              r"\| triangles (\d+) \| commands (\d+)/(\d+)", log)
            if not match:
                raise RuntimeError(f"Missing GPU reflection statistics ({variant}): {log[-1500:]}")
            budget = float(match[1])
            fine, mid, low, triangles, active, capacity = map(int, match.groups()[1:])
            if not (0 < active <= capacity and active <= fine + mid + low and triangles > 0):
                raise RuntimeError(f"Invalid reflection counts ({variant}): {match.group()}")
            reflection_counts.append((budget, mid + low, triangles))
            print(match.group(), flush=True)
        if forest_counts is not None:
            trees = re.search(r"glTF forest \| patches \d+/112 \| trees (\d+)", log)
            if not trees:
                raise RuntimeError(f"Missing forest statistics ({variant})")
            forest_counts.append(int(trees.group(1)))
        streamed = any(key in options for key in ("--terrain-stream", "--stream-seed", "--terrain-horizon",
                                                  "--distance-fog", "--forest", "--biomes", "--biome-view",
                                                  "--moisture", "--biome-scale", "--water", "--water-level",
                                                  "--shore-height", "--water-waves", "--water-reflections",
                                                  "--water-refraction", "--water-reflection-mode",
                                                  "--water-reflection-cpu", "--reflection-lod-pixels",
                                                  "--water-reflection-updates", "--water-scheduling",
                                                  "--water-resolution", "--reflection-interval",
                                                  "--reflection-reprojection", "--water-caustics",
                                                  "--water-scattering", "--underwater-view", "--underwater-ior",
                                                  "--water-particles", "--water-particle-speed", "--water-shafts",
                                                  "--waterline-radius", "--water-exit-drops", "--lens-drain-seconds",
                                                  "--water-impact", "--water-ripples", "--water-splashes",
                                                  "--boat-wakes", "--bow-waves", "--wake-foam", "--buoyancy",
                                                  "--boat-draft", "--wave-response", "--water-current", "--water-drag",
                                                  "--boat-throttle", "--boat-rudder", "--boat-side-drag",
                                                  "--boat-collisions", "--boat-restitution", "--propeller-wash",
                                                  "--engine-spray"))
        if "--terrain" in options or "--heightmap" in options or streamed:
            match = re.search(r"glTF chunks \| 8x8 \| LOD (\d+)/(\d+)/(\d+) \| triangles (\d+) \| morph (\d+)", log)
            if not match:
                raise RuntimeError(f"Missing terrain statistics ({variant})")
            fine, mid, low, triangles, morph = map(int, match.groups())
            limit = 576 if "--grid" in options or streamed else 64
            if fine + mid + low + morph > limit or triangles != fine*512 + mid*288 + low*112 + morph*928:
                raise RuntimeError(f"Inconsistent terrain counts ({variant}): {match.group()}")
            if variant == "-mixed" and "GPU supported 1" in log and not (mid and (fine or low)):
                raise RuntimeError(f"Expected mixed terrain detail: {match.group()}")
        if lod and "GPU supported 1" in log:
            status = next(line for line in log.splitlines() if "glTF LOD |" in line)
            print(status, flush=True)
            shadow_draws = 1 if "multi-draw 1" in log else 3
            if "enabled 1 |" not in status or f"| levels {lod} |" not in status:
                raise RuntimeError(f"Unexpected camera LOD ({variant}): {status}")
            if not shadow_lod:
                expected += (f"| shadow {shadow_draws}/{instances}",)
            if fade is not None:
                expected += ("glTF smooth LOD |",)
                if fade:
                    expected += ("glTF fade | pairs 2 | visible 72 | targets 0/1/71",)
                elif "glTF fade |" in log:
                    raise RuntimeError(f"Unexpected LOD transition ({variant}): {log[-1400:]}")
        if shadow_lod and "GPU supported 1" in log:
            status = next(line for line in log.splitlines() if "glTF shadow LOD |" in line)
            print(status, flush=True)
            if "enabled 1 |" not in status or f"| levels {shadow_lod} |" not in status:
                raise RuntimeError(f"Unexpected shadow LOD ({variant}): {status}")
        if hiz:
            status = next(line for line in log.splitlines() if "glTF Hi-Z |" in line)
            print(status, flush=True)
            for line in log.splitlines():
                if "glTF temporal |" in line or "glTF disocclusion |" in line:
                    print(line, flush=True)
            if "supported 1" in status:
                expected += ("glTF Hi-Z | supported 1 | enabled 1", *hiz)
        if process.returncode or any(item not in log for item in (scene, *expected)):
            raise RuntimeError(log[-3000:])
    return target


def check_instancing(exe, path):
    # The mirrored pair must use the same local vertex/index range even in nine separate trees.
    geometry = "glTF geometry | 3 vertices | 3 indices"
    batched = (geometry, "glTF draws | camera 1/18 | shadow 1/18")
    direct = (geometry, "glTF draws | camera 18/18 | shadow 18/18")
    grid = render(exe, path, variant="-grid", options=("--grid",), expected=batched)
    animated = render(exe, path, variant="-animated", expected=batched, commands=1,
                      options=("--grid", "--spin", "--hiz", "--frames-in-flight", "2"))
    separate = render(exe, path, variant="-direct", expected=direct,
                      options=("--grid", "--spin", "--no-instancing", "--frames-in-flight", "1"))
    if difference(exe, grid, animated, path.parent / "motion.png", 0, 15)["changed"] < 100:
        raise RuntimeError("Root rotation did not update child transforms")
    delta = difference(exe, animated, separate, path.parent / "instances.png", 0, 15)
    if delta["changed"]:
        raise RuntimeError(f"Instanced and individual draws differ: {delta}")
    temporal = render(exe, path, variant="-spin-temporal", commands=1,
                      options=("--grid", "--spin", "--temporal-hiz", "--frames-in-flight", "2"),
                      hiz=("glTF temporal | early 18 | late 0",))
    if difference(exe, temporal, separate, path.parent / "spin-temporal.png", 0, 15)["changed"]:
        raise RuntimeError("Animated transforms differ after temporal culling")
    print("18 animated instances match with direct, instanced and temporal rendering", flush=True)


def check_culling(exe, folder):
    # A single batch spans both 32-bit masks and a second 64-lane block.
    path = fixture(folder, "field.gltf")
    data = json.loads(path.read_text())
    data["nodes"] = [{"mesh": 0, "translation": [x, y, 0],
                      "scale": [-.78 if x % 2 else .78, .78, 1]}
                     for y in range(-4, 5) for x in range(-5, 6)]
    data["scenes"][0]["nodes"] = list(range(99))
    path.write_text(json.dumps(data))
    camera = folder / "field.cam"
    args = ("--camera-play", camera, "--fps", "60")
    for x, visible in [(3, 45), (9, 0)]:
        pose = f"{x} 0 4.65 -90 0 0"
        camera.write_text(f"EugenixCamera 1 84 2\n0 {pose} 1\n1 {pose} 0\n")
        cpu = render(exe, path, variant=f"-cpu{x}", instances=99,
                     options=(*args, "--cpu-culling", "--frames-in-flight", "1"),
                     expected=("glTF culling | CPU direct",
                               f"camera {int(visible > 0)}/{visible} | shadow 1/99"))
        gpu = render(exe, path, variant=f"-gpu{x}", instances=99,
                     options=(*args, "--frames-in-flight", "2"), commands=1,
                     expected=(f"/{visible} | shadow 1/99",))
        delta = difference(exe, cpu, gpu, folder / f"field-diff{x}.png", 0, 15)
        if delta["changed"]:
            raise RuntimeError(f"GPU culling at x={x} differs from CPU: {delta}")
        print(f"Camera {visible}/99, shadow 99/99, images match", flush=True)

    # Reuse a slot that contained visible draws before the cut. Empty commands must replace them.
    camera.write_text("EugenixCamera 1 84 3\n0 3 0 4.65 -90 0 0 1\n"
                      "0.06 9 0 4.65 -90 0 0 1\n1 9 0 4.65 -90 0 0 0\n")
    cut = render(exe, path, variant="-cut", instances=99, commands=1,
                 options=(*args, "--frames-in-flight", "2"))
    if difference(exe, cpu, cut, folder / "cut.png", 0, 15)["changed"]:
        raise RuntimeError("Stale indirect command after a camera cut")
    temporal = render(exe, path, variant="-temporal-cut", instances=99, commands=1,
                      options=(*args, "--temporal-hiz", "--frames-in-flight", "2"))
    if difference(exe, cpu, temporal, folder / "empty-temporal.png", 0, 15)["changed"]:
        raise RuntimeError("Temporal commands survived a cut to an empty frustum")


def check_bindless(exe, folder):
    # Interleave visible and hidden batches across more than one 64-command block.
    path = fixture(folder, "materials.gltf")
    data = json.loads(path.read_text())
    data["samplers"] = [{"wrapS": 33071, "wrapT": 33071}]
    data["textures"].append({"source": 0, "sampler": 0})
    mesh, material = data["meshes"][0], data["materials"][0]
    data["meshes"], data["materials"], data["nodes"] = [], [], []
    for i in range(99):
        part = deepcopy(mesh)
        part["primitives"][0]["material"] = i
        data["meshes"].append(part)
        m = deepcopy(material)
        pbr = m["pbrMetallicRoughness"]
        pbr["baseColorTexture"]["index"] = i % 2
        pbr["baseColorFactor"] = [(i % 11 + 1) / 11, (i // 11 + 1) / 9, .4, 1]
        if i % 3 == 0:
            m["alphaMode"] = "MASK"
            pbr["baseColorFactor"][3] = 0 if i % 9 == 0 else 1
        data["materials"].append(m)
        data["nodes"].append({"mesh": i, "translation": [i % 11 - 5, i // 11 - 4, 0],
                              "scale": [-.78 if i % 2 else .78, .78, 1]})
    data["scenes"][0]["nodes"] = list(range(99))
    path.write_text(json.dumps(data))
    camera = folder / "materials.cam"
    args = ("--camera-play", camera, "--fps", "60")
    for x, visible in [(3, 45), (9, 0)]:
        pose = f"{x} 0 4.65 -90 0 0"
        camera.write_text(f"EugenixCamera 1 84 2\n0 {pose} 1\n1 {pose} 0\n")
        fixed = render(exe, path, meshes=99, instances=99, commands=99, variant=f"-fixed{x}",
                       options=(*args, "--no-bindless", "--frames-in-flight", "1"),
                       expected=("| enabled 0 |",))
        counted = render(exe, path, meshes=99, instances=99, commands=99, variant=f"-counted{x}",
                         options=(*args, "--frames-in-flight", "2"),
                         bindless=(f"camera {visible}/99 | shadow 99/99",
                                   f"glTF draws | camera 1/{visible} | shadow 1/99"))
        delta = difference(exe, fixed, counted, folder / f"materials-diff{x}.png", 0, 15)
        if delta["changed"]:
            raise RuntimeError(f"Bindless and fixed indirect materials differ: {delta}")


def check_occlusion(exe, folder):
    # One large foreground occluder, 70 hidden copies, one silhouette crossing its edge,
    # and a separate batch whose only instance is fully hidden.
    path = fixture(folder, "occlusion.gltf")
    data = json.loads(path.read_text())
    for i in [1, 2]:
        part = deepcopy(data["meshes"][0])
        part["primitives"][0]["material"] = i
        data["meshes"].append(part)
        data["materials"].append(deepcopy(data["materials"][0]))
    data["nodes"] = [{"mesh": 0, "translation": [0, 0, .45], "scale": [2.8, 2.8, 1]}]
    data["nodes"].extend({"mesh": 1, "translation": [.09 * (x - 4.5), .085 * y - .6, -.45],
                          "scale": [-.055 if x % 2 else .055, .05, 1]}
                         for y in range(7) for x in range(10))
    data["nodes"].extend([{"mesh": 1, "translation": [.85, 0, -.45], "scale": [.44, .44, 1]},
                          {"mesh": 2, "translation": [0, .1, -.45], "scale": [.08, .08, 1]}])
    data["scenes"][0]["nodes"] = list(range(73))
    path.write_text(json.dumps(data))
    camera = folder / "occlusion.cam"
    camera.write_text("EugenixCamera 1 84 3\n0 0 0 4.65 -90 0 0 1\n"
                      ".06 3 0 3 -135 0 0 1\n1 3 0 3 -135 0 0 0\n")
    for mode, args in [("solid", ()), ("cut", ("--camera-play", camera, "--fps", "60")), ("mask", ())]:
        if mode == "mask":
            # A fully rejected alpha mask must leave the entire background visible.
            data["materials"][0]["alphaMode"] = "MASK"
            path.write_text(json.dumps(data))
        baseline = render(exe, path, meshes=3, instances=73, commands=3, variant=f"-{mode}-off",
                          options=(*args, "--frames-in-flight", "1"),
                          expected=("| enabled 0 | occluded 0/0",))
        hidden = 0 if mode == "mask" else 71
        gpu = render(exe, path, meshes=3, instances=73, commands=3, variant=f"-{mode}-on",
                     options=(*args, "--hiz", "--frames-in-flight", "2"),
                     hiz=(f"occluded {hidden}/73", f"camera {3 if not hidden else 2}/3 | shadow 3/3",
                          f"glTF draws | camera 1/{73 - hidden} | shadow 1/73"))
        delta = difference(exe, baseline, gpu, folder / f"{mode}-diff.png", 0, 15)
        if delta["changed"]:
            raise RuntimeError(f"Hi-Z changed visible pixels ({mode}): {delta}")
        temporal = render(exe, path, meshes=3, instances=73, commands=3, variant=f"-{mode}-temporal",
                          options=(*args, "--temporal-hiz", "--frames-in-flight", "2"),
                          hiz=(f"glTF temporal | early {73 - hidden} | late 0 | late commands 0",
                               f"occluded {hidden}/73", f"camera 2/{73 - hidden} | shadow 1/73"))
        delta = difference(exe, baseline, temporal, folder / f"{mode}-temporal-diff.png", 0, 15)
        if delta["changed"]:
            raise RuntimeError(f"Temporal Hi-Z changed visible pixels ({mode}): {delta}")
        if mode == "solid":
            initial = gpu
            fallback = render(exe, path, meshes=3, instances=73, commands=3, variant="-fallback",
                              options=("--temporal-hiz", "--no-bindless"),
                              expected=("| enabled 0 | occluded 0/0",))
            if difference(exe, baseline, fallback, folder / "fallback-diff.png", 0, 15)["changed"]:
                raise RuntimeError("Temporal Hi-Z fallback changed the image")
            # Keep the first view for both slots, then move without a cut. Capture while revealing
            # instances inside the second 64-lane block and a previously empty material batch.
            pan = folder / "reveal.cam"
            pan.write_text("EugenixCamera 1 84 4\n0 0 0 4.65 -90 0 0 1\n.066 0 0 4.65 -90 0 0 0\n"
                           ".14 3 0 3 -135 0 0 0\n1 3 0 3 -135 0 0 0\n")
            motion = ("--camera-play", pan, "--fps", "60")
            reference = render(exe, path, meshes=3, instances=73, variant="-pan", options=motion)
            for slots in ("1", "2"):
                recovered = render(exe, path, meshes=3, instances=73, commands=3, variant=f"-pan{slots}",
                                   options=(*motion, "--temporal-hiz", "--frames-in-flight", slots),
                                   hiz=("glTF disocclusion |",))
                delta = difference(exe, reference, recovered, folder / f"pan{slots}-diff.png", 0, 15)
                if delta["changed"]:
                    raise RuntimeError(f"Missing newly visible geometry with {slots} frame slots: {delta}")
        elif difference(exe, initial, gpu, folder / f"{mode}-motion.png", 0, 15)["changed"] < 1000:
            raise RuntimeError(f"Expected visible change after {mode}")


def lod_fixture(folder):
    # One curved patch, shared by a large instance, a mirrored one and a row of smaller copies.
    path = fixture(folder, "lod.gltf")
    data = json.loads(path.read_text())
    n = 16
    uv = [(x / n, y / n) for y in range(n + 1) for x in range(n + 1)]
    vertices = b"".join(struct.pack("<3f", x - .5, y - .5, (x - .5)**2 + (y - .5)**2) for x, y in uv)
    coords = b"".join(struct.pack("<2f", *p) for p in uv)
    indices = bytearray()
    for y in range(n):
        for x in range(n):
            i = y * (n + 1) + x
            indices.extend(struct.pack("<6H", i, i + 1, i + n + 2, i, i + n + 2, i + n + 1))
    blob = vertices + coords + indices
    (folder / "lod.bin").write_bytes(blob)
    data["buffers"] = [{"uri": "lod.bin", "byteLength": len(blob)}]
    data["bufferViews"] = [{"buffer": 0, "byteOffset": start, "byteLength": len(part)}
                           for start, part in [(0, vertices), (len(vertices), coords),
                                               (len(vertices) + len(coords), indices)]]
    data["accessors"][0].update(count=len(uv), max=[.5, .5, .5])
    data["accessors"][1]["count"] = len(uv)
    data["accessors"].append({"bufferView": 2, "componentType": 5123, "count": n * n * 6, "type": "SCALAR"})
    data["meshes"][0]["primitives"][0]["indices"] = 2
    data["nodes"] = [{"mesh": 0, "translation": [-.55, 0, 0]},
                     {"mesh": 0, "translation": [.35, 0, 0], "scale": [-.5, .4, .5]}]
    data["nodes"].extend({"mesh": 0, "translation": [.8 + .04 * x, .04 * (y - 4), 0],
                          "scale": [.034, .034, .034]} for x in range(7) for y in range(10))
    data["scenes"][0]["nodes"] = list(range(len(data["nodes"])))
    path.write_text(json.dumps(data))
    return path


def check_lod(exe, folder):
    path = lod_fixture(folder)

    def shot(name, *options, levels=None, cpu=False):
        return render(exe, path, variant=f"-{name}", instances=72, commands=0 if cpu else 3,
                      options=options, lod=levels)

    reference = shot("cpu", "--cpu-culling", "--lod", cpu=True)
    full = shot("full", "--lod-pixels", ".01", levels="72/0/0")
    if difference(exe, reference, full, folder / "lod-full-diff.png", 0, 15)["changed"]:
        raise RuntimeError("LOD0 differs from CPU geometry")

    # The same batch spans two workgroup iterations and all three LODs.
    mixed = shot("mixed", "--lod-pixels", "1.5", levels="1/1/70")
    for mode in ("--no-bindless", "--hiz", "--temporal-hiz"):
        result = shot(mode[2:], "--lod-pixels", "1.5", mode, "--frames-in-flight", "2", levels="1/1/70")
        if difference(exe, mixed, result, folder / f"lod{mode}.png", 0, 15)["changed"]:
            raise RuntimeError(f"GPU LOD partition differs with {mode}")

    # Reuse the same slots while the camera retreats. Both high-detail commands must become empty.
    camera = folder / "lod.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 0 0 18 -90 0 0 1\n1 0 0 18 -90 0 0 0\n")
    playback = ("--camera-play", camera, "--fps", "60")
    far = shot("far", "--lod-pixels", "1.5", *playback, levels="0/0/72")
    camera.write_text("EugenixCamera 1 84 4\n0 0 0 4.65 -90 0 0 1\n.06 0 0 4.65 -90 0 0 0\n"
                      ".10 0 0 18 -90 0 0 0\n1 0 0 18 -90 0 0 0\n")
    moved = shot("moved", "--temporal-hiz", "--lod-pixels", "1.5", *playback, "--frames-in-flight", "2",
                 levels="1/1/70")
    if difference(exe, far, moved, folder / "lod-motion.png", 0, 15)["changed"]:
        raise RuntimeError("Stale draw or incorrect LOD after camera movement")


def check_lod_transitions(exe, folder):
    path = folder / "lod.gltf"
    camera = folder / "transition.cam"

    def move(z, cut=0):
        camera.write_text("EugenixCamera 1 84 4\n0 0 0 4.65 -90 0 0 1\n.06 0 0 4.65 -90 0 0 0\n"
                          f".075 0 0 {z} -90 0 0 {cut}\n1 0 0 {z} -90 0 0 0\n")

    def capture(tag, *args, frame=8, pixels="1.5", fade=None):
        options = ("--camera-play", camera, "--fps", "60", "--lod-pixels", pixels, *args)
        return render(exe, path, variant=f"-transition-{tag}", instances=72, commands=3,
                      options=options, lod="1/1/70", frame=frame, fade=fade)

    def match(a, b, tag):
        if difference(exe, a, b, folder / f"{tag}-delta.png", 0, 15)["changed"]:
            raise RuntimeError(f"LOD transition mismatch: {tag}")

    move(18)
    smooth = "--lod-smooth"
    mid = capture("mid", smooth, "--frames-in-flight", "1", fade=True)
    for mode in ("--no-bindless", "--hiz", "--temporal-hiz"):
        result = capture(mode[2:], smooth, mode, "--frames-in-flight", "2", fade=True)
        match(mid, result, f"fade{mode}")

    match(capture("sun", smooth, "--shadow-lod", fade=True),
          capture("sun-temporal", smooth, "--shadow-lod", "--temporal-hiz", fade=True), "sun-fade")
    far = capture("discrete")
    # The large patch crosses both thresholds, so allow both 150 ms transitions to finish.
    match(far, capture("done", smooth, frame=28, fade=True), "settled")
    move(18, cut=1)
    match(far, capture("cut", smooth, "--temporal-hiz", fade=False), "cut-reset")

    # The mirrored instance crosses the discrete LOD1/2 boundary, but stays inside the band.
    move(5.1)
    held = capture("held", smooth, frame=18, fade=False)
    match(held, capture("fine", pixels="1.35", frame=18), "hysteresis")

    # Only the mirrored instance changes here. For complementary masks every pixel
    # in the intermediate frame belongs to exactly one of the two endpoint images.
    move(6.25)
    fine = capture("start", pixels="1.12")
    coarse = capture("end")
    blend = capture("blend", smooth)
    def changed(a, b, name):
        return difference(exe, a, b, folder / f"mask-{name}.png", 0, 15)["changed"]

    total = changed(fine, coarse, "endpoints")
    before = changed(fine, blend, "before")
    after = changed(blend, coarse, "after")
    if before + after != total or (total and not min(before, after)):
        raise RuntimeError(f"Non-complementary LOD masks: {before} + {after} != {total}")
    print(f"LOD mask pixels: {before} + {after} = {total}", flush=True)


def check_shadow_lod(exe, folder):
    path = folder / "lod.gltf"

    def shot(tag, texels, levels, *args):
        return render(exe, path, variant=f"-sun-{tag}", instances=72, commands=3,
                      options=("--shadow-lod-texels", texels, *args), shadow_lod=levels,
                      expected=("glTF LOD | enabled 0 | budget 0.000 px | levels 72/0/0 | triangles 36864",))

    reference = render(exe, path, variant="-sun-cpu", instances=72, options=("--cpu-culling", "--shadow-lod"),
                       expected=("glTF shadow LOD | enabled 0 | budget 1.000 texels | levels 72/0/0 | triangles 36864",))
    full = shot("fine", ".01", "72/0/0")
    if difference(exe, reference, full, folder / "sun-full-diff.png", 0, 15)["changed"]:
        raise RuntimeError("Shadow LOD0 differs from CPU geometry")

    mixed = shot("mixed", "2", "1/1/70")
    for mode in ("--no-bindless", "--hiz", "--temporal-hiz"):
        result = shot(mode[2:], "2", "1/1/70", mode, "--frames-in-flight", "2")
        if difference(exe, mixed, result, folder / f"sun{mode}.png", 0, 15)["changed"]:
            raise RuntimeError(f"Shadow LOD partition differs with {mode}")
    shot("coarse", "64", "0/0/72")

    # All casters leave the camera frustum, but the orthographic sun still sees them.
    camera = folder / "sun.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 9 0 4.65 -90 0 0 1\n1 9 0 4.65 -90 0 0 0\n")
    render(exe, path, variant="-sun-outside", instances=72, commands=3, lod="0/0/0", shadow_lod="1/1/70",
           options=("--shadow-lod-texels", "2", "--lod-smooth", "--temporal-hiz", "--camera-play", camera,
                    "--fps", "60"))


def check_shadow_cache(exe, folder):
    path = folder / "lod.gltf"
    camera = folder / "shadow-cache.cam"
    camera.write_text("EugenixCamera 1 84 4\n0 0 0 4.65 -90 0 0 1\n.06 0 0 4.65 -90 0 0 0\n"
                      ".10 0 0 6.25 -90 0 0 0\n1 0 0 6.25 -90 0 0 0\n")
    common = ("--shadow-lod-texels", "2", "--lod-smooth", "--lod-pixels", "1.5",
              "--camera-play", camera, "--fps", "60")

    # Reuse across frame slots and camera LOD transitions. A moving caster must redraw each frame.
    for name, mode, slots in (("temporal", "--temporal-hiz", "2"), ("prepass", "--hiz", "1"),
                              ("fixed", "--no-bindless", "2"), ("cpu", "--cpu-culling", "1"),
                              ("moving", "--spin", "2")):
        options = (*common, mode, "--frames-in-flight", slots)
        reference = render(exe, path, variant=f"-redraw-{name}", instances=72, options=options)
        cached = render(exe, path, variant=f"-cache-{name}", instances=72,
                        options=(*options, "--shadow-cache"))
        if difference(exe, reference, cached, folder / f"cache-{name}-diff.png", 0, 15)["changed"]:
            raise RuntimeError(f"Cached shadow map differs from redraw ({name})")
    print("Shadow reuse matches redraw during playback, camera LOD transitions and rotation", flush=True)


def check_split_shadows(exe, folder):
    path = folder / "lod.gltf"
    # Every copy shares a single mesh/material batch. Only the centre subtree rotates.
    for name, mode, slots in (("temporal", "--temporal-hiz", "2"), ("prepass", "--hiz", "1"),
                              ("fixed", "--no-bindless", "2"), ("cpu", "--cpu-culling", "1")):
        options = ("--grid", "--spin", "--shadow-lod", "--lod-smooth", mode, "--frames-in-flight", slots)
        reference = render(exe, path, variant=f"-all-{name}", instances=72, options=options)
        split = render(exe, path, variant=f"-split-{name}", instances=72, options=(*options, "--shadow-split"),
                       expected=("glTF shadow cache | render | hits 0 | builds 1 |",
                                 "glTF shadow cache | restore | hits 1 | builds 1 |",
                                 "glTF shadow split | static 576 | dynamic 72 | restored 1"))
        if difference(exe, reference, split, folder / f"split-{name}-diff.png", 0, 15)["changed"]:
            raise RuntimeError(f"Static and dynamic shadows differ from redraw ({name})")

    # A single subtree should keep the one-map path, with and without motion.
    render(exe, path, variant="-only-dynamic", instances=72, options=("--shadow-split", "--spin"),
           expected=("glTF shadow cache | render | hits 0 | builds 2 |",))
    render(exe, path, variant="-only-static", instances=72, options=("--shadow-split",),
           expected=("glTF shadow cache | reuse | hits 1 | builds 1 | shadow draws 0",))
    print("Split shadow depth matches full redraw for 576 static and 72 rotating instances", flush=True)


def check_cascades(exe, folder):
    path = folder / "lod.gltf"
    camera = folder / "csm.cam"
    # Small translations cross different snapped tile boundaries. The far projection stays fixed.
    camera.write_text("EugenixCamera 1 84 5\n0 0 0 1 -90 0 0 1\n.08 0 0 1 -90 0 0 0\n"
                      ".2 .07 0 1 -90 0 0 0\n.32 .09 .01 .95 -90 0 0 0\n1 .09 .01 .95 -90 0 0 0\n")
    common = ("--grid", "--camera-play", camera, "--fps", "60", "--frames-in-flight", "2")

    def capture(tag, *args, expected=()):
        return render(exe, path, variant=f"-csm-{tag}", instances=72, options=(*common, *args),
                      frame=24, expected=expected)

    def match(a, b, name):
        if difference(exe, a, b, folder / f"csm-{name}-diff.png", 0, 15)["changed"]:
            raise RuntimeError(f"Cascade mismatch: {name}")

    cpu = capture("cpu", "--csm", "--cpu-culling")
    match(cpu, capture("gpu", "--csm"), "cpu-gpu")
    debug = capture("debug", "--csm-view")
    if not difference(exe, cpu, debug, folder / "csm-overlay.png", 0, 15)["changed"]:
        raise RuntimeError("Missing cascade overlay")

    for name, mode in (("temporal", "--temporal-hiz"), ("prepass", "--hiz"), ("fixed", "--no-bindless")):
        options = ("--csm", "--shadow-lod", "--lod-smooth", mode)
        redraw = capture(name, *options, expected=("glTF CSM tile 0", "glTF CSM tile 1", "glTF CSM tile 2"))
        cached = capture(name + "-cache", *options, "--shadow-cache",
                         expected=("| rebuild mask 2 |", "| rebuild mask 4 |"))
        match(redraw, cached, name)
    moving = ("--csm", "--spin", "--shadow-lod", "--lod-smooth", "--temporal-hiz")
    match(capture("spin", *moving), capture("split", *moving, "--shadow-split",
          expected=("| rebuild mask 2 |", "| rebuild mask 4 |", "glTF shadow split |")), "split")
    soft = (*moving, "--pcss-radius", "1")
    match(capture("soft-spin", *soft), capture("soft-split", *soft, "--shadow-split",
          expected=("glTF PCSS | sun radius 1.000 deg", "glTF shadow split |")), "soft-split")
    print("Three shadow cascades match full redraw after independent near and middle updates", flush=True)


def check_pcss(exe, folder):
    # Project the same small triangle onto a larger one at two separations.
    # A wider sun should affect the distant shadow much more than the contact edge.
    path = fixture(folder, "penumbra.gltf")
    scene = json.loads(path.read_text())
    scene["nodes"] = [{"mesh": 0, "scale": [2, 2, 1]},
                      {"mesh": 0, "scale": [.36, .36, 1]}]
    scene["scenes"][0]["nodes"] = [0, 1]
    camera = folder / "penumbra.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 .18 -.32 .6 -90 0 0 1\n1 .18 -.32 .6 -90 0 0 0\n")

    def capture(tag, *args):
        return render(exe, path, variant="-" + tag, options=args)

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"{name}-diff.png", 0, 15)["changed"]

    def spread(name, gap):
        scene["nodes"][1]["translation"] = [.15 - .7 * gap, -.25 + .88 * gap, gap]
        path.write_text(json.dumps(scene))
        narrow = capture(name + "-narrow", "--pcss-radius", ".1")
        wide = capture(name + "-wide", "--pcss-radius", "2")
        return delta(narrow, wide, name)

    contact = spread("contact", .025)
    distant = spread("distant", .45)
    print(f"PCSS radius change: {contact} contact pixels, {distant} distant pixels", flush=True)
    if distant < 100 or distant < 3 * contact:
        raise RuntimeError("Expected PCSS penumbra to grow with blocker distance")

    options = ("--csm", "--camera-play", camera, "--fps", "60")
    soft = capture("soft", *options, "--pcss")
    if delta(soft, capture("pcf", *options), "soft-pcf") < 100:
        raise RuntimeError("PCSS did not change cascaded shadows")
    cached = capture("cached", *options, "--pcss-radius", ".5", "--shadow-cache", "--cpu-culling")
    if delta(soft, cached, "soft-cache"):
        raise RuntimeError("Cached CPU cascades differ from PCSS redraw")


def check_ibl(exe, folder):
    # Compare model pixels independently of sky compositing. One glTF mesh is
    # opaque and one is mirrored, plus the CPU-sorted transparent tail.
    path = folder / "mixed.gltf"
    panorama = folder / "test.hdr"
    row = bytes([220, 32, 8, 131, 160, 100, 8, 128, 16, 70, 180, 129, 8, 32, 210, 130])
    panorama.write_bytes(b"#?RADIANCE\nFORMAT=32-bit_rle_rgbe\n\n-Y 2 +X 4\n" + row * 2)

    def capture(tag, *args, source="studio"):
        return render(exe, path, variant="-ibl-" + tag, meshes=3, materials=2, instances=3, options=args,
                      expected=(f"glTF IBL | {source} | bake 1", "GGX levels 7") if source else ())

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"ibl-{name}-diff.png", 0, 15)["changed"]

    base = capture("analytic", source=None)
    studio = capture("studio", "--ibl-no-sky")
    if delta(base, studio, "model") < 100:
        raise RuntimeError("IBL did not affect the model")
    for option in ("--cpu-culling", "--no-bindless", "--temporal-hiz"):
        if delta(studio, capture(option, "--ibl-no-sky", option), option):
            raise RuntimeError(f"IBL differs with {option}")
    if delta(studio, capture("background", "--ibl"), "sky") < 1000:
        raise RuntimeError("IBL sky is missing")
    hdr = ("--ibl-hdr", panorama, "--ibl-no-sky")
    reference = capture("panorama", *hdr, source="HDR")
    for tag, args in (("yaw", ("--ibl-yaw", "150")), ("dim", ("--ibl-intensity", ".1"))):
        if delta(reference, capture(tag, *hdr, *args, source="HDR"), tag) < 100:
            raise RuntimeError(f"HDR lighting ignored {tag}")
    render(exe, path, "Expected a 2:1 Radiance HDR", options=("--ibl-hdr", path))
    print("Studio and HDR lighting, rotation, intensity, sky and transparent tail passed", flush=True)


def probe_camera(folder):
    camera = folder / "probe.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 -.47 .15 2.67 -80 -4 0 1\n1 .49 .12 2.7 -100 -4 0 0\n")
    return camera


def check_probes(exe, folder):
    path = folder / "mixed.gltf"
    camera = probe_camera(folder)

    def capture(tag, mode, *args, room=True):
        options = ("--probes", mode, "--fps", "60", "--camera-play", camera, *args)
        if room:
            options += ("--probe-room",)
        return render(exe, path, variant="-probe-" + tag, options=options, frame=19,
                      meshes=4 if room else 3, materials=8 if room else 2, instances=30 if room else 3)

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"probe-{name}-diff.png", 0, 15)["changed"]

    global_ibl = capture("global", "global")
    local = capture("local", "local")
    corrected = capture("box", "corrected")
    if delta(global_ibl, local, "local") < 100 or delta(local, corrected, "box") < 100:
        raise RuntimeError("Missing local reflection or parallax correction")
    for option in ("--cpu-culling", "--no-bindless", "--temporal-hiz"):
        if delta(corrected, capture(option, "corrected", option), option):
            raise RuntimeError(f"Local reflections differ with {option}")

    # Spin marks the whole object dynamic. The gallery is static and captured only once.
    moving = ("--spin", "--csm", "--pcss", "--temporal-hiz")
    full = capture("moving", "corrected", *moving)
    cached = capture("split", "corrected", *moving, "--shadow-split")
    if delta(full, cached, "split"):
        raise RuntimeError("Local probes changed with shadow cache mode")

    # Without the room every object is dynamic. Uncovered texels must return global IBL.
    empty = capture("empty", "corrected", "--spin", room=False)
    reference = capture("empty-global", "global", "--spin", room=False)
    if delta(empty, reference, "fallback"):
        raise RuntimeError("Empty local probes lost the global environment")
    print("Local reflections, box projection, static capture reuse and global fallback passed", flush=True)


def check_ssr(exe, folder):
    path = folder / "mixed.gltf"
    camera = probe_camera(folder)

    def capture(tag, *args, room=True, cuts=1):
        options = ("--fps", "60", "--camera-play", camera, "--probes", "corrected", *args)
        if room:
            options += ("--probe-room",)
        return render(exe, path, variant="-ssr-" + tag, options=options, frame=19, ssr_cuts=cuts,
                      meshes=4 if room else 3, materials=8 if room else 2, instances=30 if room else 3)

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"ssr-{name}-diff.png", 0, 15)["changed"]

    probes = capture("fallback")
    resolved = capture("resolved", "--ssr")
    confidence = capture("confidence", "--ssr-view")
    if delta(probes, resolved, "resolve") < 100 or delta(resolved, confidence, "view") < 100:
        raise RuntimeError("Missing screen reflections or confidence view")
    for option in ("--cpu-culling", "--no-bindless", "--hiz", "--temporal-hiz"):
        if delta(resolved, capture(option, "--ssr", option), option):
            raise RuntimeError(f"Screen reflections differ with {option}")

    # The fixture has only rough surfaces and a BLEND tail. No valid receiver means
    # bit-identical global coverage and sorted transparency after the compute pass.
    rough = capture("rough", room=False)
    if delta(rough, capture("skip", "--ssr", room=False), "skip"):
        raise RuntimeError("SSR changed a rough material, transparency or the sky")
    black = capture("no-hits", "--ssr-view", room=False)
    if delta(black, confidence, "confidence") < 100:
        raise RuntimeError("No reflective pixels in the SSR confidence view")
    print("SSR hits, rough fallback, transparent tail and CPU/GPU equivalence passed", flush=True)

    spatial = capture("spatial", "--ssr-spatial")
    temporal = capture("temporal", "--ssr-temporal")
    if delta(resolved, spatial, "spatial") < 100 or delta(spatial, temporal, "temporal") < 100:
        raise RuntimeError("Missing spatial filtering or temporal accumulation on camera motion")
    for option in ("--cpu-culling", "--no-bindless", "--temporal-hiz"):
        image = capture("history" + option, "--ssr-temporal", option)
        diff = difference(exe, temporal, image, folder / f"history{option}-diff.png", 0, 15)
        # A few one-code-value differences at subpixel edges can survive reprojection
        # across CPU vs indirect draw order. Keep all GPU comparisons bit-exact.
        if option == "--cpu-culling" and diff["peak"] <= 1 and diff["changed"] <= 16:
            continue
        if diff["changed"]:
            raise RuntimeError(f"Temporal reflections differ with {option}: {diff}")
    if delta(rough, capture("history-skip", "--ssr-temporal", room=False), "history-skip"):
        raise RuntimeError("Filtered SSR changed a rough material, transparency or the sky")
    moving = ("--ssr-temporal", "--spin", "--temporal-hiz", "--shadow-split")
    single = capture("single", *moving, "--frames-in-flight", "1")
    double = capture("double", *moving, "--frames-in-flight", "2")
    if delta(single, double, "flight"):
        raise RuntimeError("Reflection history depends on the frame slot")

    # Hold the camera still. Only the rotating model should write nonzero vectors.
    camera.write_text("EugenixCamera 1 84 2\n0 -.47 .15 2.67 -80 -4 0 1\n1 -.47 .15 2.67 -80 -4 0 0\n")
    still = capture("still", "--motion-view")
    if still is not None:
        spin = capture("spin", "--motion-view", "--spin")
        if delta(black, still, "stationary") or delta(still, spin, "rotation") < 100:
            raise RuntimeError("Incorrect motion for a stationary camera and rotating mesh")
        for option in (("--cpu-culling",), ("--no-bindless",), ("--temporal-hiz", "--frames-in-flight", "1")):
            tag = "spin" + option[0]
            if delta(spin, capture(tag, "--motion-view", "--spin", *option), tag):
                raise RuntimeError(f"Instance motion changed with {option}")

        # Both algorithms share the raster motion vectors, but only TAA removes jitter.
        taa = (*moving, "--taa")
        first = capture("taa-single", *taa, "--frames-in-flight", "1")
        second = capture("taa-double", *taa, "--frames-in-flight", "2")
        if delta(first, second, "taa-flight"):
            raise RuntimeError("TAA with temporal SSR depends on the frame slot")
        if delta(spin, capture("taa-debug", "--taa", "--motion-view", "--spin"), "taa-debug"):
            raise RuntimeError("TAA jitter contaminated the motion diagnostic")

        # Check that the temporal pass actually consumes the vectors. A glossy moving
        # receiver changes SSR confidence even when the camera is fixed.
        data = json.loads(path.read_text())
        data["materials"][0]["pbrMetallicRoughness"].update(roughnessFactor=.18, metallicFactor=.9)
        path = folder / "glossy.gltf"
        path.write_text(json.dumps(data))
        baseline = capture("camera", "--ssr-camera-only", "--spin", "--ssr-view")
        tracked = capture("tracked", "--ssr-temporal", "--spin", "--ssr-view")
        if not difference(exe, baseline, tracked, folder / "ssr-reprojection-diff.png", 8, 15)["changed"]:
            raise RuntimeError("Object motion did not affect the glossy receiver")
        path = folder / "mixed.gltf"

    # Cut at frame 19. With no valid prior samples the same pose must match spatial-only.
    camera.write_text("EugenixCamera 1 84 3\n0 -.47 .15 2.67 -80 -4 0 1\n"
                      ".31 .49 .12 2.7 -100 -4 0 1\n1 -.25 .16 2.6 -85 -3 0 0\n")
    cut = capture("cut", "--ssr-temporal", cuts=2)
    if delta(cut, capture("fresh", "--ssr-spatial"), "cut"):
        raise RuntimeError("Reflection history leaked across a camera cut")
    if still is not None and delta(black, capture("cut-motion", "--motion-view", "--spin", cuts=2), "cut-motion"):
        raise RuntimeError("Object motion leaked across a camera cut")
    capture("camera-only", "--ssr-camera-only", "--spin", cuts=2)
    print("Spatial and temporal SSR, motion vectors, frame slots and camera cut passed", flush=True)


def check_taa(exe, folder):
    path = folder / "mixed.gltf"
    camera = probe_camera(folder)

    def capture(tag, *args, cuts=1):
        return render(exe, path, meshes=3, materials=2, instances=3, variant="-taa-" + tag,
                      options=("--fps", "60", "--camera-play", camera, *args), frame=19, ssr_cuts=cuts)

    def compare(a, b, tag):
        return difference(exe, a, b, folder / f"taa-{tag}-diff.png", 0, 15)

    # Standalone forward without IBL or SSR, including a mirrored instance and BLEND.
    raw = capture("raw", "--spin")
    reference = capture("filtered", "--taa", "--spin")
    if compare(raw, reference, "resolve")["changed"] < 100:
        raise RuntimeError("Missing temporal anti-aliasing")
    for option in ("--cpu-culling", "--no-bindless", "--hiz", "--temporal-hiz"):
        image = capture(option, "--taa", "--spin", option)
        diff = compare(reference, image, option)
        if diff["changed"]:
            raise RuntimeError(f"TAA changed with {option}: {diff}")

    # Sharpening is presentation-only. Even a maximum setting must leave
    # every history contribution unchanged across the entire animation.
    smooth = capture("smooth", "--taa-sharpness", "0", "--spin")
    if compare(reference, smooth, "sharpening")["changed"] < 100:
        raise RuntimeError("Missing display sharpening")
    view = ("--taa-weights", "--spin")
    weights = capture("weights", *view, "--taa-sharpness", "0")
    sharp = capture("weights-sharp", *view, "--taa-sharpness", "1")
    if compare(weights, sharp, "feedback")["changed"]:
        raise RuntimeError("Sharpening changed the temporal history")
    basic = capture("weights-basic", *view, "--taa-anti-ghost", "0")
    if compare(weights, basic, "rejection")["changed"] < 100:
        raise RuntimeError("Anti-ghosting did not affect history weights")
    zero = capture("weights-zero", *view, "--taa-history", "0")
    if compare(weights, zero, "weights")["changed"] < 100:
        raise RuntimeError("Missing TAA weight visualization")

    # The first sample after a cut must have zero jitter and no inherited coverage.
    camera.write_text("EugenixCamera 1 84 3\n0 -.47 .15 2.67 -80 -4 0 1\n"
                      ".31 .49 .12 2.7 -100 -4 0 1\n1 .49 .12 2.7 -100 -4 0 0\n")
    if compare(zero, capture("weights-cut", *view, cuts=2), "weights-cut")["changed"]:
        raise RuntimeError("TAA reused history on a camera cut")
    cut = capture("cut", "--taa", "--ibl", cuts=2)
    camera.write_text("EugenixCamera 1 84 2\n0 .49 .12 2.7 -100 -4 0 1\n1 .49 .12 2.7 -100 -4 0 0\n")
    fresh = render(exe, path, meshes=3, materials=2, instances=3, variant="-taa-fresh",
                   options=("--fps", "60", "--camera-play", camera, "--taa", "--ibl"), frame=0)
    if compare(cut, fresh, "cut")["changed"]:
        raise RuntimeError("TAA retained previous color, coverage or jitter across a camera cut")

    # Same static scene and Halton phase. A purely spatial filter would return identical pixels.
    def phase(frame):
        return render(exe, path, meshes=3, materials=2, instances=3, variant=f"-taa-phase-{frame}",
                      options=("--fps", "60", "--camera-play", camera, "--taa"), frame=frame)

    if compare(phase(1), phase(9), "accumulation")["changed"] < 100:
        raise RuntimeError("TAA did not accumulate subpixel samples")
    print("TAA, display sharpening, anti-ghosting, transparency, camera cut and CPU/GPU equivalence passed", flush=True)


def check_gtao(exe, folder):
    path = folder / "mixed.gltf"
    camera = probe_camera(folder)

    def capture(tag, *args, cuts=1, room=True):
        options = ("--fps", "60", "--camera-play", camera, "--spin", *args)
        if room:
            options += ("--probe-room",)
        return render(exe, path, variant="-gtao-" + tag, options=options, frame=19, ssr_cuts=cuts,
                      meshes=4 if room else 3, materials=8 if room else 2, instances=30 if room else 3)

    def changed(a, b, name):
        return difference(exe, a, b, folder / f"gtao-{name}-diff.png", 0, 15)["changed"]

    base = capture("base")
    shaded = capture("shaded", "--gtao")
    if changed(base, shaded, "shading") < 100:
        raise RuntimeError("Missing indirect diffuse occlusion")
    if changed(base, capture("zero", "--gtao-strength", "0"), "zero"):
        raise RuntimeError("Zero-strength GTAO changed HDR composition")
    for option in ("--cpu-culling", "--no-bindless", "--temporal-hiz", "--frames-in-flight"):
        extra = ("1",) if option == "--frames-in-flight" else ()
        if changed(shaded, capture(option, "--gtao", option, *extra), option):
            raise RuntimeError(f"GTAO changed with {option}")

    # Keep the sampling phase identical. Only history is disabled in the second run.
    filtered = capture("filtered", "--gtao-view")
    current = capture("current", "--gtao-view", "--gtao-history", "0")
    if changed(filtered, current, "history") < 100:
        raise RuntimeError("GTAO did not accumulate samples")
    capture("standalone", "--gtao", room=False)
    capture("spatial", "--gtao-spatial", room=False)

    # Six MRTs, one shared velocity. Exercise both camera passes and frame slots.
    shared = ("--ssr-temporal", "--taa", "--gtao")
    combined = capture("combined", *shared, "--frames-in-flight", "2")
    if combined is not None:
        early = capture("early", *shared, "--temporal-hiz", "--frames-in-flight", "1")
        if changed(combined, early, "combined"):
            raise RuntimeError("Shared GTAO, SSR and TAA changed with temporal Hi-Z or frame slot")

    camera.write_text("EugenixCamera 1 84 3\n0 -.47 .15 2.67 -80 -4 0 1\n"
                      ".31 .49 .12 2.7 -100 -4 0 1\n1 .49 .12 2.7 -100 -4 0 0\n")
    cut = capture("cut", "--gtao-view", cuts=2)
    fresh = capture("fresh", "--gtao-view", "--gtao-spatial")
    if changed(cut, fresh, "cut"):
        raise RuntimeError("GTAO retained history or noise phase on a camera cut")
    print("GTAO, reprojection, reset, composition and CPU/GPU equivalence passed", flush=True)


def check_contacts(exe, folder):
    path = folder / "mixed.gltf"
    camera = probe_camera(folder)

    def capture(tag, *args, room=True):
        options = ("--fps", "60", "--camera-play", camera, "--spin", *args)
        if room:
            options += ("--probe-room",)
        return render(exe, path, variant="-contact-" + tag, options=options, frame=19,
                      meshes=4 if room else 3, materials=8 if room else 2, instances=30 if room else 3)

    def changed(a, b, name):
        return difference(exe, a, b, folder / f"contact-{name}-diff.png", 0, 15)["changed"]

    base = capture("base")
    shaded = capture("shaded", "--contact-shadows")
    if changed(base, shaded, "lighting") < 10:
        raise RuntimeError("Contact shadows did not change sunlight")
    if changed(base, capture("zero", "--contact-strength", "0"), "zero"):
        raise RuntimeError("Zero contact strength changed the image")
    mask = capture("mask", "--contact-view")
    for option in ("--cpu-culling", "--no-bindless", "--temporal-hiz"):
        if changed(mask, capture(option, "--contact-view", option), option):
            raise RuntimeError(f"Contact mask differs with {option}")
    for option, value in (("--contact-strength", "0"), ("--contact-length", ".02"), ("--contact-thickness", ".005")):
        if changed(mask, capture(option, "--contact-view", option, value), option) < 10:
            raise RuntimeError(f"Contact mask ignored {option}")

    # Exercise analytic lighting without probes or motion, then the seven-attachment path.
    capture("analytic", "--contact-shadows", room=False)
    shared = ("--ssr-temporal", "--taa", "--gtao", "--contact-shadows", "--pcss", "--csm")
    full = capture("full", *shared, "--frames-in-flight", "2")
    if full is not None:
        early = capture("early", *shared, "--frames-in-flight", "1", "--temporal-hiz")
        if changed(full, early, "combined"):
            raise RuntimeError("Contact shadows depend on frame slot or temporal Hi-Z")
    print("Contact shadows, mask, controls and CPU/GPU equivalence passed", flush=True)


def check_physical_sky(exe, folder):
    path = folder / "mixed.gltf"
    camera = folder / "sky.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 0 5 0 -90 11 0 1\n1 0 5 0 -90 11 0 0\n")

    def capture(tag, *args):
        return render(exe, path, variant="-sky-" + tag, options=("--physical-sky", *args),
                      meshes=3, materials=2, instances=3, frame=19,
                      expected=("glTF IBL | physical sky | bake 1", "LUT 256x128"))

    def compare(a, b, name):
        return difference(exe, a, b, folder / f"sky-{name}-diff.png", 0, 15)

    # The disc is camera-only. Aim into empty sky and move the sun across the frame.
    for azimuth in (-100, -80):
        args = ("--fps", "60", "--camera-play", camera, "--sun-azimuth", str(azimuth), "--sun-elevation", "11")
        visible = capture(str(azimuth), *args)
        hidden = capture(f"hidden{azimuth}", *args, "--sky-no-disc")
        delta = compare(visible, hidden, f"disc{azimuth}")
        if not 10 < delta["changed"] < 1000:
            raise RuntimeError(f"Unexpected solar disc footprint: {delta}")
        x0, y0, x1, y1 = delta["bounds"]
        if ((x0 + x1 > delta["width"]) != (azimuth > -90) or x1 - x0 > 25 or y1 - y0 > 25):
            raise RuntimeError(f"Solar disc did not follow azimuth: {delta}")

    # Hide the environment background to isolate changes on actual materials.
    model = capture("lit", "--ibl-no-sky")
    studio = render(exe, path, variant="-sky-studio", options=("--ibl-no-sky",), frame=19,
                    meshes=3, materials=2, instances=3)
    if compare(studio, model, "lighting")["changed"] < 100:
        raise RuntimeError("Physical sky did not affect surface lighting")
    if compare(model, capture("no-disc", "--ibl-no-sky", "--sky-no-disc"), "no-disc")["changed"]:
        raise RuntimeError("Solar disc entered the lighting integrals")
    if compare(model, capture("low", "--ibl-no-sky", "--sun-elevation", "1"), "low")["changed"] < 100:
        raise RuntimeError("Sun elevation did not affect the model")

    args = ("--probes", "corrected", "--spin", "--taa", "--volumetrics", "--csm")
    full = capture("full", *args, "--frames-in-flight", "2")
    early = capture("early", *args, "--frames-in-flight", "1", "--temporal-hiz")
    if compare(full, early, "combined")["changed"]:
        raise RuntimeError("Physical sky depends on temporal Hi-Z or frame slot")
    print("Physical sky, solar disc direction, lighting and local probes passed", flush=True)


def check_clouds(exe, folder):
    path = folder / "mixed.gltf"
    camera = folder / "clouds.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 0 2 0 -90 28 0 1\n1 0 2 0 -90 28 0 0\n")

    def capture(tag, *args, frame=19, visible=True):
        return render(exe, path, variant="-clouds-" + tag, options=("--fps", "60", *args),
                      meshes=3, materials=2, instances=3, frame=frame,
                      expected=("glTF clouds |", "noise builds 1") if visible else ())

    def compare(a, b, name):
        return difference(exe, a, b, folder / f"clouds-{name}-diff.png", 0, 15)["changed"]

    sky = ("--camera-play", camera, "--sky-no-disc")
    clear = capture("clear", *sky, visible=False)
    zero = capture("zero", *sky, "--cloud-cover", "0", visible=False)
    if compare(clear, zero, "clear"):
        raise RuntimeError("Zero coverage changed the physical sky")
    frozen = capture("frozen", *sky, "--cloud-speed", "0")
    if compare(clear, frozen, "visible") < 1000:
        raise RuntimeError("Missing clouds above the horizon")
    if compare(frozen, capture("later", *sky, "--cloud-speed", "0", frame=39), "paused"):
        raise RuntimeError("Clouds moved in still air")
    if compare(frozen, capture("wind", *sky, "--cloud-speed", "100"), "wind") < 1000:
        raise RuntimeError("Clouds did not follow the wind")

    # Hide the sky and isolate direct illumination of the actual geometry.
    lit = ("--ibl-no-sky", "--sun-azimuth", "80", "--sun-elevation", "35")
    ref = capture("ref", *lit, "--physical-sky", visible=False)
    cast = capture("cast", *lit, "--cloud-cover", ".84", visible=False)
    off = capture("off", *lit, "--cloud-no-shadows", visible=False)
    if compare(ref, cast, "cast") < 100 or compare(ref, off, "off"):
        raise RuntimeError("Cloud shadows failed to isolate direct light")
    fog = ("--cloud-cover", ".78", "--volume-view", "visibility", "--volume-no-shadows")
    shadow = capture("fog", *fog, visible=False)
    if compare(shadow, capture("fog-off", *fog, "--cloud-no-shadows", visible=False), "fog") < 1000:
        raise RuntimeError("Cloud shadows did not reach the fog")

    options = ("--clouds", "--taa", "--csm", "--volumetrics", "--probes", "corrected")
    full = capture("full", *options, "--frames-in-flight", "2")
    early = capture("early", *options, "--frames-in-flight", "1", "--temporal-hiz")
    if compare(full, early, "combined"):
        raise RuntimeError("Moving clouds depend on frame slot or temporal Hi-Z")
    print("Cloud coverage, motion, surface and volume shadows passed", flush=True)


def check_god_rays(exe, folder):
    path = folder / "mixed.gltf"
    camera = Path(__file__).parent / "Benchmark" / "GltfClouds.cam"

    def capture(tag, *args, mapped=False, room=False):
        options = ("--fps", "60", "--camera-play", camera, "--spin", *args)
        if room:
            options += ("--probe-room",)
        expected = ("glTF cloud shadow | builds 1 | map 512x512",) if mapped else ()
        return render(exe, path, variant="-shafts-" + tag, options=options, frame=19, expected=expected,
                      meshes=4 if room else 3, materials=8 if room else 2, instances=30 if room else 3)

    def changed(a, b, name):
        return difference(exe, a, b, folder / f"shafts-{name}-diff.png", 0, 15)["changed"]

    sky = ("--clouds", "--sun-azimuth", "-96", "--sun-elevation", "20", "--volume-density", ".009")
    base = capture("base", *sky)
    if changed(base, capture("zero", *sky, "--shaft-strength", "0"), "disabled"):
        raise RuntimeError("Zero shaft strength changed stage 26")
    combined = (*sky, "--god-rays", "--taa", "--csm", "--shadow-split")
    full = capture("full", *combined, "--frames-in-flight", "2", mapped=True)
    early = capture("early", *combined, "--temporal-hiz", "--frames-in-flight", "1", mapped=True)
    if changed(full, early, "combined"):
        raise RuntimeError("God rays depend on frame slot or temporal Hi-Z")

    # Isolate the moving deck from geometry and extinction.
    view = (*sky, "--god-rays", "--volume-no-shadows", "--volume-view")
    mask = capture("mask", *view, "visibility", mapped=True)
    open_sky = capture("open", *view, "visibility", "--cloud-no-shadows")
    if changed(mask, open_sky, "shadows") < 1000:
        raise RuntimeError("Cloud map did not occlude the light")
    if changed(mask, capture("wind", *view, "visibility", "--cloud-speed", "115", mapped=True), "wind") < 1000:
        raise RuntimeError("Cached cloud map ignored wind")
    depth = capture("depth", *view, "transmittance", mapped=True)
    if changed(depth, capture("unlit", *view, "transmittance", "--cloud-no-shadows"), "extinction"):
        raise RuntimeError("Cloud occlusion changed extinction")
    # The low sun must not divide by zero in the cloud projection.
    capture("horizon", "--clouds", "--sun-elevation", "0", "--god-rays")

    local = ("--god-rays", "--volume-view", "scatter", "--csm")
    lit = capture("local", *local, room=True)
    if changed(lit, capture("clear", *local, "--volume-no-shadows", room=True), "casters") < 100:
        raise RuntimeError("God rays ignored geometry")
    print("Light shafts, moving cloud map, geometry and frame-slot equivalence passed", flush=True)


def check_exposure(exe, folder):
    path = folder / "mixed.gltf"
    camera = folder / "exposure.cam"
    camera.write_text("EugenixCamera 1 84 5\n0 0 .2 5 -90 24 0 1\n.25 0 .1 2 -90 -3 0 0\n"
                      ".5 0 .1 2 -90 -3 0 0\n.75 0 .2 5 -90 24 0 0\n1 0 .2 5 -90 24 0 0\n")

    def capture(tag, *args, meter=None):
        options = ("--fps", "60", "--camera-play", camera, "--probe-room", "--physical-sky", *args)
        return render(exe, path, variant="-exposure-" + tag, options=options, frame=54,
                      meshes=4, materials=8, instances=30, meter=meter)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"exposure-{name}.png", 0, 15)["changed"]

    opts = ("--exposure-trace", "--exposure-ev", ".5", "--adapt-dark", "2", "--adapt-bright", "5", "--taa")
    readings = []
    full = capture("full", *opts, "--frames-in-flight", "2", meter=readings)
    if len(readings) < 54:
        raise RuntimeError(f"Missing GPU exposure data: {readings[-2:]}")
    previous = None
    directions = set()
    for frame, (index, ev, target, luma, gain) in enumerate(readings):
        goal = min(2.5, max(-1.5, .75 * (math.log2(.09) - luma) + .5))
        adapted = goal
        if previous is not None:
            rate = 2 if goal > previous else 5
            adapted = goal + (previous - goal) * math.exp(-rate / 60)
            if abs(previous - goal) > .05:
                directions.add(rate)
        if index != frame or not all(math.isclose(a, b, abs_tol=2e-5) for a, b in
                                    ((target, goal), (ev, adapted), (gain, 2 ** ev))):
            raise RuntimeError(f"Unexpected adaptation at frame {frame}: {ev}, {target}, {gain}")
        previous = ev
    if len(directions) != 2:
        raise RuntimeError("Exposure test did not exercise both adaptation rates")
    single = capture("single", *opts, "--frames-in-flight", "1")
    if changes(full, single, "slots"):
        raise RuntimeError("Exposure history depends on frame slot")
    if changes(full, capture("manual", "--taa"), "manual") < 1000:
        raise RuntimeError("Meter did not change display exposure")

    # Pause metering while diagnostic values replace the scene.
    debug = ("--volume-view", "visibility")
    paused = []
    diagnostic = capture("debug", *debug, "--exposure-trace", meter=paused)
    if paused or changes(diagnostic, capture("reference", *debug), "debug"):
        raise RuntimeError("Exposure changed the visibility diagnostic")
    print("Exposure compensation, adaptation rates, frame slots and diagnostics passed", flush=True)


def check_bloom(exe, folder):
    path = folder / "mixed.gltf"
    camera = folder / "bloom.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 0 .1 2 -90 -3 0 1\n1 0 .1 2 -90 -3 0 0\n")

    def capture(tag, *args, meter=None, expected=()):
        options = ("--fps", "60", "--camera-play", camera, "--probe-room", *args)
        return render(exe, path, variant="-bloom-" + tag, options=options, expected=expected,
                      meshes=4, materials=8, instances=30, meter=meter)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"bloom-{name}.png", 0, 15)["changed"]

    opts = ("--physical-sky", "--exposure-trace", "--taa", "--frames-in-flight", "2")
    before, after = [], []
    base = capture("off", *opts, meter=before)
    glow = capture("on", *opts, "--bloom", expected=("glTF HDR bloom | 6 levels",))
    lens = capture("lens", *opts, "--lens-effects", meter=after, expected=("glTF lens |",))
    if not before or before != after:
        raise RuntimeError("Bloom changed the exposure meter")
    if changes(base, glow, "visible") < 1000 or changes(glow, lens, "lens") < 100:
        raise RuntimeError("Bloom or lens contribution missing")
    zero = capture("zero", *opts, "--bloom-strength", "0", "--lens-streaks", "0", "--lens-ghosts", "0")
    if changes(base, zero, "zero"):
        raise RuntimeError("Zero bloom and lens strengths changed the scene")
    preview = capture("preview", "--bloom-view", "--bloom-threshold", ".2")
    high = capture("high", "--bloom-view", "--bloom-threshold", "8")
    if changes(preview, high, "threshold") < 1000:
        raise RuntimeError("Isolated bloom did not respond to the threshold")
    debug = ("--volume-view", "visibility")
    if changes(capture("debug", *debug), capture("paused", *debug, "--lens-effects", "--bloom-view"), "debug"):
        raise RuntimeError("Lens effects changed the visibility diagnostic")
    print("HDR bloom, lens effects, threshold, metering and diagnostic bypass passed", flush=True)


def check_grading(exe, folder):
    path = folder / "mixed.gltf"
    camera = folder / "grade.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 0 .1 2 -90 -3 0 1\n1 0 .1 2 -90 -3 0 0\n")

    def capture(tag, grade, *args, strength="1", meter=None):
        options = ("--fps", "60", "--camera-play", camera, "--probe-room", "--physical-sky", "--taa",
                   "--lens-effects", "--exposure-trace", "--grade", grade, "--grade-strength", strength, *args)
        expected = () if grade == "off" or strength == "0" or "--bloom-view" in args else (
            f"glTF grade {grade} | LUT builds 1 | intensity {float(strength):.2f}",)
        return render(exe, path, variant="-grade-" + tag, options=options, expected=expected,
                      meshes=4, materials=8, instances=30, meter=meter)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"grade-{name}.png", 0, 15)["changed"]

    before, after = [], []
    base = capture("off", "off", meter=before)
    neutral = capture("neutral", "neutral")
    zero = capture("zero", "cinema", strength="0")
    # The graded fragment variant can round isolated channels differently.
    identity = difference(exe, base, neutral, folder / "grade-neutral.png", 0, 15)
    if identity["peak"] > 1 or identity["changed"] > 16:
        raise RuntimeError(f"Neutral LUT changed the image: {identity}")
    if changes(base, zero, "zero"):
        raise RuntimeError("Zero intensity did not bypass the grading shader")
    cinema = capture("cinema", "cinema", meter=after)
    if not before or before != after:
        raise RuntimeError("Grading changed auto exposure")
    half = capture("half", "cinema", strength=".5")
    golden = capture("golden", "golden")
    noir = capture("noir", "noir")
    for a, b, name in ((base, half, "half"), (half, cinema, "full"), (cinema, golden, "golden"), (golden, noir, "noir")):
        if changes(a, b, name) < 1000:
            raise RuntimeError(f"Missing color grading response for {name}")
    preview = capture("preview", "off", "--bloom-view")
    if changes(preview, capture("paused", "noir", "--bloom-view"), "preview"):
        raise RuntimeError("Color grading changed the bloom diagnostic")
    print("Neutral LUT, strength, presets, metering and grading bypass passed", flush=True)


def check_focus(exe, folder):
    path = folder / "mixed.gltf"
    camera = Path(__file__).parent / "Benchmark" / "GltfFocus.cam"

    def capture(tag, *args, meter=None, expected=()):
        options = ("--fps", "60", "--camera-play", camera, "--probe-room", *args)
        return render(exe, path, variant="-focus-" + tag, options=options, expected=expected,
                      meshes=4, materials=8, instances=30, meter=meter)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"focus-{name}.png", 0, 15)["changed"]

    opts = ("--physical-sky", "--taa", "--lens-effects", "--exposure-trace", "--grade", "cinema")
    lens = ("--dof-pupil", "74", "--dof-radius", "18", "--bokeh-boost", "1.2")
    before, after = [], []
    base = capture("off", *opts, meter=before)
    if changes(base, capture("zero", *opts, "--dof-pupil", "0"), "zero"):
        raise RuntimeError("Zero aperture did not bypass depth of field")
    sharp = capture("subject", *opts, *lens, "--focus-distance", "1.75", meter=after,
                    expected=("glTF DOF | focus 1.750",))
    if not before or before != after:
        raise RuntimeError("Focus changed the exposure meter")
    back = capture("back", *opts, *lens, "--focus-distance", "3.2")
    hexagon = capture("hex", *opts, *lens, "--focus-distance", "1.75", "--bokeh-hex")
    if changes(base, sharp, "blur") < 1000 or changes(sharp, back, "focus") < 1000:
        raise RuntimeError("Missing depth of field or focus response")
    if changes(sharp, hexagon, "aperture") < 100:
        raise RuntimeError("Aperture shape did not change bokeh")
    paused = []
    coc = capture("coc", *opts, *lens, "--dof-view", meter=paused)
    raw = capture("raw", "--physical-sky", "--taa", *lens, "--dof-view")
    if paused or changes(coc, raw, "coc"):
        raise RuntimeError("Exposure, glow or grading changed the CoC diagnostic")
    if changes(capture("simple", "--dof"), capture("fixed", "--focus-distance", "3.2"), "simple") < 1000:
        raise RuntimeError("Missing focus response without shared depth")
    print("Depth of field, aperture shape, metering, CoC and independent depth passed", flush=True)


def check_motion_blur(exe, folder):
    path = folder / "mixed.gltf"
    camera = Path(__file__).parent / "Benchmark" / "GltfFocus.cam"

    def capture(tag, *args, track=camera, meter=None, expected=()):
        options = ("--fps", "24", "--camera-play", track, "--probe-room", *args)
        return render(exe, path, variant="-blur-" + tag, options=options, expected=expected,
                      meshes=4, materials=8, instances=30, meter=meter)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"blur-{name}.png", 0, 15)["changed"]

    opts = ("--spin", "--taa", "--lens-effects", "--exposure-trace", "--grade", "cinema", "--dof")
    shutter = ("--shutter-angle", "360", "--blur-radius", "16", "--blur-pairs", "12")
    before, after = [], []
    base = capture("off", *opts, meter=before)
    if changes(base, capture("zero", *opts, "--shutter-angle", "0"), "zero"):
        raise RuntimeError("Zero shutter did not bypass motion blur")
    blurred = capture("on", *opts, *shutter, meter=after,
                      expected=("glTF motion blur | angle 360.0 | radius 16.0 | pairs 12",))
    if not before or before != after or changes(base, blurred, "moving") < 1000:
        raise RuntimeError("Missing object motion blur or changed exposure")
    single = capture("single", *opts, *shutter, "--frames-in-flight", "1", "--temporal-hiz")
    if changes(blurred, single, "single") > 16:
        raise RuntimeError("Velocity depends on frame slot or temporal Hi-Z")

    paused = []
    velocity = capture("velocity", *opts, *shutter, "--blur-view", "velocity", meter=paused)
    raw = capture("raw", "--spin", "--taa", *shutter, "--blur-view", "velocity")
    if paused or changes(velocity, raw, "diagnostic"):
        raise RuntimeError("Camera effects changed the velocity diagnostic")
    tiles = capture("tiles", "--spin", "--blur-view", "tiles")
    neighbors = capture("neighbors", "--spin", "--blur-view", "neighbors")
    if changes(tiles, neighbors, "expansion") < 100:
        raise RuntimeError("Missing velocity tile expansion")

    # A cut on each sampled frame must suppress motion, even while the model rotates.
    cuts = folder / "shutter.cam"
    cuts.write_text("EugenixCamera 1 84 14\n" + "".join(
        f"{i / 24:.6f} -.54 .13 2.12 {-76 + i} -4 0 1\n" for i in range(14)))
    cut = capture("cut", "--spin", "--blur-view", "velocity", track=cuts)
    static = capture("static", "--taa", "--blur-view", "velocity")
    zero = capture("black", "--shutter-angle", "0", "--blur-view", "velocity")
    if changes(cut, zero, "cut") or changes(static, zero, "jitter"):
        raise RuntimeError("Camera cut or TAA jitter produced a false velocity")
    if changes(capture("still", "--spin"), capture("simple", "--spin", "--motion-blur"), "simple") < 1000:
        raise RuntimeError("Missing motion blur without temporal effects")
    print("Motion blur, velocity tiles, camera cuts, jitter and frame slots passed", flush=True)


def check_volume(exe, folder):
    path = folder / "mixed.gltf"
    camera = probe_camera(folder)

    def capture(tag, *args, room=True):
        options = ("--fps", "60", "--camera-play", camera, "--spin", *args)
        if room:
            options += ("--probe-room",)
        return render(exe, path, variant="-volume-" + tag, options=options, frame=19,
                      meshes=4 if room else 3, materials=8 if room else 2, instances=30 if room else 3)

    def changed(a, b, name):
        return difference(exe, a, b, folder / f"volume-{name}-diff.png", 0, 15)["changed"]

    base = capture("base", room=False)
    if changed(base, capture("zero", "--volume-density", "0", room=False), "zero"):
        raise RuntimeError("Zero-density fog changed the image")
    if changed(base, capture("analytic", "--volumetrics", room=False), "sky") < 100:
        raise RuntimeError("Missing volume on standalone forward geometry and sky")

    # Extinction is independent of sun occlusion. Scattered radiance is not.
    transmission = ("--volume-view", "transmittance")
    through = capture("transmission", *transmission)
    if changed(through, capture("unlit", *transmission, "--volume-no-shadows"), "extinction"):
        raise RuntimeError("Shadow visibility changed transmittance")
    if changed(through, capture("short", *transmission, "--volume-range", "1"), "range") < 100:
        raise RuntimeError("Volume ignored the distance limit")
    scatter = ("--volume-view", "scatter", "--csm")
    lit = capture("scatter", *scatter)
    if changed(lit, capture("no-shadows", *scatter, "--volume-no-shadows"), "shadow") < 100:
        raise RuntimeError("Volume ignored the directional shadow atlas")
    if changed(lit, capture("isotropic", *scatter, "--volume-anisotropy", "0"), "phase") < 100:
        raise RuntimeError("Missing anisotropic scattering")
    visibility = ("--volume-view", "visibility", "--csm")
    mask = capture("visibility", *visibility)
    if changed(mask, capture("split", *visibility, "--shadow-split"), "split"):
        raise RuntimeError("Static and dynamic casters changed volume visibility")

    shared = ("--ssr-temporal", "--taa", "--gtao", "--contact-shadows", "--volumetrics", "--pcss", "--csm")
    full = capture("full", *shared, "--frames-in-flight", "2")
    if full is not None:
        early = capture("early", *shared, "--temporal-hiz", "--frames-in-flight", "1")
        if changed(full, early, "combined"):
            raise RuntimeError("Volumetrics depend on frame slot or temporal Hi-Z")
    print("Volume extinction, sun scattering, CSM, split shadows and temporal Hi-Z passed", flush=True)


def mixed_fixture(folder):
    path = fixture(folder, "mixed.gltf")
    data = json.loads(path.read_text())
    data["meshes"].extend([deepcopy(data["meshes"][0]) for _ in range(2)])
    data["meshes"][2]["primitives"][0]["material"] = 1
    glass = deepcopy(data["materials"][0])
    glass["alphaMode"] = "BLEND"
    glass["pbrMetallicRoughness"]["baseColorFactor"] = [1, 1, 1, .6]
    data["materials"].append(glass)
    data["nodes"] = [{"mesh": 0, "translation": [-.55, 0, 0]},
                     {"mesh": 1, "translation": [.55, 0, 0], "scale": [-1, 1, 1]},
                     {"mesh": 2, "translation": [0, 0, .1]}]
    data["scenes"][0]["nodes"] = [0, 1, 2]
    path.write_text(json.dumps(data))
    return path


def terrain_image(folder, name, w, h, pixels):
    target = folder / (name + ".png")
    channels = len(pixels) // (w * h)
    stride = w * channels
    rows = b"".join(b"\0" + bytes(pixels[j*stride:(j+1)*stride]) for j in range(h))
    color = {1: 0, 3: 2, 4: 6}[channels]
    target.write_bytes(b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", struct.pack(">2I5B", w, h, 8, color, 0, 0, 0))
                       + png_chunk(b"IDAT", zlib.compress(rows)) + png_chunk(b"IEND", b""))
    return target


def forest_cameras(folder):
    static, travel = folder / "overview.cam", folder / "forest.cam"
    start = "0 2.7 0 -90 -13 0"
    static.write_text(f"EugenixCamera 1 84 2\n0 {start} 1\n2 {start} 0\n")
    travel.write_text(f"EugenixCamera 1 84 6\n0 {start} 1\n.08 4 3 0 -90 -15 0 1\n"
                      ".16 8 3 -4 -90 -15 0 1\n.24 -36 6 24 -90 -15 0 1\n"
                      f".32 {start} 1\n2 {start} 0\n")
    return static, travel


def instrument_shot(exe, boats, name, *args, rate=60, level=".15", height="0", hud="only", seconds=1):
    image = boats.with_name(name + ".png")
    command = [exe, "84", "--scene", boats, "--terrain-height", height, "--water-level", level,
               "--water-waves", "0", "--tree-count", "0", "--bush-count", "0",
               "--boat-camera", "chase", "--boat-hud", hud, "--fps", str(rate), "--visual-test",
               "--frames", str(rate * seconds), "--shot-frame", str(rate * seconds - 2), "--screenshot", image, *args]
    result = subprocess.run(command, cwd=boats.parent, stdout=subprocess.PIPE, stderr=subprocess.STDOUT,
                            timeout=max(40, rate * seconds // 12))
    log = result.stdout.decode(errors="replace")
    if result.returncode or not image.exists() or any(k in log for k in ("VUID-", "SYNC-HAZARD", "ERROR VALIDATION")):
        raise RuntimeError(f"{name}: {log[-1500:]}")
    return image, log


def boat_position(log, kind):
    match = re.search(r"glTF " + kind + r" .*?\| position ([-.\d]+) ([-.\d]+)", log)
    if not match:
        raise RuntimeError(f"Missing {kind} position")
    return tuple(map(float, match.groups()))


def check_boat_lookahead(exe, folder, adaptive=False):
    from GltfBoats import fleet

    boats = folder / "corridor.glb"
    boats.write_bytes(fleet(encounter="corridor"))
    # The short run turns back near the gates. The patrol has room for a
    # full turn outside each junction and visits both directions repeatedly.
    patrol = ("--boat-ai-waypoint", "2,1.03,.07", "--boat-ai-waypoint", "3,.17,1.27",
              "--boat-ai-waypoint", "4,-.17,-1.27")

    def run(mode, seconds, extra):
        name = f"corridor-{mode}-{seconds}" + ("-patrol" if extra else "")
        _, log = instrument_shot(exe, boats, name, "--boat-network", "corridor",
                                 "--boat-reservations", mode, "--boat-turn-control", "on", "--boat-turn-radius", ".30",
                                 "--boat-pursuit", "on", "--boat-debug", "on", "--no-ui", "--boat-colregs", "on",
                                 "--boat-autopilot", "--boat-waypoint", "1.27,.07", "--boat-ai-waypoint", "2,-1.27,-.07",
                                 "--boat-ai-waypoint", "3,.31,-1.27", "--boat-ai-waypoint", "4,-.31,1.27",
                                 "--boat-cruise", ".3", "--boat-ai-speed", ".3", "--boat-draft", ".28",
                                 "--water-current", "0,0", "--water-drag", "1.65", "--boat-side-drag", "8",
                                 *extra, rate=20, seconds=seconds, height="0")
        print(name, *re.findall(r"glTF (?:junctions|lookahead|wave|reservation|adaptive|throughput) (.*)", log), flush=True)
        if not all(token in log for token in ("| overlaps 0", "glTF collisions | impacts 0 ", "| uncoordinated 0",
                                               "| reentries 0", "| expired 0 | simultaneous", "glTF autopilot | ARRIVED",
                                               "glTF reservation | hull 1 | grants 2 ", "| links 1 2 3")):
            raise RuntimeError(f"Unsafe or incomplete corridor transit in {name}")
        if len(re.findall(r"glTF AI .*?\| reached [1-9]\d* .*?\| retries 0 ", log)) != 3:
            raise RuntimeError(f"Cross traffic failed to reach its goals in {name}")
        if extra and len(re.findall(r"glTF AI .*?\| laps [1-9]\d* ", log)) != 3:
            raise RuntimeError(f"An AI patrol stalled in {name}")
        return log

    if adaptive:
        def measure(mode, extra):
            log = run(mode, 60, extra)
            laps = [int(x) for x in re.findall(r"glTF AI .*?\| laps (\d+)", log)]
            if len(laps) != 3 or not min(laps):
                raise RuntimeError(f"Stalled patrol in {mode}: {laps}")
            queued = float(re.search(r"glTF predictive .*?\| queued ([\d.]+)", log)[1])
            count = int(re.search(r"glTF throughput \| passages (\d+)", log)[1])
            stops = int(re.search(r"glTF wave .*?\| stops (\d+)", log)[1])
            if mode == "adaptive":
                policy = re.search(r"glTF adaptive \| local (\d+) \| reserved (\d+)", log)
                ledger = re.search(r"glTF lookahead (.*)", log)
                stats = {k: int(v) for k, v in re.findall(r"\| (\w+) (\d+)", ledger[1])} if ledger else {}
                if (not policy or not stats or int(policy[2]) != stats["booked"] or
                        stats["promoted"] != stats["booked"] or not stats["promoted"] or
                        stats["expired"] + stats["cancelled"] + stats["active"] or (not extra and not int(policy[1]))):
                    raise RuntimeError(f"Invalid adaptive decisions: {stats}")
            return sum(laps), count, queued, stops

        for extra in ((), patrol):
            wave, fixed, auto = (measure(mode, extra) for mode in ("wave", "lookahead", "adaptive"))
            print("laps, passages, queued, stops:", wave, fixed, auto, flush=True)
            if (auto[0] < max(wave[0], fixed[0]) or auto[1] < max(wave[1], fixed[1]) or
                    auto[2] > min(wave[2], fixed[2]) + .05 or auto[3] > min(wave[3], fixed[3])):
                raise RuntimeError("Adaptive scheduling lost throughput or increased delays")
        return

    for seconds, extra in ((12, ()), (60, patrol)):
        baseline = run("wave", seconds, extra)
        if "glTF lookahead" in baseline:
            raise RuntimeError("Legacy wave mode reserved a second junction")
        log = run("lookahead", seconds, extra)
        row = re.search(r"glTF lookahead (.*)", log)
        stats = {k: int(v) for k, v in re.findall(r"\| (\w+) (\d+)", row[1])} if row else {}
        if (stats.get("promoted", 0) < (4 if extra else 2) or stats["promoted"] != stats["booked"] or
                stats["deferred"] < 2 or stats["expired"] + stats["cancelled"] + stats["active"]):
            raise RuntimeError(f"Unexpected corridor reservations at {seconds}s: {stats}")
        stops = [int(re.search(r"glTF wave .*?\| stops (\d+)", text)[1]) for text in (baseline, log)]
        if stops[1] >= stops[0]:
            raise RuntimeError(f"No reduction in stops at {seconds}s: {stops}")


def check_boat_reservations(exe, folder, scenario):
    from GltfBoats import fleet

    boats = folder / "junction.glb"
    boats.write_bytes(fleet(encounter="intersection"))
    agents = ("--boat-ai-waypoint", "2,-1.27,-.07", "--boat-ai-waypoint", "3,-.07,1.27",
              "--boat-ai-waypoint", "4,1.27,.07")

    turn_control = scenario == "--boat-turns"
    forecasting = scenario in ("--boat-predictive", "--boat-wave", "--boat-current-guard", "--boat-recovery")

    def run(name, seconds, *, mode="on", flow="0,0", pilot=".3", rate=20, turns=False, control=(), expired=0):
        goals = ("1.27,.07", "--boat-ai-waypoint", "2,.07,-1.27", "--boat-ai-waypoint", "3,-1.27,-.07",
                 "--boat-ai-waypoint", "4,-.07,1.27") if turns else (".07,-1.27", *agents)
        controls = ("--boat-turn-control", "on") if turn_control else control
        _, log = instrument_shot(exe, boats, name, "--boat-network", "intersection", "--boat-reservations", mode,
                                 *controls, "--boat-waypoint", *goals, "--boat-autopilot", "--boat-colregs", "on",
                                 "--boat-cruise", pilot, "--boat-ai-speed", pilot if turn_control or forecasting else ".3",
                                 "--boat-draft", ".28",
                                 "--water-current", flow, "--boat-side-drag", "8", "--water-drag", "1.65",
                                 rate=rate, seconds=seconds, height="0")
        print(name, *re.findall(r"glTF (?:junctions|reservation|scheduling) (.*)", log), flush=True)
        required = ("| overlaps 0", "glTF collisions | impacts 0 ", f"| expired {expired} ", "| uncoordinated 0")
        missing = [key for key in required if key not in log]
        if missing:
            print(log, flush=True)
            raise RuntimeError(f"Uncoordinated passage in {name}, missing {missing}")
        if mode == "on":
            if "glTF junctions | peak 3 " not in log or "| simultaneous 0" not in log:
                raise RuntimeError(f"Exclusive grant violated in {name}")
        elif (f"| largest {4 if turns else 2} " not in log or not re.search(r"\| simultaneous [1-9]", log)):
            raise RuntimeError(f"No physical overlap in time for compatible movements in {name}")
        states = {}
        for text in re.findall(r"glTF reservation (.*)", log):
            row = {k: float(v) for k, v in re.findall(r"\| (\w+) ([-.\d]+)", text)}
            states[int(row["hull"])] = row
        if sorted(states) != [1, 2, 3, 4]:
            raise RuntimeError(f"Missing tickets in {name}")
        return log, [int(states[i]["rank"]) for i in range(1, 5)]

    def check_round_trip(log):
        # Four first passages plus three returns. Faster agents may already
        # have started their second lap by the time the last one gets back.
        released = re.search(r"glTF junctions .*?\| releases (\d+)", log)
        laps = re.findall(r"glTF AI .*?\| laps (\d+) \| retries (\d+)", log)
        if ("glTF autopilot | ARRIVED" not in log or not released or int(released[1]) < 7 or len(laps) != 3 or
                any(int(count) < 1 or int(retries) for count, retries in laps)):
            raise RuntimeError("AI traffic did not complete its first round trip")

    if forecasting:
        # Identical fleet, steering, route, water and timestep. Queue time
        # includes rolling approaches, so changing the label cannot win.
        controls = ("--boat-turn-radius", ".30", "--boat-pursuit", "on", "--boat-debug", "on", "--no-ui")

        if scenario == "--boat-recovery":
            # The first fleet needs a serialized handoff. The second misses
            # an arrival circle and must keep the original destination.
            for tag, flow, expired in (("handoff", ".005,0", 1), ("replan", ".015,0", 0)):
                log, _ = run(tag, 60, mode="wave", flow=flow, turns=True, control=controls, expired=expired)
                check_round_trip(log)
                recovery = re.search(r"glTF recovery \| extended (\d+) \| handoffs (\d+) \| cleared (\d+)", log)
                laps = sum(map(int, re.findall(r"glTF AI .*?\| laps (\d+)", log)))
                if (not recovery or "| reentries 0 " not in log or "glTF wave | enabled 1 " not in log or
                        int(recovery[2]) != expired or int(recovery[3]) != expired):
                    raise RuntimeError(f"Incomplete junction recovery in {tag}")
                if tag == "handoff" and (int(recovery[1]) != 1 or laps < 7):
                    raise RuntimeError("The timed-out holder lost progress or the extension was not bounded")
                if tag == "replan" and ("glTF recovery | hull 3 | replans 1" not in log or laps < 8):
                    raise RuntimeError("The missed waypoint was not recovered")
                print(tag, recovery[0], laps, "laps", flush=True)
            return

        if scenario == "--boat-current-guard":
            # Run through the return leg. A short run misses both incidents
            # that originally forced wave mode to fall back in moving water.
            for tag, flow in (("mild", ".005,0"), ("cross", ".015,0"), ("side", "0,.015")):
                log, _ = run("guard-" + tag, 25, mode="wave", flow=flow, turns=True, control=controls)
                check_round_trip(log)
                wave = re.search(r"glTF wave \| enabled 1 \| paced ([.\d]+)", log)
                guard = re.search(r"glTF currentGuard \| guards (\d+) \| reentries (\d+) \| flow ([-.\d]+) ([-.\d]+)", log)
                if (not wave or float(wave[1]) <= 0 or not guard or int(guard[1]) < 4 or int(guard[2]) or
                        tuple(map(float, guard.groups()[2:])) != tuple(map(float, flow.split(",")))):
                    raise RuntimeError(f"Missing pacing or unprotected return with current {flow}")
                print(tag, wave[0], guard[0], flush=True)
            return

        def measure(mode):
            log, _ = run("traffic-" + mode, 60, mode=mode, turns=True, control=controls)
            check_round_trip(log)
            laps = sum(map(int, re.findall(r"glTF AI .*?\| laps (\d+)", log)))
            queued = sum(map(float, re.findall(r"glTF reservation .*?\| seconds ([.\d]+)", log)))
            first = re.search(r"glTF trajectory \| hull 1 .*?\| rms ([.\d]+) \| max ([.\d]+)", log)
            if not first or float(first[1]) > .08 or float(first[2]) > .14:
                raise RuntimeError(f"Lost adaptive steering on the first turn: {mode}")
            stats = re.search(r"glTF predictive \| joined (\d+) \| approaches (\d+) \| queued ([.\d]+) "
                              r"\| rolling ([.\d]+) \| held ([.\d]+)", log)
            stops = stopped = None
            if mode != "shared":
                if not stats or int(stats[1]) + int(stats[2]) == 0:
                    raise RuntimeError("Predictive scheduler never intervened")
                total, rolling, held = map(float, stats.groups()[2:])
                if (min(rolling, held) < 0 or abs(total - rolling - held) > .005 or
                        abs(total - queued) > .005):
                    raise RuntimeError("Invalid predictive wait accounting")
                wave = re.search(r"glTF wave \| enabled (\d+) \| paced ([.\d]+) \| stops (\d+) \| stopped ([.\d]+)", log)
                if not wave or int(wave[1]) != int(mode == "wave"):
                    raise RuntimeError(f"Incorrect speed control mode: {mode}")
                paced, stops, stopped = float(wave[2]), int(wave[3]), float(wave[4])
                if ((paced > 0) != (mode == "wave") or paced > rolling + .005 or
                        not .25 * stops - .005 <= stopped <= total + .005):
                    raise RuntimeError(f"Invalid approach statistics: {wave[0]}")
            elif stats:
                raise RuntimeError("Unexpected forecast in shared mode")
            detail = "" if stops is None else f", {stops} stops, {stopped:.3f} s stopped"
            print(f"{mode}: {laps} laps, {queued:.3f} boat-seconds queued{detail}", flush=True)
            return laps, queued, stops, stopped

        if scenario == "--boat-wave":
            mode = "wave"
            base, waited, count, duration = measure("predictive")
            laps, queued, stops, stopped = measure(mode)
            if laps < base or queued >= waited or stops >= count or stopped >= duration:
                raise RuntimeError("Green wave failed to reduce queue time and stops while maintaining throughput")
        else:
            mode = "predictive"
            base, waited, _, _ = measure("shared")
            laps, queued, _, _ = measure(mode)
            if laps <= base or queued >= waited:
                raise RuntimeError("No throughput or queue improvement on the reference run")
        if mode == "predictive":
            run("predictive-flow", 12, mode=mode, flow=".015,0", turns=True, control=controls)
        slow, _ = run(mode + "-slow", 38, mode=mode, pilot=".2", turns=True, control=controls)
        check_round_trip(slow)
        return

    if scenario in ("--boat-debug", "--boat-pursuit"):
        def capture(name, seconds, *options, flow="0,0"):
            return instrument_shot(exe, boats, name, "--boat-network", "intersection",
                                   "--boat-reservations", "shared", "--boat-turn-radius", ".30",
                                   "--boat-waypoint", "1.27,.07", "--boat-ai-waypoint", "2,.07,-1.27",
                                   "--boat-ai-waypoint", "3,-1.27,-.07", "--boat-ai-waypoint", "4,-.07,1.27",
                                   "--boat-autopilot", "--boat-colregs", "on", "--boat-cruise", ".3",
                                   "--boat-ai-speed", ".3", "--boat-draft", ".28", "--water-current", flow,
                                   "--boat-side-drag", "8", "--water-drag", "1.65", *options,
                                   rate=20, seconds=seconds)

        def traces(log):
            rows = {}
            for line in re.findall(r"glTF trajectory (.*)", log):
                values = {k: float(v) for k, v in re.findall(r"\| (\w+) ([-.\d]+)", line)}
                rows[int(values["hull"])] = values
            if sorted(rows) != [1, 2, 3, 4]:
                raise RuntimeError(f"Missing trajectory data: {rows}")
            return rows

        if scenario == "--boat-pursuit":
            def measure(mode, flow):
                _, log = capture(f"pursuit-{mode}-{flow}", 12, "--boat-debug", "on", "--no-ui",
                                 "--boat-pursuit", mode, flow=flow)
                if ("glTF autopilot | ARRIVED" not in log or "| overlaps 0" not in log or
                        "glTF collisions | impacts 0 " not in log or "| uncoordinated 0" not in log):
                    raise RuntimeError(f"Unfinished or unsafe pursuit run: {mode}, {flow}")
                data = re.findall(r"glTF pursuit \| hull (\d+) \| steps (\d+) \| lookMin ([.\d]+) "
                                  r"\| lookMax ([.\d]+) \| peakXTE ([.\d]+)", log)
                if mode == "on":
                    if (sorted(int(row[0]) for row in data) != [1, 2, 3, 4] or
                            any(int(n) < 10 or not .22 <= float(lo) < float(hi) <= .65 or float(xte) <= 0
                                for _, n, lo, hi, xte in data)):
                        raise RuntimeError(f"Missing adaptive steering on fleet: {data}")
                elif data:
                    raise RuntimeError("Pursuit still active when disabled")
                first = traces(log)[1]
                print("Pursuit", mode, flow, first, flush=True)
                return first

            for current in ("0,0", ".015,0"):
                before = measure("off", current)
                after = measure("on", current)
                if not (after["plan"] == before["plan"] == 1 and after["planned"] == before["planned"] and
                        after["samples"] > 45 and 0 < after["rms"] < before["rms"] * .9 and
                        after["max"] < before["max"]):
                    raise RuntimeError(f"No tracking improvement at current {current}")
                if current == "0,0" and after["tightest"] < after["limit"]:
                    raise RuntimeError("Excessive curvature on the first calm-water turn")

            log, _ = run("pursuit-return", 38, mode="shared", turns=True,
                         control=("--boat-turn-radius", ".30", "--boat-pursuit", "on"))
            check_round_trip(log)
            render(exe, boats, "Use 84 --boat-pursuit", options=("--boat-pursuit", "maybe"))
            return

        baseline, plain = capture("plain", 3)
        overlay, debug = capture("debug", 3, "--boat-debug", "on")
        delta = difference(exe, baseline, overlay, folder / "debug-diff.png", 0, 15)
        if "glTF trajectory" in plain or delta["changed"] <= 2000:
            raise RuntimeError("Missing or always-on trajectory overlay")

        def simulation(log):
            return re.findall(r"glTF (?:route|AI|junctions|scheduling|collisions|autopilot) .*", log)

        if not simulation(plain) or simulation(plain) != simulation(debug):
            raise RuntimeError("Navigation debug altered simulation results")
        for row in traces(debug).values():
            if not (row["points"] > 12 and row["trail"] == row["samples"] > 10 and
                    0 < row["rms"] <= row["max"] < .25 and row["error"] <= row["max"] and
                    row["limit"] == .30 <= row["planned"] and 0 < row["tightest"] <= row["actual"]):
                raise RuntimeError(f"Invalid trajectory measurement: {row}")
        _, finish = capture("arrival", 12, "--boat-debug", "on", "--no-ui")
        rows = traces(finish)
        print("Arrival", rows, flush=True)
        if ("glTF autopilot | ARRIVED" not in finish or rows[1]["plan"] != 1 or rows[1]["samples"] < 45 or
                not all(row["plan"] > 1 for i, row in rows.items() if i != 1)):
            raise RuntimeError("Lost arrival history or stale AI plan")
        render(exe, boats, "Use 84 --boat-debug", options=("--boat-debug", "maybe"))
        return

    if scenario == "--boat-radius":
        def radii(log):
            rows = re.findall(r"glTF radius \| hull (\d+) \| minimum ([.\d]+) \| curves (\d+) "
                              r"\| rejected \d+ \| peak ([.\d]+)", log)
            if sorted(int(row[0]) for row in rows) != [1, 2, 3, 4]:
                raise RuntimeError("Missing fairway curvature diagnostics")
            return [(float(limit), int(count), float(peak)) for _, limit, count, peak in rows]

        original, _ = run("tight", 3, mode="shared", turns=True, control=("--boat-turn-control", "on"))
        constrained = ("--boat-turn-radius", ".30")
        smooth, ranks = run("smooth", 3, mode="shared", turns=True, control=constrained)
        if ranks != [-1] * 4 or "| releases 4 " not in smooth:
            raise RuntimeError("The four smoothed turns did not clear the junction")
        for before, after in zip(radii(original), radii(smooth)):
            limit, count, peak = after
            if limit != .3 or count != 1 or not 0 < peak <= 1 / limit or before[2] <= 4 * peak:
                raise RuntimeError("Missing radius constraint or insufficient smoothing")
        log, _ = run("radius-return", 38, mode="shared", turns=True, control=constrained)
        check_round_trip(log)
        if any(peak * limit > 1.001 for limit, _, peak in radii(log)):
            raise RuntimeError("A return leg exceeded the curvature limit")
        _, blocked = instrument_shot(exe, boats, "no-turn", "--boat-network", "intersection",
                                     "--boat-turn-radius", "1.8", "--boat-waypoint", "1.27,.07",
                                     "--boat-autopilot", "--boat-draft", ".28", seconds=1, rate=20, height="0")
        if "glTF autopilot | NO PATH" not in blocked or "| hull 1 | plans 1 | blocked 1" not in blocked:
            raise RuntimeError("An infeasible connector should not fall back to a sharp turn")
        render(exe, boats, "Use 84 --boat-turn-radius", options=("--boat-turn-radius", "-1"))
        return

    if turn_control:
        log, ranks = run("turn-preview", 3, mode="shared", turns=True, rate=30)
        if ranks != [-1] * 4 or "| releases 4 " not in log or log.count("| maneuvers 0 | start") != 3:
            raise RuntimeError("Compatible turns triggered an unnecessary evasive maneuver")
        for speed in (".3", ".2"):
            name = "turn-control-" + speed
            log, _ = run(name, 38, mode="shared", turns=True, pilot=speed)
            limits = re.findall(r"glTF turns \| hull (\d+) \| limited (\d+) \| minimum ([.\d]+) \| cruise ([.\d]+)", log)
            if (sorted(int(row[0]) for row in limits) != [1, 2, 3, 4] or
                    any(int(steps) <= 0 or not 0 < float(low) < float(speed) or float(cruise) != float(speed)
                        for _, steps, low, cruise in limits)):
                raise RuntimeError(f"Missing curvature limits or changed cruise speed in {name}")
            check_round_trip(log)
        render(exe, boats, "Use 84 --boat-turn-control", options=("--boat-turn-control", "bad"))
        return

    if scenario == "--boat-scheduling":
        _, ranks = run("shared-entry", 1, mode="shared")
        if ranks != [0, 1, 0, 2]:
            raise RuntimeError("Only opposite, separated lanes should be granted together")
        _, ranks = run("shared-handoff", 3, mode="shared", rate=30)
        if ranks != [-1, 0, -1, 0]:
            raise RuntimeError("The second pair did not take over together")

        # Same eight-second window, after all first passages but before any returns.
        def first_wave(mode):
            log, ranks = run("wave-" + mode, 8, mode=mode)
            if ranks != [-1] * 4 or "| releases 4 " not in log:
                raise RuntimeError(f"Incomplete first wave in {mode}")
            return sum(map(float, re.findall(r"glTF reservation .*?\| seconds ([.\d]+)", log)))

        single, paired = first_wave("on"), first_wave("shared")
        print(f"Total wait: exclusive {single:.3f} s, shared {paired:.3f} s", flush=True)
        if not 0 < paired < single * .5:
            raise RuntimeError("Sharing did not reduce the total wait by half")
        log, ranks = run("right-turns", 3, mode="shared", turns=True)
        if ranks != [-1] * 4 or "| peak 0 | releases 4 " not in log or "| batches 1 | parallel 1 " not in log:
            raise RuntimeError("The four right turns should clear together without queuing")
        log, _ = run("shared-current", 12, mode="shared", flow=".015,0")
        if "glTF autopilot | ARRIVED" not in log:
            raise RuntimeError("Shared passage did not complete in current")
        log, _ = run("shared-return", 25, mode="shared")
        check_round_trip(log)
        return

    log, ranks = run("first", 1)
    if ranks != [0, 1, 2, 3] or boat_position(log, "route")[1] >= .15 or boat_position(log, "AI")[0] < .27:
        raise RuntimeError("The first vessel should enter alone")
    _, ranks = run("handoff", 3, rate=30)
    if ranks != [-1, 0, 1, 2]:
        raise RuntimeError("The oldest waiting vessel should enter next")
    _, ranks = run("last", 7)
    if ranks != [-1, -1, -1, 0]:
        raise RuntimeError("The fourth vessel did not receive a grant")
    log, _ = run("return", 25)
    check_round_trip(log)
    log, _ = run("drift", 12, flow=".015,0")
    if "glTF autopilot | ARRIVED" not in log or "| releases 4 " not in log:
        raise RuntimeError("Incomplete crossing in current")
    log, ranks = run("queued-player", 3, pilot=".08")
    if ranks[0] <= 0 or "glTF autopilot | AP WAIT" not in log:
        raise RuntimeError("The selected boat ignored the queue")
    render(exe, boats, "Use 84 --boat-reservations", options=("--boat-reservations", "bad"))


def check_boat_network(exe, folder):
    from GltfBoats import fleet

    boats = folder / "network.glb"
    boats.write_bytes(fleet(encounter="channel"))
    trunk = "0,.38,0,-.38,.4,.04,0,0"
    east = "0,-.38,.86,-1.38,.4,.04,0,-1.22"
    south = "0,.38,-.86,1.38,.4,.04,0,1.22"

    def run(name, *, west=False, seconds=5, flow="0,0", links=(), disconnected=False):
        options = [opt for link in links for opt in ("--boat-fairway", link)] if links else ["--boat-network", "demo"]
        goal = "-1.24,-1.47" if west else "1.24,-1.47"
        _, log = instrument_shot(exe, boats, name, *options, "--boat-waypoint", goal,
                                 "--boat-ai-waypoint", "2,-1.24,1.47", "--boat-autopilot", "--boat-colregs", "on",
                                 "--boat-cruise", ".3", "--boat-ai-speed", ".3", "--boat-draft", ".28",
                                 "--water-current", flow, "--boat-side-drag", "8", "--water-drag", "1.65",
                                 rate=20, seconds=seconds, height="0")
        print(name, *re.findall(r"glTF network (.*)", log), flush=True)
        if "| overlaps 0" not in log or "glTF collisions | impacts 0 " not in log:
            raise RuntimeError(f"Network collision in {name}")
        if disconnected:
            if "glTF autopilot | NO PATH" not in log or "| hull 1 | plans 1 | blocked 1" not in log:
                raise RuntimeError("The planner bridged disconnected fairways")
            return

        branch = 3 if west else 2
        if f"glTF network | hull 1 | plans 1 | blocked 0 | links 1 {branch}" not in log:
            raise RuntimeError(f"Unexpected fork in {name}")
        if seconds == 5:
            reverse = 3 if links else 4
            if f"glTF network | hull 2 | plans 1 | blocked 0 | links -1 {reverse}" not in log:
                raise RuntimeError("Missing opposite lane")
            x, z = boat_position(log, "route")
            ai_x, ai_z = boat_position(log, "AI")
            if not (z < -.85 and ai_z > .85 and ai_x < -.2 and (x < 0 if west else x > .2)):
                raise RuntimeError(f"Boats did not follow the bend in {name}")
        else:
            passed = "reached 2 | laps 1" if seconds == 23 else "reached 1 | laps 0"
            if ("glTF autopilot | ARRIVED" not in log or "| points 1 | reached 1 " not in log or
                    f"glTF AI | hull 2 | powered 1 | {passed} | retries 0" not in log):
                raise RuntimeError(f"Missed original destination or return leg in {name}")

    run("east")
    run("west", west=True)
    run("custom", links=(trunk, east, south))
    run("disconnected", links=(trunk, east.replace("0,-.38", "0,-.55"), south), seconds=2, disconnected=True)
    run("east-arrival", seconds=11)
    run("round-trip", seconds=23)
    run("west-current", west=True, seconds=11, flow="-.03,0")
    for value in ("0,1,0,-1,.4,.04,0", "0,1,0,-1,.4,.04,0,2", "0,1,0,-1,.4,.04,nan,0"):
        render(exe, boats, "Use 84 --boat-fairway", options=("--boat-fairway", value))
    render(exe, boats, "Use 84 --boat-network", options=("--boat-network", "bad"))


def check_boat_channel(exe, folder):
    from GltfBoats import fleet

    boats = folder / "channel.glb"

    def run(name, seconds, channel="0,.32,0,-.96,.6,.08", *, encounter="channel", flow="0,0", arrived=False):
        boats.write_bytes(fleet(encounter=encounter))
        crossing = encounter == "crossing"
        goal, target = ("-.304,-1.4", "2,-1.6,-.304") if crossing else ("0,-1.45", "2,0,1.42")
        _, log = instrument_shot(exe, boats, name, "--boat-channel", channel, "--boat-waypoint", goal,
                                 "--boat-ai-waypoint", target, "--boat-autopilot", "--boat-colregs", "on",
                                 "--boat-cruise", ".3", "--boat-ai-speed", ".3", "--boat-draft", ".28",
                                 "--water-current", flow, "--boat-side-drag", "8", "--water-drag", "1.65",
                                 rate=20, seconds=seconds, height="0")
        print(name, *re.findall(r"glTF channel (.*)", log), flush=True)
        if "| overlaps 0" not in log or "glTF collisions | impacts 0 " not in log:
            raise RuntimeError(f"Channel collision in {name}")
        if "glTF channel | hull 1 | forward 1 " not in log:
            raise RuntimeError(f"Missing outbound lane in {name}")
        if not arrived and "glTF channel | hull 2 | forward 0 | return 1 | cross 0 " not in log:
            raise RuntimeError(f"Wrong second boat lane in {name}")
        if crossing and not re.search(r"glTF channel \| hull 2 .*?\| cross [1-9]", log):
            raise RuntimeError("Crossing was not planned")
        if arrived:
            if "glTF autopilot | ARRIVED" not in log or "| points 1 | reached 1 " not in log:
                raise RuntimeError(f"Channel guidance did not return to the original itinerary in {name}")
            if not re.search(r"glTF AI \| hull 2 \| powered 1 \| reached [1-9].*?\| retries 0 ", log):
                raise RuntimeError(f"Second boat missed its destination in {name}")
            return

        player, ai = (boat_position(log, kind) for kind in ("route", "AI"))
        if not (.07 < player[0] < .26 and -.26 < ai[0] < -.07 and player[1] < 0 < ai[1]):
            raise RuntimeError(f"Vessels outside their lanes in {name}: {player}, {ai}")

    run("lanes", 2)
    run("fairway", 3, "0,.33,0,-.94,.52,0")
    run("current", 3, flow=".035,0")
    run("channel-clear", 8, arrived=True)
    run("current-clear", 9, flow=".035,0", arrived=True)
    run("gate-recovery", 14, encounter="head-on", arrived=True)
    run("channel-cross", 10, "-.304,.4,-.304,-.94,.60,.08", encounter="crossing", arrived=True)
    for value in ("0,0,0,0,.6,.1", "0,1,0,-1,.6,.6", "0,1,0,-1,.6", "0,1,0,-1,nan,0"):
        render(exe, boats, "Use 84 --boat-channel", options=("--boat-channel", value))


def check_boat_colregs(exe, folder):
    from GltfBoats import fleet

    boats = folder / "fleet.glb"

    def run(name, encounter, seconds, *, arrived=False):
        boats.write_bytes(fleet(encounter=encounter))
        goal, target, cruise, ai = {
            "head-on": ("0,-1.35", "0,1.45", ".3", ".3"),
            "crossing": ("-.304,-1.4", "-1.6,-.304", ".3", ".3"),
            "overtaking": ("0,-2.4", "0,-2.9", ".46", ".18"),
        }[encounter]
        _, log = instrument_shot(exe, boats, name, "--boat-draft", ".28", "--water-drag", "1.65",
                                 "--boat-side-drag", "8", "--boat-autopilot", "--boat-cruise", cruise,
                                 "--boat-waypoint", goal, "--boat-ai-speed", ai, "--boat-ai-waypoint", "2," + target,
                                 "--boat-colregs", "on", rate=20, seconds=seconds)
        lines = re.findall(r"glTF COLREGs (\| .*)", log)
        print(name, *lines, flush=True)
        if len(lines) != 2 or "| overlaps 0" not in log or "glTF collisions | impacts 0 " not in log:
            raise RuntimeError(f"Missing roles or unsafe encounter in {name}")
        if arrived and "glTF autopilot | ARRIVED" not in log:
            raise RuntimeError(f"Failed to resume the route after {name}")
        roles = {}
        for line in lines:
            stats = {key: int(value) for key, value in re.findall(r"\| (\w+) (\d+)", line)}
            roles[stats["hull"]] = stats

        return roles[1], roles[2], boat_position(log, "route"), boat_position(log, "AI")

    a, b, player, ai = run("meeting", "head-on", 4)
    if not all(s["head"] and s["starboard"] for s in (a, b)) or not (player[0] > .05 and ai[0] < -.05):
        raise RuntimeError("Both boats must move to their starboard side")
    run("meeting-clear", "head-on", 12, arrived=True)
    a, b, player, ai = run("cross", "crossing", 3)
    if not a["give"] or not b["hold"] or b["emergency"] or ai[0] >= -.304 or player[1] <= ai[1]:
        raise RuntimeError("The give-way vessel should pass astern of the stand-on vessel")
    run("cross-clear", "crossing", 10, arrived=True)
    a, b, player, ai = run("passing", "overtaking", 5)
    if not a["pass"] or not b["overtaken"] or a["give"] or b["hold"] or player[1] >= ai[1]:
        raise RuntimeError("The overtaking boat must keep clear until it is past")
    run("passing-clear", "overtaking", 9, arrived=True)
    render(exe, boats, "Use 84 --boat-colregs", options=("--boat-colregs", "bad"))


def check_boat_traffic(exe, folder):
    from GltfBoats import fleet, island

    boats = folder / "fleet.glb"

    def run(name, *args, formation=None, seconds=12, rate=20, height="0", hulls=(2, 3, 4)):
        boats.write_bytes(formation or fleet(traffic=True))
        _, log = instrument_shot(exe, boats, name, "--boat-draft", ".28", "--water-drag", "1.65",
                                 "--boat-side-drag", "8", *args, rate=rate, seconds=seconds, height=height)
        lines = re.findall(r"glTF (?:traffic|AI|collisions|autopilot|avoidance) (\| .*)", log)
        print(name, *(line.strip() for line in lines), flush=True)
        if "glTF collisions | impacts 0 " not in log or f"glTF traffic | agents {len(hulls)} " not in log:
            raise RuntimeError(f"Missing traffic or impact in {name}")
        if "| player 1 | overlaps 0" not in log:
            raise RuntimeError(f"Unexpected selected hull or hull intersection in {name}")
        agents = {}
        for line in re.findall(r"glTF AI (\| .*)", log):
            values = {k: int(v) for k, v in re.findall(r"\| (\w+) (\d+)", line.split(" | start")[0])}
            agents[values["hull"]] = values
        if sorted(agents) != list(hulls):
            raise RuntimeError(f"Traffic took over the wrong boats in {name}")
        return agents, log

    pair, log = run("head-on", "--boat-traffic", "--boat-autopilot", "--boat-waypoint", "0,-1.52",
                    formation=fleet(head_on=True), hulls=(2,))
    if not pair[2]["conflicts"] or not pair[2]["reached"] or "glTF autopilot | ARRIVED" not in log:
        raise RuntimeError("The autonomous boat and the player must pass and continue")

    group, log = run("crossing", "--boat-traffic", "--boat-autopilot", "--boat-waypoint", "-.25,-1.4")
    if ("glTF autopilot | ARRIVED" not in log or
            any(not a["powered"] or not a["reached"] or a["retries"] for a in group.values())):
        raise RuntimeError("Incomplete crossing or lost player guidance")

    # Allow for yielding and reversing during the first circuit. Compare
    # actual positions as well as route progress with and without the HUD.
    patrol, hidden = run("patrol", "--boat-traffic", "--no-ui", seconds=32, rate=12)
    _, shown = run("patrol-hud", "--boat-traffic", seconds=32, rate=12)
    if not all(a["laps"] and a["powered"] and not a["retries"] for a in patrol.values()):
        raise RuntimeError("Autonomous patrols must finish a full circuit")
    if re.findall(r"glTF AI .*", hidden) != re.findall(r"glTF AI .*", shown):
        raise RuntimeError("HUD altered autonomous navigation")

    coast = folder / "coast.pgm"
    coast.write_bytes(island())
    detour, _ = run("around", "--boat-ai-waypoint", "2,.328,-1.62", "--heightmap", coast,
                    height=".54", formation=fleet(), hulls=(2,), seconds=18)
    if not detour[2]["detours"] or not detour[2]["reached"]:
        raise RuntimeError("AI must route around the island")

    waiting, _ = run("unreachable", "--boat-ai-waypoint", "2,15,15", "--boat-ai-waypoint", "2,14,14",
                     hulls=(2,), seconds=2)
    if waiting[2]["reached"] or waiting[2]["powered"] or not 1 <= waiting[2]["retries"] <= 3:
        raise RuntimeError("Unreachable patrol points must not trigger per-frame searches")
    for option, value in (("--boat-ai-speed", "nan"), ("--boat-ai-waypoint", "0,0,1"),
                          ("--boat-ai-waypoint", "2,0"), ("--boat-ai-waypoint", "2,inf,0")):
        render(exe, boats, f"Use 84 {option}", options=(option, value))


def check_boat_docking(exe, folder):
    from GltfBoats import fleet, harbor

    boats = folder / "fleet.glb"
    boats.write_bytes(fleet())
    quay = folder / "harbor.pgm"
    quay.write_bytes(harbor())

    def berth(name, heading, points, *, flow="0,0", port=True, seconds=12, rate=20, expected="DOCKED"):
        legs = [arg for x, z in points for arg in ("--boat-waypoint", f"{x},{z}")]
        terrain = ("--heightmap", quay, "--boat-grid", "on") if port else ()
        _, log = instrument_shot(exe, boats, name, "--boat-autopilot", "--boat-collisions", "--boat-draft", ".28",
                                 "--water-current", flow, "--water-drag", "1.65", "--boat-side-drag", "8",
                                 "--boat-dock-heading", str(heading), *legs, *terrain, seconds=seconds, rate=rate,
                                 height=".54" if port else "0")
        lines = re.findall(r"glTF (?:docking|hybrid|autopilot|collisions|route) (\| .*)", log)
        print(name, *(line.strip() for line in lines), flush=True)
        if len(lines) != 5 or f"glTF autopilot | {expected}" not in log:
            raise RuntimeError(f"Expected {expected} for {name}")
        values = {k: float(v) for k, v in re.findall(r"\| (\w+) (-?\d+(?:\.\d+)?)", " ".join(lines))}
        if values["points"] != len(points) or values["impacts"] or values["throttle"] or values["rudder"]:
            raise RuntimeError(f"Unexpected itinerary, impact or helm command in {name}")
        if expected == "DOCKED":
            if (not values["moored"] or values["speed"] or values["offset"] > .05 or
                    abs(math.remainder(values["heading"] - heading, 360)) > 5 or values["reached"] != len(points)):
                raise RuntimeError(f"Docking outside position or heading tolerance in {name}")
        elif values["moored"] or values["reached"]:
            raise RuntimeError(f"Unsafe berth accepted in {name}")
        return values

    goal = [(1.15, -1)]
    berth("quay", 90, goal)
    berth("current", 90, goal, flow=".03,.01", seconds=15, rate=30)
    berth("blocked-bow", 0, goal, seconds=1, expected="NO PATH")
    berth("via", 90, [(.38, -.46), *goal])
    reverse = berth("astern", 0, [(.328, .9)], port=False)
    if not reverse["astern"]:
        raise RuntimeError("The stern-first approach should use reverse")
    berth("reverse-heading", 180, [(.328, -.009)], port=False)
    for value in ("-1", "361", "nan"):
        render(exe, boats, "Use 84 --boat-dock-heading", options=("--boat-dock-heading", value))


def check_boat_pathfinding(exe, folder, hybrid=False):
    from GltfBoats import fleet, island, ledge

    boats = folder / "fleet.glb"
    boats.write_bytes(fleet())
    coast = folder / "island.pgm"
    coast.write_bytes(island())

    def sail(name, points, *args, rate=20, seconds=15, height=".54", reached=True):
        legs = [arg for x, z in points for arg in ("--boat-waypoint", f"{x},{z}")]
        if hybrid:
            legs.extend(("--boat-pathfinding", "hybrid"))
        image, log = instrument_shot(exe, boats, name, "--boat-autopilot", "--boat-collisions", "--boat-draft", ".28",
                                     "--water-drag", "1.65", "--boat-side-drag", "8", *legs, *args,
                                     rate=rate, seconds=seconds, height=height)
        lines = re.findall(r"glTF (?:hybrid|avoidance|pathfinding|autopilot|collisions|route) (\| .*)", log)
        print(name, *(line.strip() for line in lines), flush=True)
        if len(lines) != (6 if hybrid else 5):
            raise RuntimeError(f"No pathfinding telemetry for {name}")
        values = {k: float(v) for k, v in re.findall(r"\| (\w+) (-?\d+(?:\.\d+)?)", " ".join(lines))}
        if values["points"] != len(points) or values["impacts"]:
            raise RuntimeError(f"Unexpected impact or modified itinerary in {name}")
        if reached is not None:
            state, count = ("ARRIVED", len(points)) if reached else ("NO PATH", 0)
            if (f"glTF autopilot | {state}" not in log or values["reached"] != count or
                    values["throttle"] or values["rudder"]):
                raise RuntimeError(f"Expected {state} and neutral helm in {name}")
        return image, values

    if not hybrid:
        _, direct = sail("clear", [(.328, -.65)], "--boat-pathfinding", "on", seconds=4, height="0")
        if direct["expanded"] or direct["plans"] != 1 or direct["failures"]:
            raise RuntimeError("Clear line of sight should bypass A*")

    # The streaming terrain blends the outer rim of each page. A closed
    # ring around the goal removes even the path through adjacent pages.
    pool = terrain_image(folder, "pool", 65, 65, [
        255 if .32**2 < (x / 16 - 2.328)**2 + (y / 16 - .9)**2 < .46**2 else 0
        for y in range(65) for x in range(65)])
    _, blocked = sail("blocked", [(.328, -1.1)], "--heightmap", pool, seconds=1, height="1", reached=False)
    if blocked["failures"] != 1 or blocked["plans"] != 1:
        raise RuntimeError("Do not continually replan an unreachable target")

    if hybrid:
        if blocked["limited"] or blocked["expanded"]:
            raise RuntimeError("The isolated pool should be rejected before expanding any arcs")
        bank = folder / "ledge.pgm"
        bank.write_bytes(ledge())
        _, turn = sail("hybrid-turn", [(.95, -.8)], "--heightmap", bank, height="1", seconds=10)
        if not turn["shifts"] or not turn["astern"] or turn["failures"] or turn["searches"] != 1:
            raise RuntimeError("The ledge requires backing out and shifting to forward")

        _, trip = sail("hybrid-trip", [(.328, -1.62), (-.65, -1.55)], "--heightmap", coast,
                       "--boat-grid", "on", seconds=19)
        if trip["grids"] > trip["searches"] or trip["searches"] < 2 or not trip["expanded"] or trip["failures"]:
            raise RuntimeError("Expected curved island detour and a second waypoint")

        boats.write_bytes(fleet(head_on=True))
        _, passing = sail("hybrid-traffic", [(0, -1.52)], "--water-current", ".03,.04", height="0", seconds=12)
        if not passing["traffic"] or not passing["maneuvers"] or passing["failures"]:
            raise RuntimeError("Hybrid guidance should yield to oncoming traffic")

        render(exe, boats, "Use 84 --boat-grid", options=("--boat-grid", "hybrid"))
        return

    # The only gap is on a page boundary. The chase camera recycles
    # terrain slots while the boat is inside the turning clearance.
    ridge = terrain_image(folder, "ridge", 65, 65, [
        255 if abs(y / 16 - 1.1875) <= .125 else 0 for y in range(65) for x in range(65)])
    _, streamed = sail("gap", [(.328, -1.62)], "--heightmap", ridge, seconds=22, height="1")
    if streamed["grids"] < 2 or not streamed["detours"] or streamed["failures"]:
        raise RuntimeError("The route was lost while crossing a terrain page boundary")

    goals = [(.328, -1.62), (-.65, -1.55)]
    _, trip = sail("trip", goals, "--heightmap", coast, "--no-ui", seconds=19)
    if trip["grids"] != 1 or not trip["detours"] or not trip["expanded"] or trip["failures"]:
        raise RuntimeError("Expected cached grid and successful detour without HUD")

    base, a = sail("chart", goals, "--heightmap", coast, seconds=1, reached=None)
    grid, b = sail("chart-grid", goals, "--heightmap", coast, "--boat-grid", "on", seconds=1, reached=None)
    diff = difference(exe, base, grid, folder / "grid-diff.png", 0, 15)
    if a != b or diff["changed"] < 100 or not diff["bounds"] or diff["bounds"][2] > diff["width"] * .25:
        raise RuntimeError(f"Grid overlay must only affect the chart: {diff}")
    for option in ("--boat-pathfinding", "--boat-grid"):
        render(exe, boats, f"Use 84 {option}", options=(option, "bad"))


def check_boat_avoidance(exe, folder):
    from GltfBoats import fleet

    boats = folder / "fleet.glb"

    def sail(name, points, *args, facing=False, seconds=10, rate=20, flow="0,0", height="0", blocked=False):
        boats.write_bytes(fleet(head_on=facing))
        legs = [arg for x, z in points for arg in ("--boat-waypoint", f"{x},{z}")]
        _, log = instrument_shot(exe, boats, name, "--boat-autopilot", "--boat-collisions", "--boat-draft", ".28",
                                 "--water-current", flow, "--water-drag", "1.65", "--boat-side-drag", "8",
                                 "--boat-pathfinding", "off", *legs, *args, seconds=seconds, rate=rate, height=height)
        lines = re.findall(r"glTF (?:avoidance|autopilot|collisions|route) (\| .*)", log)
        print(name, *(line.strip() for line in lines), flush=True)
        if len(lines) != 4:
            raise RuntimeError(f"No avoidance telemetry for {name}")
        values = {k: float(v) for k, v in re.findall(r"\| (\w+) (-?\d+(?:\.\d+)?)", " ".join(lines))}
        if values["impacts"] or values["points"] != len(points):
            raise RuntimeError(f"Impact or modified route in {name}")
        state, reached = ("AP STALLED", 0) if blocked else ("ARRIVED", len(points))
        if (f"glTF autopilot | {state}" not in log or values["reached"] != reached or
                values["throttle"] or values["rudder"]):
            raise RuntimeError(f"Expected {state} with neutral helm in {name}")
        return values

    # Nose to nose, there is too little space to turn without backing first.
    if not sail("facing", [(0, -1.45)], facing=True)["traffic"]:
        raise RuntimeError("Missed stationary hull")
    if not sail("drift", [(0, -1.45)], "--no-ui", facing=True, flow=".065,0")["traffic"]:
        raise RuntimeError("Missed drifting hull with hidden HUD")

    pixels = [255 if (x - 19)**2 + (y - 9)**2 <= 1 else 0 for y in range(33) for x in range(33)]
    island = terrain_image(folder, "island-height", 33, 33, pixels)
    if not sail("island", [(.328, -1.62)], "--heightmap", island, height="1")["shoals"]:
        raise RuntimeError("Missed shallow water")
    wall = terrain_image(folder, "barrier", 2, 17, [0] * 10 + [255, 255] + [0] * 22)
    if not sail("wall", [(.328, -1.3)], "--heightmap", wall, height="1", blocked=True, seconds=32)["shoals"]:
        raise RuntimeError("Missed impassable ridge")
    if sail("clear", [(.328, -.8)], "--boat-avoidance", "on", seconds=4)["maneuvers"]:
        raise RuntimeError("Unnecessary maneuver in clear water")

    # With avoidance disabled the stage 87 test checks the original impact.
    plan = [(.28, -.2), (.02, -.35), (-.2, -.17), (-.19, .2), (.2, .4), (.6, .16)]
    result = sail("crossing", plan, seconds=32, flow=".03,.04")
    if not result["traffic"] or not result["maneuvers"]:
        raise RuntimeError("Expected evasive action on the tight port turn")
    render(exe, boats, "Use 84 --boat-avoidance", options=("--boat-avoidance", "bad"))


def check_boat_autopilot(exe, folder):
    from GltfBoats import fleet

    boats = folder / "boats.glb"
    boats.write_bytes(fleet())

    def run(name, points, *args, rate=60, seconds=1, **kwargs):
        options = [arg for x, z in points for arg in ("--boat-waypoint", f"{x},{z}")]
        _, log = instrument_shot(exe, boats, name, "--boat-autopilot", *options, *args,
                                 rate=rate, seconds=seconds, **kwargs)
        pilot = re.search(r"glTF autopilot \| (.*?) \| cruise .*", log)
        route = re.search(r"glTF route \| points .*", log)
        if not pilot:
            raise RuntimeError(f"No pilot telemetry for {name}: {log[-1500:]}")
        print(name, pilot[0].strip(), route[0].strip() if route else "", flush=True)
        values = {k: float(v) for k, v in re.findall(r"\| (\w+) (-?\d+(?:\.\d+)?)", pilot[0])}
        if route:
            values.update({k: float(v) for k, v in re.findall(r"\| (\w+) (-?\d+(?:\.\d+)?)", route[0])})
            values["z"] = float(re.search(r"position [-.\d]+ ([-.\d]+)", route[0])[1])
        return pilot[1], values

    def stopped(status, run, expected):
        if status != expected or run["throttle"] or run["rudder"]:
            raise RuntimeError(f"Expected neutral helm and {expected}, got {status}: {run}")

    stopped(*run("empty", [], "--boat-throttle", "1"), "NO ROUTE")
    ridge = terrain_image(folder, "bank", 2, 17, [0] * 10 + [255, 255] + [0] * 22)
    stopped(*run("blocked", [(.328, -1.3)], "--boat-avoidance", "off", "--boat-pathfinding", "off",
                 "--heightmap", ridge, height="1"), "AP UNSAFE")
    # The tight port turn from the manual route demo cuts across the other hull.
    crossing = [(.28, -.2), (.02, -.35), (-.2, -.17), (-.19, .2)]
    stopped(*run("contact", crossing, "--boat-avoidance", "off", "--boat-collisions", "--water-current", ".03,.04",
                 "--boat-side-drag", "8", "--boat-draft", ".28", seconds=4, rate=30), "AP UNSAFE")
    status, astern = run("astern", [(.328, .9)])
    if status != "AP ASTERN" or astern["throttle"] >= 0 or astern["z"] < .15:
        raise RuntimeError("Did not back towards the waypoint")

    # A beam current requires a port correction. A fixed helm cannot pass this test.
    goal = [(.328, -1.4)]
    traces = []
    for rate in (30, 60, 120):
        status, leg = run(f"beam-{rate}", goal, "--water-current", ".11,0", "--boat-cruise", ".3", rate=rate)
        if status != "AP TRACK" or leg["rudder"] >= 0 or leg["cruise"] != .3 or leg["z"] > -.16:
            raise RuntimeError("Missing current correction")
        traces.append([leg[k] for k in ("position", "z", "throttle", "rudder")])
    for trace in traces[1:]:
        if max(abs(x - y) for x, y in zip(traces[0], trace)) > .0002:
            raise RuntimeError(f"Frame-rate dependent steering: {traces}")

    plan = [(.38, -.4), (.72, -.7), (1.14, -.58), (1.38, -.12)]
    status, finish = run("corners", plan, "--water-current", ".03,.04", "--no-ui", rate=30, seconds=7)
    stopped(status, finish, "ARRIVED")
    if finish["reached"] != len(plan) or math.hypot(finish["position"] - 1.38, finish["z"] + .12) > .16:
        raise RuntimeError("Missed the last waypoint or overshot the stop")
    for value in ("0", "nan", "1.51"):
        render(exe, boats, "Use 84 --boat-cruise", options=("--boat-cruise", value))


def check_boat_route(exe, folder):
    from GltfBoats import fleet

    boats = folder / "boats.glb"
    boats.write_bytes(fleet())

    def shot(name, points, *args, **kwargs):
        options = [arg for x, z in points for arg in ("--boat-waypoint", f"{x},{z}")]
        image, log = instrument_shot(exe, boats, name, *options, *args, **kwargs)
        line = re.search(r"glTF route (\| points .*)", log)
        if not line:
            raise RuntimeError(f"No route telemetry for {name}: {log[-1200:]}")
        print(name, line[1], flush=True)
        values = {k: float(v) for k, v in re.findall(r"\| (\w+) (-?\d+(?:\.\d+)?)", line[1])}
        values["z"] = float(re.search(r"position [-.\d]+ ([-.\d]+)", line[1])[1])
        values["notice"] = line[1].split("notice ")[1].strip()
        return image, values

    plan = [(.7, -.85), (1.1, -.55)]
    still, start = shot("start", plan)
    x, z = start["position"], start["z"]
    distance = math.hypot(.7 - x, -.85 - z)
    bearing = math.degrees(math.atan2(.7 - x, .85 + z)) % 360
    if (start["points"] != 2 or start["reached"] or start["leg"] or abs(distance - start["distance"]) > .0001 or
            abs(distance + .5 - start["total"]) > .0001 or abs(bearing - start["bearing"]) > .001):
        raise RuntimeError("Incorrect bearing or remaining route length")
    plain, _ = instrument_shot(exe, boats, "plain")
    diff = difference(exe, still, plain, folder / "route-diff.png", 0, 15)
    if diff["changed"] < 1000 or not diff["bounds"] or diff["bounds"][2] > diff["width"] * .25:
        raise RuntimeError(f"Expected guidance on the chart only: {diff}")

    advance = [(x, z - .12), (x, z - .22), (x, z - 1.1)]
    for rate in (30, 60, 120):
        _, run = shot(f"run-{rate}", advance, "--boat-throttle", ".8", "--boat-arrival", ".035", rate=rate)
        if run["reached"] != 2 or abs(run["distance"] - (run["z"] - z + 1.1)) > .0001:
            raise RuntimeError("Waypoint progression depends on frame rate")
    _, complete = shot("finish", advance[:2], "--boat-throttle", ".8", "--no-ui")
    if complete["reached"] != 2 or complete["total"] or complete["distance"]:
        raise RuntimeError("Route should finish even without the HUD")
    _, hidden = shot("hidden", advance, "--boat-throttle", ".8", "--boat-map", "off")
    if hidden["reached"] != 2:
        raise RuntimeError("Map visibility affected navigation")
    _, rejected = shot("outside", [plan[0], (100, 100)])
    if rejected["points"] or rejected["notice"] != "NO DEPTH DATA":
        raise RuntimeError("Partially accepted an invalid route")
    _, grounded = shot("shoal", plan, level=".01")
    if grounded["points"] or grounded["notice"] != "TOO SHALLOW":
        raise RuntimeError("Accepted a waypoint above the keel")

    # Both endpoints are in deep water, but a narrow shoal crosses the active leg.
    ridge = terrain_image(folder, "ridge", 2, 17, [0] * 10 + [255, 255] + [0] * 22)
    _, blocked = shot("ridge-leg", [(x, -1.3)], "--heightmap", ridge, height="1")
    if blocked["points"] != 1 or blocked["leg"] != 1:
        raise RuntimeError("Missed shoal between two navigable points")
    turn = ("--boat-throttle", ".8", "--boat-rudder", "-.75", "--boat-map-range", ".5")
    head, h = shot("head", plan, *turn)
    north, n = shot("north", plan, *turn, "--boat-map", "north", "--boat-orbit", "90")
    if h != n or h["distance"] <= .5:
        raise RuntimeError("Map orientation, zoom or camera changed an off-screen destination")
    temporal = (*turn, "--tsr", "75", "--temporal-hiz", "--frames-in-flight")
    one, _ = shot("one", plan, *temporal, "1")
    two, _ = shot("two", plan, *temporal, "2")
    if difference(exe, one, two, folder / "slots.png", 0, 15)["changed"]:
        raise RuntimeError("Route depends on frame slot")
    for option, value in (("--boat-waypoint", "nan,0"), ("--boat-waypoint", "1"), ("--boat-arrival", "0"),
                          ("--boat-arrival", ".6")):
        render(exe, boats, "Use 84 " + option, options=(option, value))
    render(exe, boats, "Use at most 32 waypoints", options=("--boat-waypoint", "0,0") * 33)


def check_boat_radar(exe, folder):
    from GltfBoats import fleet

    boats = folder / "boats.glb"
    boats.write_bytes(fleet())

    def shot(name, *args, visible=True, **kwargs):
        image, log = instrument_shot(exe, boats, name, *args, **kwargs)
        line = re.search(r"glTF radar (.*)", log)
        if bool(line) != visible:
            raise RuntimeError(f"Unexpected radar visibility for {name}")
        if not visible:
            return image, {}
        values = {k: float(v) for k, v in re.findall(r"\| (\w+) ([-.\d]+)", line[1])}
        values["bowY"], values["trackY"] = map(float, re.findall(r"\| (?:bow|track) [-.\d]+ ([-.\d]+)", line[1]))
        print(name, values, flush=True)
        return image, values

    still, idle = shot("idle")
    if (idle["contacts"] != 1 or not .5 < idle["nearest"] <= idle["range"] or idle["charts"] != 1 or
            idle["shore"] or idle["limit"] or abs(idle["depth"] - .15) > .0001 or idle["track"] or idle["trackY"]):
        raise RuntimeError("Unexpected flat chart or stationary contact")
    off, _ = shot("off", "--boat-map", "off", visible=False)
    diff = difference(exe, still, off, folder / "radar.png", 0, 15)
    bounds = diff["bounds"]
    if (diff["changed"] < 10000 or not bounds or bounds[2] > diff["width"] * .25 or bounds[1] < diff["height"] * .5):
        raise RuntimeError(f"Map should change only the lower left: {diff}")
    shot("hidden", "--no-ui", visible=False)
    shot("no-hud", "--boat-map", "north", hud="off", visible=False)
    _, close = shot("close", "--boat-map-range", ".5")
    if close["contacts"] or close["nearest"] != -1:
        raise RuntimeError("Contact beyond radar range")
    _, wide = shot("wide", "--boat-map-range", "6")
    if not wide["unknown"] or wide["shore"] or wide["limit"]:
        raise RuntimeError("Unloaded terrain generated a false coast")
    _, coast = shot("coast", height=".3", level=".125")
    if not (coast["shore"] and coast["limit"]):
        raise RuntimeError("Missing shoreline or draft contour")
    _, astern = shot("astern", "--boat-throttle", "-.8")
    if astern["bowY"] != -1 or astern["trackY"] != 1:
        raise RuntimeError("Reverse should not rotate the bow")
    _, drift = shot("drift", "--water-current", ".15,0")
    if drift["track"] != 1 or drift["bowY"] != -1:
        raise RuntimeError("Missing sideways drift")

    turn = ("--boat-throttle", ".85", "--boat-rudder", "-.96")
    head, h = shot("head", *turn, "--boat-map", "heading")
    north, n = shot("north", *turn, "--boat-map", "north")
    if (h["bow"] or h["bowY"] != -1 or n["bow"] > -.2 or n["nearest"] != h["nearest"] or
            abs(n["track"] - (-h["trackY"] * n["bow"] - h["track"] * n["bowY"])) > .0001):
        raise RuntimeError("Inconsistent heading-up and north-up transforms")
    if not difference(exe, head, north, folder / "orientation.png", 0, 15)["changed"]:
        raise RuntimeError("Map did not rotate")
    temporal = (*turn, "--tsr", "75", "--temporal-hiz", "--frames-in-flight")
    one, _ = shot("one", *temporal, "1")
    two, _ = shot("two", *temporal, "2")
    if difference(exe, one, two, folder / "slots.png", 0, 15)["changed"]:
        raise RuntimeError("Radar depends on frame slot")
    for option, value in (("--boat-map", "bad"), ("--boat-map-range", ".4"), ("--boat-map-range", "nan"),
                          ("--boat-map-range", "7")):
        render(exe, boats, "Use 84 " + option, options=(option, value))


def check_boat_hud(exe, folder):
    from GltfBoats import fleet

    boats = folder / "boats.glb"
    boats.write_bytes(fleet())

    def shot(name, *args, hud="only", **kwargs):
        image, log = instrument_shot(exe, boats, name, "--boat-map", "off", *args, hud=hud, **kwargs)
        line = re.search(r"glTF dashboard (.*)", log)
        if hud == "off":
            if line:
                raise RuntimeError("HUD still active after disabling")
            return image, {}
        if not line:
            raise RuntimeError(f"No dashboard readings for {name}")
        values = {k: float(v) for k, v in re.findall(r"\| (\w+) ([-.\d]+)", line[1])}
        print(name, values, flush=True)
        return image, values

    still, idle = shot("idle", "--boat-throttle", "0")
    if idle["speed"] or idle["heading"] or idle["course"] != -1 or idle["rpm"] != 750 or idle["clearance"] <= .025:
        raise RuntimeError("Unexpected readings at rest")
    hidden, _ = shot("hidden", "--boat-throttle", "0", "--no-ui")
    diff = difference(exe, still, hidden, folder / "dashboard.png", 0, 15)
    bounds = diff["bounds"]
    if (diff["changed"] < 10000 or not bounds or bounds[0] < diff["width"] * .2 or
            bounds[2] > diff["width"] * .8 or bounds[1] > 50 or bounds[3] < diff["height"] - 50):
        raise RuntimeError(f"Expected isolated compass and instrument overlays: {diff}")
    disabled, _ = shot("disabled", "--boat-throttle", "0", "--no-ui", hud="off")
    if difference(exe, hidden, disabled, folder / "disabled-diff.png", 0, 15)["changed"]:
        raise RuntimeError("Hidden HUD affected the scene")

    _, drift = shot("current", "--water-current", ".15,0")
    if drift["rpm"] or drift["heading"] or drift["course"] != 90 or drift["speed"] < .1 or drift["surge"]:
        raise RuntimeError("Confused heading with course over ground")
    _, reverse = shot("reverse", "--boat-throttle", "-.8")
    if reverse["course"] != 180 or reverse["surge"] >= 0 or reverse["throttle"] != -.8 or reverse["rpm"] <= 4000:
        raise RuntimeError("Incorrect reverse instruments")
    _, shoal = shot("shoal", level=".09")
    if not (0 < shoal["clearance"] < .025 and shoal["shallow"] and not shoal["grounded"]):
        raise RuntimeError("Missing shallow water warning")
    _, bottom = shot("bottom", "--boat-throttle", ".8", level=".01")
    if bottom["clearance"] or bottom["speed"] or not bottom["grounded"]:
        raise RuntimeError("Missing grounding warning")
    turn = ("--boat-throttle", ".8", "--boat-rudder", "-.75")
    _, port = shot("port", *turn)
    if not (270 < port["heading"] < 360 and port["rudder"] == -.75):
        raise RuntimeError("Incorrect port turn across north")
    for fps in (30, 120):
        _, other = shot(f"port-{fps}", *turn, rate=fps)
        if max(abs(port[k] - other[k]) for k in port) > .05:
            raise RuntimeError("Instruments depend on frame rate")
    temporal = (*turn, "--tsr", "75", "--temporal-hiz", "--frames-in-flight")
    one, _ = shot("one", *temporal, "1")
    two, _ = shot("two", *temporal, "2")
    if difference(exe, one, two, folder / "slots.png", 0, 15)["changed"]:
        raise RuntimeError("HUD depends on frame slot")
    render(exe, boats, "Use 84 --boat-hud", options=("--boat-hud", "invalid"))


def check_boat_camera(exe, folder):
    from GltfBoats import fleet

    boats = folder / "boats.glb"
    boats.write_bytes(fleet())
    turn = ("--boat-throttle", ".8", "--boat-rudder", ".75")
    base = [exe, "84", "--scene", boats, "--no-ui", "--water-level", ".15",
            "--tree-count", "0", "--bush-count", "0", "--water-waves", "0"]

    def capture(tag, mode, *args, fps=60, height="0", playback=None, seconds=2):
        image = folder / (tag + ".png")
        path = folder / (tag + ".cam")
        frames = int(seconds * fps)
        action = ("--camera-play", playback) if playback else ("--camera-record", path)
        result = subprocess.run([*base, "--boat-camera", mode, "--terrain-height", height, *args,
                                 "--fps", str(fps), "--frames", str(frames), *action,
                                 "--screenshot", image, "--shot-frame", str(frames - 1)],
                                cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=40)
        log = result.stdout.decode(errors="replace")
        if result.returncode or any(k in log for k in ("VUID-", "SYNC-HAZARD", "ERROR VALIDATION")):
            raise RuntimeError(f"{tag}: {log[-1500:]}")
        if playback:
            return image
        rows = path.read_text().splitlines()
        keys = [tuple(map(float, s.split())) for s in rows[1:]]
        if (len(keys) != frames or sum(k[-1] for k in keys) != 1 or not keys[0][-1] or
                not all(math.isfinite(x) for k in keys for x in k)):
            raise RuntimeError(f"Bad tracking keys or unexpected cuts: {tag}")
        info = re.search(r"boat camera \| mode (\d+) \| avoided (\d+) \| arm ([\d.]+) \| lift ([\d.]+)", log)
        if not info or int(info[1]) != (1 if mode == "follow" else 2):
            raise RuntimeError(f"Missing camera telemetry: {log[-1500:]}")
        print(tag, info.group(), "last key", keys[-1], flush=True)
        return keys, int(info[2]), path, image

    follow, blocked, _, fixed = capture("fixed", "follow", *turn)
    if blocked or any(abs(k[4] + 90) > .001 for k in follow) or follow[-1][1] - follow[0][1] < .24:
        raise RuntimeError("Follow must translate while keeping its world azimuth")
    chase, blocked, track, live = capture("behind", "chase", *turn)
    if blocked or not -40 < chase[-1][4] < -14 or fixed.read_bytes() == live.read_bytes():
        raise RuntimeError("Chase did not lag the 76 degree turn")
    for rate in (30, 120):
        keys = capture(f"fps-{rate}", "chase", *turn, fps=rate)[0]
        if max(abs(x - y) for x, y in zip(chase[-1][1:6], keys[-1][1:6])) > .02:
            raise RuntimeError("Chase depends on frame rate")
    fast = capture("fast", "chase", *turn, "--boat-response", "14")[0]
    if fast[-1][4] < chase[-1][4] + 4:
        raise RuntimeError("Camera response did not affect turn lag")
    if any(abs(k[6] - math.hypot(.95, .36)) > .0001 for k in chase):
        raise RuntimeError("The camera track did not preserve the distance to the boat")
    replay = capture("replay", "follow", *turn, playback=track)
    comparison = difference(exe, live, replay, folder / "replay-diff.png", 0, 20)
    if comparison["changed"]:
        raise RuntimeError(f"Playback did not reproduce the recorded view: {comparison}")

    # The second boat lies on the -X side. A low boom should retract
    # towards the pilot. With enough clearance it should stay extended.
    low, blocks, _, _ = capture("hull", "follow", "--boat-orbit", "90", "--boat-height", ".1", seconds=.5)
    high, clear, _, _ = capture("high", "follow", "--boat-orbit", "90", "--boat-height", ".8", seconds=.5)
    if not blocks or clear or low[-1][1] < high[-1][1] + .2:
        raise RuntimeError("Boom failed to avoid the neighbouring hull")
    slope = terrain_image(folder, "rising-bank", 2, 2, [0, 0, 255, 255])
    bank, blocks, _, _ = capture("bank", "follow", "--heightmap", slope, "--boat-height", ".1",
                                  height="1.6", seconds=.5)
    if not blocks or bank[-1][3] > .8:
        raise RuntimeError("Camera crossed the bank")

    port = ("--boat-throttle", ".85", "--boat-rudder", "-.96", "--boat-side-drag", "8",
            "--water-current", ".03,.04", "--water-drag", "1.65", "--boat-collisions")

    # Regression: crossing behind the neighbouring hull during a port
    # turn used to change the pitch by 23 degrees in a single frame.
    for mode in ("follow", "chase"):
        keys, _, _, _ = capture("impact-" + mode, mode, *port, seconds=5)
        for previous, current in zip(keys, keys[1:]):
            if math.dist(previous[1:4], current[1:4]) > .12 or abs(previous[5] - current[5]) > 5:
                raise RuntimeError(f"Camera jump during {mode} at {current[0]} s")

    def temporal(slot):
        return render(exe, boats, meshes=590, instances=590, materials=9, images=0, frame=175,
                      expected=("glTF collisions | impacts 1",), variant="-slots" + slot,
                      options=(*port, "--boat-camera", "chase", "--water-level", ".15", "--terrain-height", "0",
                               "--tree-count", "0", "--bush-count", "0", "--tsr", "75", "--temporal-hiz",
                               "--fps", "60", "--frames-in-flight", slot))
    comparison = difference(exe, temporal("1"), temporal("2"), folder / "chase-diff.png", 0, 20)
    if comparison["changed"]:
        raise RuntimeError(f"Chase after impact depends on frame slot: {comparison}")
    for key, value in (("--boat-camera", "bad"), ("--boat-distance", "0"), ("--boat-height", "nan"),
                       ("--boat-response", "17"), ("--boat-orbit", "-181")):
        render(exe, boats, "Use 84 " + key, options=(key, value))


def check_water(exe, folder, mode):
    path = fixture(folder, "water.gltf")
    static, travel = forest_cameras(folder)
    height = terrain_image(folder, "banks", 3, 3, [0, 32, 96, 55, 221, 80, 23, 200, 99])

    def shot(name, *args, view=static, plants=False, expected=(), trees=12, counts=None, updates=None, frame=27,
             underwater=None, resolution=None, meter=None):
        extra = ("--grass-density", "5") if plants else ()
        forest = int(trees > 0)
        if mode == "--water-optics":
            extra += ("--water-reflection-mode", "screen")
        return render(exe, path, meshes=579 + 113 * forest + 2 * plants,
                      instances=580 + 112 * forest + 9 * trees + 117 * plants,
                      materials=3 + 2 * forest + 3 * plants, frame=frame, variant="-" + name,
                      ssr_cuts=5 if view == travel else 1, expected=("glTF water |", *expected),
                      reflection_counts=counts, updates=updates, underwater=underwater, resolution=resolution, meter=meter,
                      options=("--camera-play", view, "--fps", "60", "--tree-count", str(trees),
                               "--bush-count", "12" if plants else "0", *extra, *args))

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"water-diff-{name}.png", 0, 15)["changed"]

    if mode in ("--buoyancy", "--water-current", "--boat-steering", "--boat-collisions", "--engine-effects"):
        from GltfBoats import CAMERA, fleet

        boats = folder / "boats.glb"
        boats.write_bytes(fleet())
        route = folder / "boats.cam"
        route.write_text(CAMERA)
        still = "glTF boat wakes | active 0 | samples 0"
        afloat = "glTF buoyancy | bodies 2 | afloat 2 | grounded 0"
        flat = "peak heave 0.000000 | tilt 0.0000 deg"

        def float_shot(tag, *args, level=".15", waves="0", expected=(), frame=65, values=None,
                       rate=60, drift=None, height="0", helm=None, collisions=None, engine=None):
            return render(exe, boats, meshes=590, instances=590, materials=9, images=0, frame=frame,
                          variant="-" + tag, expected=expected, buoyancy=values, drift=drift, helm=helm,
                          collisions=collisions, engine=engine,
                          options=("--camera-play", route, "--fps", str(rate), "--terrain-height", height,
                                   "--tree-count", "0", "--bush-count", "0", "--water-level", level,
                                   "--water-waves", waves, *args))

        if mode == "--engine-effects":
            readings = []
            muted = ("--propeller-wash", "0", "--engine-spray", "0")
            # Isolate propulsion from displacement waves and horizontal rings.
            quiet = ("--boat-wakes", "0", "--bow-waves", "0", "--water-ripples", "0")
            ahead = ("--boat-throttle", ".8")

            def powered(tag, *args, rate=60, seconds=1, **kwargs):
                image = float_shot(tag, *args, rate=rate, frame=round(seconds * rate) - 2,
                                   engine=readings, **kwargs)
                print(tag, readings[-1], flush=True)
                return image

            idle = powered("idle", "--boat-throttle", "0", "--water-current", ".15,0")
            if any(readings[-1]) or delta(idle, powered("idle-off", "--boat-throttle", "0",
                                                       "--water-current", ".15,0", *muted), "idle"):
                raise RuntimeError("The current started a stopped engine")
            powered("grounded", *ahead, level=".01")
            if any(readings[-1]):
                raise RuntimeError("Grounded boat generated wash")
            off = powered("off", *ahead, *quiet, *muted)
            if any(readings[-1]):
                raise RuntimeError("Disabled engine effects still emit")
            foam = powered("foam", *ahead, *quiet, "--engine-spray", "0")
            steady = readings[-1]
            if steady[:2] != (20, 12) or steady[4] < .99 or abs(steady[5]) > .0001:
                raise RuntimeError("Expected a straight aft jet at 20 Hz")
            if not delta(off, foam, "foam"):
                raise RuntimeError("No visible propeller wash")
            # Hold the hull's radial splashes off in both images.
            dry = (*ahead, *quiet, "--water-splashes", "0")
            if delta(powered("dry", *dry), powered("dry-off", *dry, "--engine-spray", "0"), "dry"):
                raise RuntimeError("Global splash switch did not suppress the engine mist")
            spray = powered("spray", *ahead, *quiet, "--propeller-wash", "0")
            if not delta(off, spray, "spray"):
                raise RuntimeError("No visible directed spray")
            powered("start", *ahead, seconds=.1)
            if readings[-1][2] <= steady[2]:
                raise RuntimeError("Starting load did not exceed cruising load")
            powered("low", "--boat-throttle", ".2")
            if not 0 < readings[-1][2] < steady[2]:
                raise RuntimeError("Load did not respond to throttle")
            powered("reverse", "--boat-throttle", "-.8")
            if readings[-1][4] > -.99:
                raise RuntimeError("Reverse did not redirect the jet")
            turn = (*ahead, "--boat-rudder", ".9")
            powered("turn", *turn)
            angular = readings[-1]
            if angular[5] < .1:
                raise RuntimeError("Missing turn spray")
            for rate in (30, 120):
                powered(f"turn-{rate}", *turn, rate=rate)
                if max(abs(x - y) for x, y in zip(angular, readings[-1])) > .0001:
                    raise RuntimeError("Propeller emission depends on frame rate")
            temporal = (*turn, "--water-impact", ".27,0", "--tsr", "75", "--temporal-hiz", "--frames-in-flight")
            if delta(powered("one", *temporal, "1"), powered("two", *temporal, "2"), "slots"):
                raise RuntimeError("Engine spray and impact depend on frame slot")
            for key, value in (("--propeller-wash", "-1"), ("--engine-spray", "2.1"), ("--engine-spray", "nan")):
                render(exe, boats, "Use 84 " + key, options=(key, value))
            return

        if mode == "--boat-collisions":
            def collision(tag, *args, rate=60, seconds=1, **kwargs):
                first, results = [], []
                shot = float_shot(tag, *args, drift=first, collisions=results, rate=rate,
                                  frame=round(seconds * rate) - 2, **kwargs)
                print(tag, first[0], results[0], flush=True)
                if results[0][-1] > .00001:
                    raise RuntimeError(f"Intersecting hulls after {tag}")
                return shot, first[0], results[0]

            flag = "--boat-collisions"
            ahead = ("--boat-throttle", ".8")
            untouched = float_shot("free", "--buoyancy", *ahead, frame=58)
            on, _, quiet = collision("separate", flag, *ahead)
            if any(quiet) or delta(untouched, on, "separate"):
                raise RuntimeError("Separated hulls interacted")

            boats.write_bytes(fleet(head_on=True))
            # The two boats have equal mass and longitudinal resistance.
            # Internal impulses must cancel in their total velocity.
            def straight(tag, bounce, rate=60, **kwargs):
                _, first, result = collision(tag, *ahead, "--boat-restitution", str(bounce), rate=rate, **kwargs)
                impacts, splashes, closing, x, z, vx, vz, turn, overlap = result
                if not (impacts == splashes == 1 and closing > .1 and z < 0 and vz < 0):
                    raise RuntimeError("Expected an impact, splash and forward momentum transfer")
                reference = -.4 * (1 - math.exp(-1.8))
                if max(abs(x), abs(vx), abs(turn), abs(first[3] + vz - reference)) > .0001:
                    raise RuntimeError("Centred impact added spin or lost momentum")
                return vz, first + result

            soft_speed, _ = straight("soft", 0)
            hard_speed, hard = straight("elastic", 1)
            if not hard_speed < soft_speed:
                raise RuntimeError("Restitution did not affect the struck boat")
            for rate in (30, 120):
                _, other = straight(f"elastic-{rate}", 1, rate)
                if max(abs(a - b) for a, b in zip(hard, other)) > .0001:
                    raise RuntimeError("Impact response depends on frame rate")
            _, _, muted = collision("silent", flag, *ahead, "--water-splashes", "0", "--water-ripples", "0")
            if muted[0] < 1 or muted[1] != 0:
                raise RuntimeError("Disabling water effects changed contact handling")
            _, first, grounded = collision("grounded", flag, *ahead, level=".01")
            if any(first + grounded):
                raise RuntimeError("Grounded boats moved")

            bank = terrain_image(folder, "bank", 2, 2, [255, 255, 0, 0])
            _, first, pinned = collision("bank", flag, *ahead, "--heightmap", bank, height="1",
                                         expected=("afloat 1 | grounded 1",))
            if pinned[0] != 1 or any(pinned[3:]) or first[3] <= 0:
                raise RuntimeError("The approaching boat must rebound without pushing the stranded hull ashore")

            # The stage 80 port turn used to cut through the second boat.
            boats.write_bytes(fleet())
            port = (flag, "--boat-throttle", ".85", "--boat-rudder", "-.96", "--boat-side-drag", "8",
                    "--water-current", ".03,.04", "--water-drag", "1.65")
            _, _, glancing = collision("port", *port, seconds=3)
            if not (glancing[0] > 0 and abs(glancing[7]) > .1):
                raise RuntimeError("Off-centre strike produced no angular response")
            temporal = (*port, "--tsr", "75", "--temporal-hiz", "--frames-in-flight")
            if delta(float_shot("one", *temporal, "1", frame=175, waves="1"),
                     float_shot("two", *temporal, "2", frame=175, waves="1"), "slots"):
                raise RuntimeError("Collisions depend on frame slot")
            for value in ("-.01", "1.1", "nan"):
                render(exe, boats, "Use 84 --boat-restitution", options=("--boat-restitution", value))
            return

        if mode == "--boat-steering":
            def pilot(tag, throttle, rudder, *args, rate=60, **kwargs):
                drift, helm = [], []
                float_shot(tag, "--boat-throttle", str(throttle), "--boat-rudder", str(rudder), *args,
                           rate=rate, frame=rate * 2 - 2, drift=drift, helm=helm, **kwargs)
                return (*drift[0], *helm[0])

            def check(actual, reference, tolerance=.00005):
                if max(abs(x - y) for x, y in zip(actual, reference)) > tolerance:
                    raise RuntimeError(f"Unexpected boat motion: {actual} vs {reference}")

            # From rest in calm water, a rudder alone cannot turn the boat.
            check(pilot("idle", 0, 1, expected=(afloat, still)), (0,) * 6)
            check(pilot("bottom", 1, 1, level=".01", expected=("afloat 0 | grounded 2",)), (0,) * 6)
            gain = 1 - math.exp(-1.8 * 2)
            line = pilot("ahead", .8, 0, expected=(afloat, "glTF boat wakes | active 1"))
            check(line, (0, -.4 * (2 - gain / 1.8), 0, -.4 * gain, 0, 0))
            check(pilot("astern", -.8, 0), tuple(-x for x in line))

            right = pilot("right", .8, .75)
            x, z, vx, vz, turn, yaw = right
            if not (x > .1 and z < -.1 and vx > 0 and 30 < turn < 110 and yaw > 0):
                raise RuntimeError(f"Unexpected turn: {right}")
            check(pilot("left", .8, -.75), (-x, z, -vx, vz, -turn, -yaw))
            check(pilot("back", -.8, .75), (x, -z, vx, -vz, -turn, -yaw))
            for rate in (30, 120):
                check(pilot(f"turn-{rate}", .8, .75, rate=rate), right, .001)
            print(f"30/60/120 FPS turn, offset and speed: {right}", flush=True)

            # A beam current tests lateral damping independently of thrust.
            for drag in (1, 9):
                beam = pilot(f"beam-{drag}", .8, 0, "--water-current", ".15,0", "--boat-side-drag", str(drag))
                gain = 1 - math.exp(-drag * 2)
                check(beam, (.15 * (2 - gain / drag), line[1], .15 * gain, line[3], 0, 0))

            bank = terrain_image(folder, "bank", 2, 2, [255, 255, 0, 0])
            approach = pilot("bank", 1, 0, "--heightmap", bank, height="1", expected=("| bank 1 |",))
            if not (-.19 < approach[1] < -.12 and abs(approach[3]) < .0001):
                raise RuntimeError(f"Boat crossed the shoreline: {approach}")
            temporal = ("--boat-throttle", ".75", "--boat-rudder", "-.8", "--tsr", "75",
                        "--temporal-hiz", "--shadow-split", "--frames-in-flight")
            if delta(float_shot("one", *temporal, "1", waves="1"), float_shot("two", *temporal, "2", waves="1"), "slots"):
                raise RuntimeError("Steering depends on frame slot")
            for key, value in (("--boat-throttle", "1.1"), ("--boat-rudder", "-2"), ("--boat-rudder", "nan"),
                               ("--boat-side-drag", "0"), ("--boat-side-drag", "21")):
                render(exe, boats, "Use 84 " + key, options=(key, value))
            return

        if mode == "--water-current":
            flow = ("--water-current", ".12,-.11")
            values = []

            def run_flow(tag, *args, rate=60, seconds=2, **kwargs):
                return float_shot(tag, *args, rate=rate, frame=seconds * rate - 2, drift=values, **kwargs)

            # Analytical solution for constant flow from rest, with no contact.
            for rate in (30, 60, 120):
                run_flow(f"free-{rate}", "--buoyancy", *flow, rate=rate, expected=(afloat,))
                gain = 1 - math.exp(-1.8 * 2)
                reference = [v * (2 - gain / 1.8) for v in (.12, -.11)] + [v * gain for v in (.12, -.11)]
                if max(abs(x - y) for x, y in zip(values[-1], reference)) > .00003:
                    raise RuntimeError(f"Incorrect drift at {rate} FPS: {values[-1]} vs {reference}")
                print(f"{rate} FPS drift and speed {values[-1]}", flush=True)

            run_flow("slow", *flow, "--water-drag", ".4")
            if not 0 < values[-1][0] < values[0][0]:
                raise RuntimeError("Drag setting did not change acceleration")
            run_flow("grounded", "--buoyancy", *flow, level=".01", expected=("afloat 0 | grounded 2",))
            if any(values[-1]):
                raise RuntimeError("Grounded boats moved")

            # A plane rising in +Z blocks the normal component, preserving +X.
            bank = terrain_image(folder, "bank", 2, 2, [0, 0, 255, 255])
            run_flow("slide", "--buoyancy", "--heightmap", bank, "--water-current", ".15,.5",
                     height="1", expected=("| bank 2 |",))
            x, z, vx, vz = values[-1]
            if not (.20 < x < .24 and .14 < z < .18 and vx > .14 and abs(vz) < .0001):
                raise RuntimeError(f"Failed to slide along the bank: {values[-1]}")

            # Anchored hulls still disturb moving water. Freely drifting
            # hulls stop leaving a wake when their relative speed decays.
            fixed = float_shot("fixed", *flow, expected=("glTF boat wakes | active 2",))
            calm = float_shot("no-flow")
            if delta(fixed, calm, "anchored") < 100:
                raise RuntimeError("Anchored boats left no wake in the current")
            run_flow("settled", "--buoyancy", *flow, seconds=3, expected=("glTF boat wakes | active 0",))
            if delta(float_shot("zero", "--buoyancy", "--water-current", "0,0"),
                     float_shot("default", "--buoyancy"), "still"):
                raise RuntimeError("Zero current changed buoyancy")

            spray = ("--water-impact", "0,.25", "--boat-wakes", "0", "--bow-waves", "0", "--water-ripples", "0")
            if delta(float_shot("spray", *spray, frame=41), float_shot("spray-flow", *spray, *flow, frame=41), "spray"):
                raise RuntimeError("Surface advection changed airborne drops")
            temporal = (*flow, "--buoyancy", "--tsr", "75", "--temporal-hiz", "--frames-in-flight")
            if delta(float_shot("one", *temporal, "1", waves="1"), float_shot("two", *temporal, "2", waves="1"), "slots"):
                raise RuntimeError("Current depends on frame slot")
            for key, value in (("--water-current", ".1"), ("--water-current", "0,nan"), ("--water-current", "-1.2,0"),
                               ("--water-drag", "0"), ("--water-drag", "13")):
                render(exe, boats, "Use 84 " + key, options=(key, value))
            return

        calm = float_shot("calm", "--buoyancy", expected=(afloat, still, flat))
        deeper = float_shot("deep", "--boat-draft", ".45", expected=(afloat, flat))
        if delta(calm, deeper, "draft") < 1000:
            raise RuntimeError("The waterline did not move with draft")
        dry = float_shot("dry", level="-.1")
        land = float_shot("land", "--buoyancy", level="-.1", expected=("afloat 0 | grounded 0",))
        if delta(dry, land, "land"):
            raise RuntimeError("Buoyancy changed a dry mesh")
        float_shot("bottom", "--buoyancy", level=".01", waves="1.5", expected=("afloat 0 | grounded 2", flat))

        locked = float_shot("locked", "--wave-response", "0", waves="1.6", expected=(afloat, flat))
        readings = []
        rocking = float_shot("rock", "--buoyancy", waves="1.6", values=readings,
                             expected=(afloat, still, "crossings 0 | wake 0"))
        heave, tilt = readings[0]
        if not (.0001 < heave < .04 and .1 < tilt < 18) or delta(locked, rocking, "rock") < 1000:
            raise RuntimeError(f"Unexpected motion on waves: {readings}")
        ripple = []
        float_shot("impact", "--buoyancy", "--water-impact", ".27,0", values=ripple, expected=(afloat, still))
        if ripple[0][1] <= .01:
            raise RuntimeError("A local impulse failed to rock the moored hull")

        moving = ("--buoyancy", "--spin", "--tsr", "75", "--temporal-hiz", "--shadow-split", "--frames-in-flight")
        pair = (afloat, "glTF boat wakes | active 2")
        a = float_shot("one", *moving, "1", waves="1", expected=pair)
        b = float_shot("two", *moving, "2", waves="1", expected=pair)
        if delta(a, b, "slots"):
            raise RuntimeError("Buoyancy depends on frame slot")
        for key, value in (("--boat-draft", ".01"), ("--boat-draft", "1"), ("--wave-response", "nan"),
                           ("--wave-response", "3.1")):
            render(exe, boats, "Use 84 " + key, options=(key, value))
        return

    if mode in ("--underwater-captures", "--water-pacing", "--water-resolution"):
        fixed = folder / "fixed.cam"
        fixed.write_text("EugenixCamera 1 84 2\n0 -.28 .13 1.15 -83 38 0 1\n2 -.28 .13 1.15 -83 38 0 0\n")
        pan = folder / "pan.cam"
        pan.write_text("EugenixCamera 1 84 2\n0 -.28 .13 1.15 -83 38 0 1\n1 -.18 .11 1.05 -89 44 0 0\n")
        jump = folder / "jump.cam"
        jump.write_text("EugenixCamera 1 84 2\n0 -.28 .13 1.15 -83 38 0 1\n1 2.4 .13 1.15 -83 38 0 0\n")
        base = ("--terrain-height", "0", "--water-level", ".25", "--cloud-no-shadows")
        full = ("--water-reflection-updates", "always")
        calm = ("--water-waves", "0", "--reflection-lod-pixels", "0")

        def measured(name, *args, view=fixed, plants=False, pacing=None):
            counts = []
            expected = ()
            if pacing is not None:
                both, bottom, shore, neither, advanced = pacing
                expected = (f"glTF water pacing | both {both} | bottom {bottom} | shore {shore} "
                            f"| neither {neither} | advanced {advanced}",)
            image = shot(name, *base, *args, view=view, plants=plants, underwater=counts, expected=expected)
            return image, counts

        if mode == "--water-resolution":
            def sweep(name, pitches):
                track = folder / f"{name}.cam"
                track.write_text(f"EugenixCamera 1 84 {len(pitches)}\n" + "".join(
                    f"{i * .2} -.28 .13 1.15 -83 {pitch} 0 {int(i == 0)}\n"
                    for i, pitch in enumerate(pitches)))
                return track

            low = sweep("low", (10, 10))
            high = sweep("high", (80, 80))
            cycle = sweep("cycle", (10, 80, 10))

            def sized(name, view, *args, want=None):
                sizes = []
                image = shot(name, *base, *calm, *args, view=view, resolution=sizes)
                if want is not None and sizes != want:
                    raise RuntimeError(f"Wrong capture sizes ({name}): {sizes}, expected {want}")
                return image, sizes

            adaptive, _ = sized("low", low, want=[1, 0, 0, 1])
            sized("high", high, "--water-resolution", "adaptive", want=[0, 1, 1, 0])
            sized("ior", low, "--underwater-ior", "1", want=[0, 1, 1, 0])
            sized("half", low, "--water-resolution", "half", want=[1, 0, 1, 0])
            sized("quarter", high, "--water-resolution", "quarter", "--tsr", "75", want=[0, 1, 0, 1])
            sized("disabled", high, "--underwater-view", "tir", want=[0, 0, 0, 0])
            cpu, _ = sized("cpu", low, "--water-reflection-cpu", want=[1, 0, 0, 1])
            if delta(adaptive, cpu, "cpu-resolution"):
                raise RuntimeError("CPU and GPU adaptive captures disagree at LOD0")
            a, counts = sized("one", cycle, "--frames-in-flight", "1")
            b, other = sized("two", cycle, "--frames-in-flight", "2")
            if not all(counts) or counts != other or delta(a, b, "resolution-slots") or delta(a, adaptive, "return"):
                raise RuntimeError("Capture size transitions depend on old contents or frame slot")
            # Slow pitch crosses the shore threshold during animated updates.
            # Both levels must be used without breaking the alternating schedule.
            tilt = folder / "tilt.cam"
            tilt.write_text("EugenixCamera 1 84 2\n0 -.28 .13 1.15 -83 23 0 1\n1 -.28 .13 1.15 -83 83 0 0\n")
            sizes = []
            shot("tilt", *base, "--wind", view=tilt, plants=True, resolution=sizes,
                 expected=("glTF water pacing | both 1 | bottom 14 | shore 14 | neither 0 | advanced 1",))
            if not all(sizes[2:]):
                raise RuntimeError(f"No shore resolution transition during tilt: {sizes}")
            render(exe, path, "Use 84 --water-resolution", options=("--water-resolution", "invalid"))
            return

        if mode == "--water-pacing":
            # 29 frames including priming. Both streams keep the same deadlines.
            moving = ("--temporal-hiz", "--taa", "--csm", "--wind")
            _, original = measured("independent", *moving, "--water-scheduling", "independent",
                                   view=pan, plants=True, pacing=(15, 0, 0, 14, 0))
            phased = (1, 14, 14, 0, 1)
            a, single = measured("one", *moving, "--frames-in-flight", "1",
                                 view=pan, plants=True, pacing=phased)
            b, double = measured("two", *moving, "--frames-in-flight", "2", "--water-scheduling", "staggered",
                                 view=pan, plants=True, pacing=phased)
            if original != [15, 14, 15, 14] or single != original or double != original or delta(a, b, "phase"):
                raise RuntimeError("Water pacing changed the capture rate or depends on the frame slot")
            measured("cpu", *calm, "--water-reflection-cpu", view=pan, pacing=phased)
            measured("four", "--wind", "--reflection-interval", "4", plants=True, pacing=(1, 7, 7, 14, 1))
            measured("idle", *calm, pacing=(1, 0, 0, 28, 0))
            measured("caustics", pacing=(1, 14, 0, 14, 0))
            measured("bed-only", "--water-refraction", "0", pacing=(0, 0, 0, 0, 0))
            immediate = (29, 0, 0, 0, 0)
            measured("jump", *calm, view=jump, pacing=immediate)
            measured("always", *full, view=pan, pacing=immediate)
            measured("fresh", "--reflection-reprojection", "0", view=pan, pacing=immediate)
            render(exe, path, "Use 84 --water-scheduling", options=("--water-scheduling", "invalid"))
            return

        ref, every = measured("every", *calm, *full)
        cached, once = measured("once", *calm)
        if every != [29, 0, 29, 0] or once != [1, 28, 1, 28] or delta(ref, cached, "stable"):
            raise RuntimeError("Static underwater captures did not reproduce the reference")
        cpu, direct = measured("cpu", *calm, "--water-reflection-cpu")
        if direct != once or delta(cpu, cached, "cpu"):
            raise RuntimeError("CPU and GPU lake captures disagree at LOD0")
        _, waves = measured("waves", "--reflection-interval", "3")
        if waves != [10, 19, 1, 28]:
            raise RuntimeError(f"Caustics should only invalidate the bottom: {waves}")
        _, shore = measured("shore", "--water-reflections", "0")
        _, bed = measured("bed", *calm, "--water-refraction", "0")
        if shore != [0, 0, 1, 28] or bed != [1, 28, 0, 0]:
            raise RuntimeError("Disabled underwater captures were submitted")
        for key, value in (("--water-reflection-mode", "screen"), ("--underwater-view", "tir")):
            _, skipped = measured(value, key, value)
            if any(skipped):
                raise RuntimeError(f"Unnecessary planar capture in {value}")
        _, fast = measured("fast", *calm, view=jump)
        if fast != every:
            raise RuntimeError("Reused stale underwater depth after a large translation")
        moving = ("--temporal-hiz", "--tsr", "75", "--csm", "--wind", "--frames-in-flight")
        a, single = measured("single", *moving, "1", view=pan, plants=True)
        b, double = measured("double", *moving, "2", view=pan, plants=True)
        if not single[1] or not single[3] or single != double or delta(a, b, "slots"):
            raise RuntimeError("Adaptive underwater captures depend on the frame slot")
        _, ordinary = measured("ordinary", "--no-bindless", *full, view=pan)
        if ordinary != every:
            raise RuntimeError("Non-bindless underwater captures missing")
        return

    if mode in ("--underwater", "--water-particles", "--water-shafts", "--waterline", "--water-exit",
                "--water-impacts", "--boat-wakes"):
        def pose(name, height, pitch):
            track = folder / f"{name}.cam"
            key = f"-.28 {height} 1.15 -83 {pitch} 0"
            track.write_text(f"EugenixCamera 1 84 2\n0 {key} 1\n2 {key} 0\n")
            return track

        flat = ("--terrain-height", "0", "--water-level", ".25", "--water-waves", "0")
        if mode == "--boat-wakes":
            above = pose("harbor", .68, -21)
            base = ("--terrain-height", "0", "--water-waves", "0", "--water-ripples", "0",
                    "--water-splashes", "0", "--cloud-no-shadows")
            off = ("--boat-wakes", "0", "--bow-waves", "0")
            none = ("glTF boat wakes | active 0 | samples 0",)
            pair = ("glTF boat wakes | active 2 | samples 8",)

            def harbor(tag, *args, view=above, level=".08", spin=True, expected=pair):
                motion = ("--spin",) if spin else ()
                return shot(tag, *base, "--water-level", level, *motion, *args, view=view, frame=61, expected=expected)

            quiet = harbor("quiet", *off, expected=none)
            for tag, key in (("trail", "--bow-waves"), ("bow", "--boat-wakes")):
                if delta(quiet, harbor(tag, key, "0"), tag) < 100:
                    raise RuntimeError(f"Missing {tag} with circular ripples disabled")
            full = harbor("full")
            if delta(full, harbor("foam", "--wake-foam", "0"), "foam") < 100:
                raise RuntimeError("Wake foam control has no effect")
            for tag, setup in (("moored", dict(spin=False)), ("dry", dict(level="-.1"))):
                if delta(harbor(tag, expected=none, **setup), harbor(tag + "-off", *off, expected=none, **setup), tag):
                    raise RuntimeError(f"Unexpected wake on {tag} mesh")
            below = folder / "below.cam"
            key = "-.25 .045 .41 -90 40 0"
            below.write_text(f"EugenixCamera 1 84 2\n0 {key} 1\n2 {key} 0\n")
            under = dict(view=below, level=".21")
            if delta(harbor("below", **under), harbor("below-off", *off, expected=none, **under), "below") < 100:
                raise RuntimeError("Wake slope missing below the lake")
            temporal = ("--tsr", "75", "--rain", "--temporal-hiz", "--frames-in-flight")
            if delta(harbor("one", *temporal, "1"), harbor("two", *temporal, "2"), "slots"):
                raise RuntimeError("Wake path depends on frame slot")
            for key, value in (("--boat-wakes", "-1"), ("--wake-foam", "nan"), ("--bow-waves", "2.1")):
                render(exe, path, "Use 84 " + key, options=(key, value))
            return

        if mode == "--water-impacts":
            above = pose("bank", .68, -21)
            base = (*flat, "--water-caustics", "0", "--cloud-no-shadows")
            hit = ("--water-impact", "-.14,.20")
            no_spray = ("--water-splashes", "0")
            no_wave = ("--water-ripples", "0")

            def lake(tag, *args, frame=41, **kwargs):
                return shot(tag, *base, *args, view=above, frame=frame, **kwargs)

            clear = lake("clear")
            updates = []
            waves = lake("rings", *hit, *no_spray, updates=updates, expected=("glTF water impacts | placed 1",))
            if delta(clear, waves, "rings") < 1000 or updates[0] != 1:
                raise RuntimeError(f"Missing ripples or capture churn: {updates}")
            splash = lake("splash", *hit, *no_wave)
            if delta(clear, splash, "spray") < 100:
                raise RuntimeError("Splash particles did not render")
            if delta(clear, lake("disabled", *hit, *no_spray, *no_wave), "disabled"):
                raise RuntimeError("Disabled impacts changed the scene")
            if delta(waves, lake("settled", *hit, frame=80), "travel") < 1000:
                raise RuntimeError("Wave front did not travel")
            if delta(lake("late", frame=80), lake("landed", *hit, *no_wave, frame=80), "landed"):
                raise RuntimeError("Airborne particles persisted after landing")
            expired = lake("expired", *hit, frame=195, expected=("| active 0",))
            if delta(lake("rest", frame=195), expired, "rest"):
                raise RuntimeError("Ripples did not decay")

            dry = ("--terrain-height", "0", "--water-level", "-.1")
            if delta(shot("land", *dry, view=above),
                     shot("reject", *dry, *hit, view=above, frame=41, expected=("| rejected 1 |",)), "dry"):
                raise RuntimeError("Splash appeared on dry terrain")
            temporal = (*hit, "--tsr", "75", "--temporal-hiz", "--rain", "--csm", "--frames-in-flight")
            if delta(lake("one", *temporal, "1"), lake("two", *temporal, "2"), "slots"):
                raise RuntimeError("Impact depends on frame slot")
            under = pose("under", .10, 32)
            if delta(shot("under-clear", *base, view=under, frame=45),
                     shot("under-wave", *base, *hit, view=under, frame=45), "under") < 100:
                raise RuntimeError("Ripples missing from underside")

            # The imported fixture has two off-axis meshes. Rotating the
            # parent sweeps their bounds through a shallow layer of water.
            moving = ("--terrain-height", "0", "--water-level", ".08", "--spin", "--water-waves", "0")
            moving += ("--boat-wakes", "0", "--bow-waves", "0")
            a = shot("turn", *moving, view=above, frame=58)
            b = shot("turn-off", *moving, *no_spray, *no_wave, view=above, frame=58)
            if delta(a, b, "turn") < 100:
                raise RuntimeError("Moving meshes left no wake")

            cross = folder / "impact.cam"
            cross.write_text("EugenixCamera 1 84 3\n0 -.28 .39 1.15 -83 -10 0 1\n"
                             ".2 -.28 .13 1.15 -83 10 0 0\n.6 -.28 .38 1.15 -83 -20 0 0\n")
            shot("cross", *base, view=cross, frame=51, expected=("| crossings 2 |",))
            for key, value in (("--water-impact", "1"), ("--water-impact", "nan,0"), ("--water-impact", "1,2,3"),
                               ("--water-ripples", "-.1"), ("--water-splashes", "2.1")):
                render(exe, path, "Use 84 " + key, options=(key, value))
            return

        if mode == "--water-exit":
            def route(name, keys):
                track = folder / f"{name}.cam"
                track.write_text(f"EugenixCamera 1 84 {len(keys)}\n" + "".join(
                    f"{time} -.28 {level} 1.15 -83 -6 0 {cut}\n" for time, level, cut in keys))
                return track

            start = [(0, .13, 1), (.20, .37, 0)]
            exit_view = route("surface", start + [(3, .37, 0)])
            repeat = route("twice", start + [(.45, .13, 0), (.7, .37, 0), (3, .37, 0)])
            cut = route("cut", [(0, .13, 1), (.2, .37, 1), (3, .37, 0)])
            jitter = route("jitter", [(0, .2499, 1), (.2, .2501, 0), (3, .37, 0)])
            off = ("--water-exit-drops", "0")
            on = ("--water-exit-drops", "1")
            base = (*flat, "--cloud-no-shadows", "--water-particles", "0")

            def pair(name, camera, frame, *args, expected=()):
                plain = shot(name + "-off", *base, *args, *off, view=camera, frame=frame)
                drops = shot(name + "-on", *base, *args, *on, view=camera, frame=frame, expected=expected)
                return delta(plain, drops, name)

            early = pair("fresh", exit_view, 20, expected=("glTF water exit | event 1 | drain 4.00 s",))
            late = pair("drained", exit_view, 46, "--lens-drain-seconds", ".8")
            if not 100 < late < early:
                raise RuntimeError(f"Unexpected water film drainage: {early} -> {late}")
            if pair("dry", exit_view, 45, "--lens-drain-seconds", ".5"):
                raise RuntimeError("Water remained after the drainage interval")
            for name, camera in (("start", pose("land", .37, -6)), ("submerged", pose("lake", .13, -6)),
                                 ("jump", cut), ("jitter", jitter), ("reentry", repeat)):
                if pair(name, camera, 27):
                    raise RuntimeError(f"Unexpected exit droplets: {name}")
            if pair("again", repeat, 55, expected=("glTF water exit | event 2",)) < 100:
                raise RuntimeError("A second dip did not rewet the lens")
            if pair("rain", exit_view, 25, "--rain", "--droplets", "--lens-drain-seconds", ".5") < 100:
                raise RuntimeError("Rain suppressed the exit film")
            if pair("rain-dry", exit_view, 45, "--rain", "--droplets", "--lens-drain-seconds", ".5"):
                raise RuntimeError("The rain field changed after drainage")
            if pair("preview", exit_view, 24, "--bloom-view") or pair("mask", exit_view, 24, "--underwater-view", "tir"):
                raise RuntimeError("Exit water contaminated a diagnostic view")
            automatic = (*base, "--auto-exposure", "--exposure-trace", "--taa")
            clean, covered = [], []
            shot("meter", *automatic, *off, view=exit_view, meter=clean)
            shot("meter-on", *automatic, *on, view=exit_view, meter=covered)
            if not clean or clean != covered:
                raise RuntimeError("Water on the lens changed exposure metering")
            temporal = (*base, *on, "--tsr", "75", "--temporal-hiz", "--csm", "--frames-in-flight")
            a = shot("single", *temporal, "1", view=exit_view)
            b = shot("double", *temporal, "2", view=exit_view)
            if delta(a, b, "slots"):
                raise RuntimeError("Exit droplets depend on the frame slot")
            for key, value in (("--water-exit-drops", "-.1"), ("--water-exit-drops", "1.1"),
                               ("--lens-drain-seconds", "nan"), ("--lens-drain-seconds", ".2"),
                               ("--lens-drain-seconds", "16")):
                render(exe, path, "Use 84 " + key, options=(key, value))
            return

        if mode == "--waterline":
            off = ("--waterline-radius", "0")
            on = ("--waterline-radius", ".045")
            calm = (*flat, "--water-particles", "0", "--cloud-no-shadows")
            center = pose("center", .25, 0)
            above = pose("above", .25001, 0)
            below = pose("below", .24999, 0)
            a = shot("dry", *calm, *off, view=above)
            b = shot("wet", *calm, *off, view=below)
            dry = shot("enter", *calm, *on, view=above, expected=("glTF waterline | radius 0.045",))
            wet = shot("leave", *calm, *on, view=below)
            before = difference(exe, a, b, folder / "step.png", 0, 15)
            after = difference(exe, dry, wet, folder / "split.png", 0, 15)
            if before["mae"] < 1 or after["mae"] > before["mae"] * .25:
                raise RuntimeError(f"Discontinuous surface crossing: {before} -> {after}")

            # A wave crest can straddle the flat plane used by the capture
            # cameras. The switch must not reveal a strip of untreated bed.
            waves = ("--water-level", ".25", "--water-waves", "1.15", "--taa", "--cloud-no-shadows")
            x = shot("crest-above", *waves, *on, view=above)
            y = shot("crest-below", *waves, *on, view=below)
            crest = difference(exe, x, y, folder / "crest.png", 0, 15)
            if crest["mae"] > 1.0:
                raise RuntimeError(f"Wave crest discontinuity: {crest}")

            # With a horizontal view only the bottom of the port is wet.
            split = shot("split", *calm, *on, view=center)
            straight = shot("straight", *calm, *on, "--water-refraction", "0", view=center)
            bend = difference(exe, split, straight, folder / "bend.png", 0, 15)
            if bend["changed"] < 1000 or bend["bounds"][1] < .44 * bend["height"]:
                raise RuntimeError(f"Refraction missing or leaked into the dry half: {bend}")

            for name, camera, flags in (("sky", pose("sky", .45, -25), ()),
                                        ("deep", pose("deep", .13, 36), ()),
                                        ("disabled", below, ("--underwater-view", "off")),
                                        ("mask", below, ("--underwater-view", "tir"))):
                x = shot(name + "-on", *calm, *flags, *on, view=camera)
                y = shot(name + "-off", *calm, *flags, *off, view=camera)
                if delta(x, y, name):
                    raise RuntimeError(f"Waterline changed {name}")

            cross = folder / "dive.cam"
            cross.write_text("EugenixCamera 1 84 3\n0 -.28 .32 1.15 -83 -4 0 1\n"
                             ".2 -.28 .22 1.15 -83 5 0 0\n.7 -.28 .28 1.15 -83 1 0 0\n")
            opts = (*on, "--water-level", ".25", "--temporal-hiz", "--tsr", "75", "--csm", "--frames-in-flight")
            single = shot("single", *opts, "1", view=cross)
            double = shot("double", *opts, "2", view=cross)
            if delta(single, double, "cross"):
                raise RuntimeError("Waterline depends on the frame slot")
            shot("screen", *calm, *on, "--water-scattering", "0", "--water-reflection-mode", "screen",
                 "--cpu-culling", view=above)
            for value in ("-.01", ".121", "nan"):
                render(exe, path, "Use 84 --waterline-radius", options=("--waterline-radius", value))
            return

        if mode == "--water-shafts":
            view = pose("beams", .12, 14)
            above = pose("air", .55, -30)
            light = ("--terrain-height", "0", "--water-level", ".38", "--water-particles", "0",
                     "--water-caustics", "0", "--sun-azimuth", "-83", "--sun-elevation", "35")
            waves = ("--water-waves", "1")
            off = ("--water-shafts", "0")
            on = ("--water-shafts", "2")
            reference = shot("baseline", *light, *waves, *off, view=view)
            counts = []
            lit = shot("beams", *light, *waves, *on, view=view, underwater=counts,
                       expected=("glTF underwater shafts | strength 2.00",))
            if delta(lit, reference, "shafts") < 1000 or counts != [1, 28, 1, 28]:
                raise RuntimeError(f"No volume lighting or unexpected capture updates: {counts}")

            # Look down, away from the interface. With receiver caustics off,
            # only the wave focus in the volume can animate this flat bed.
            down = pose("down", .18, -50)
            a = shot("early", *light, *waves, *on, view=down)
            b = shot("late", *light, *waves, *on, view=down, frame=49)
            if delta(a, b, "shaft-motion") < 500:
                raise RuntimeError("The light field does not follow the waves")
            for name, camera, flags in (("air", above, waves),
                                        ("calm", view, ("--water-waves", "0")),
                                        ("night", view, (*waves, "--night")),
                                        ("match", view, (*waves, "--underwater-ior", "1")),
                                        ("clear", view, (*waves, "--water-scattering", "0")),
                                        ("mask", view, (*waves, "--underwater-view", "tir")),
                                        ("disabled", view, (*waves, "--underwater-view", "off")),
                                        ("surface", pose("surface", .379, 85), waves)):
                a = shot(name + "-on", *light, *flags, *on, view=camera)
                b = shot(name + "-off", *light, *flags, *off, view=camera)
                if delta(a, b, name):
                    raise RuntimeError(f"Unexpected shafts in {name}")
            temporal = (*light, *waves, *on, "--cloud-no-shadows", "--temporal-hiz", "--csm",
                        "--tsr", "75", "--frames-in-flight")
            a = shot("single", *temporal, "1", view=view)
            b = shot("double", *temporal, "2", view=view)
            if delta(a, b, "shaft-slots"):
                raise RuntimeError("Underwater shafts depend on the frame slot")
            for value in ("-.1", "3.1", "nan"):
                render(exe, path, "Use 84 --water-shafts", options=("--water-shafts", value))
            return

        if mode == "--water-particles":
            view = pose("suspended", .13, 5)
            still = (*flat, "--water-caustics", "0", "--cloud-no-shadows")
            off = ("--water-particles", "0")
            on = ("--water-particles", "1")
            # Leave only the discrete grains, without volume or animated waves.
            grains = (*still, "--water-scattering", "0")
            clear = shot("clear", *grains, *off, view=view)
            frozen = (*grains, *on, "--water-particle-speed", "0")
            first = shot("frozen", *frozen, view=view, expected=("glTF water particles | density 1.00 | speed 0.00",))
            if delta(first, clear, "grains") < 100:
                raise RuntimeError("Missing individual suspended particles")
            if delta(first, shot("later", *frozen, view=view, frame=46), "frozen"):
                raise RuntimeError("Static particles drift over time")
            counts = []
            moving = shot("moving", *grains, *on, view=view, underwater=counts)
            if delta(first, moving, "drift") < 100 or counts != [1, 28, 1, 28]:
                raise RuntimeError(f"Particle motion missing or invalidating captures: {counts}")
            medium = shot("medium", *still, *on, view=view)
            if delta(medium, shot("water", *still, *off, view=view), "silt") < 1000:
                raise RuntimeError("Missing fine suspended matter")

            for name, camera, flags in (("air", pose("air", .55, -30), ()),
                                        ("mask", view, ("--underwater-view", "tir")),
                                        ("disabled", view, ("--underwater-view", "off")),
                                        ("surface", pose("surface", .249, 85), ("--water-scattering", "0"))):
                a = shot(name + "-on", *still, *flags, *on, view=camera)
                b = shot(name + "-off", *still, *flags, *off, view=camera)
                if delta(a, b, name):
                    raise RuntimeError(f"Particles outside the visible water segment: {name}")
            # Keep the flat bed beyond the .02 near plane and in front of the grains.
            bed = pose("bed", .03, -85)
            if delta(shot("bed-on", *grains, *on, view=bed), shot("bed-off", *grains, *off, view=bed), "depth"):
                raise RuntimeError("Particles leaked through the opaque lake bed")
            moving_camera = folder / "motes.cam"
            moving_camera.write_text("EugenixCamera 1 84 2\n0 -.28 .13 1.15 -83 5 0 1\n1 -.18 .11 1.05 -89 44 0 0\n")
            temporal = (*still, *on, "--tsr", "75", "--csm", "--temporal-hiz", "--frames-in-flight")
            a = shot("single", *temporal, "1", view=moving_camera)
            b = shot("double", *temporal, "2", view=moving_camera)
            if delta(a, b, "slots"):
                raise RuntimeError("Suspended particles depend on the frame slot")
            # Grains share the display target with streaks after TSR.
            combo = (*grains, "--rain", "--tsr", "67", "--no-bindless")
            if delta(shot("rain", *combo, *off, view=view), shot("rain-on", *combo, *on, view=view), "rain") < 100:
                raise RuntimeError("Rain or temporal resolve suppressed the particle draw")
            for key, value in (("--water-particles", "-.1"), ("--water-particles", "1.1"),
                               ("--water-particle-speed", "nan"), ("--water-particle-speed", "4.1")):
                render(exe, path, "Use 84 " + key, options=(key, value))
            return

        # A horizontal interface puts the critical ray 41.39 degrees above the horizon.
        up = pose("critical", .13, 41.39)
        mask = (*flat, "--underwater-view", "tir")
        matched = shot("matched", *mask, "--underwater-ior", "1", view=up)
        water = shot("water", *mask, view=up, expected=("glTF underwater | IOR 1.333 | view 2",))
        dense = shot("dense", *mask, "--underwater-ior", "1.6", view=up)
        area = delta(matched, water, "critical")
        if area < 1000 or delta(matched, dense, "dense") <= area:
            raise RuntimeError("The region of total internal reflection must increase with IOR")
        if delta(matched, shot("zenith", *mask, view=pose("zenith", .13, 88)), "zenith"):
            raise RuntimeError("Unexpected internal reflection at near-normal incidence")

        lit = shot("interface", *flat, view=up, expected=("glTF planar water |",))
        old = shot("off", *flat, "--underwater-view", "off", view=up)
        if delta(lit, old, "interface") < 1000:
            raise RuntimeError("Underwater interface missing")
        if delta(lit, shot("no-bending", *flat, "--water-refraction", "0", view=up), "bend") < 100:
            raise RuntimeError("Transmission direction unchanged")
        if delta(lit, shot("no-mirror", *flat, "--water-reflections", "0", view=up), "bottom") < 100:
            raise RuntimeError("Reflected lake bed missing")
        above = pose("above", .56, -28)
        if delta(shot("above", *flat, view=above), shot("control", *flat, "--underwater-view", "off", view=above), "above"):
            raise RuntimeError("Submerged optics changed the above-water camera")
        shot("cpu", *flat, "--cpu-culling", "--water-scattering", "0", view=up, expected=("glTF planar water |",))
        shot("screen", *flat, "--water-reflection-mode", "screen", "--tsr", "75", "--ssr", view=up)

        cross = folder / "cross.cam"
        cross.write_text("EugenixCamera 1 84 3\n0 -.28 .42 1.15 -83 -15 0 1\n"
                         ".2 -.28 .15 1.15 -83 32 0 0\n1 -.28 .42 1.15 -83 -15 0 0\n")
        sequence = (*flat, "--temporal-hiz", "--taa", "--csm", "--frames-in-flight")
        a = shot("single", *sequence, "1", view=cross)
        b = shot("double", *sequence, "2", view=cross)
        if delta(a, b, "rotation"):
            raise RuntimeError("Underwater capture depends on the frame slot")
        for key, value in (("--underwater-ior", ".99"), ("--underwater-ior", "1.61"),
                           ("--underwater-ior", "nan"), ("--underwater-view", "bad")):
            render(exe, path, "Use 84 " + key, options=(key, value))
        return

    if mode == "--water-lighting":
        above = folder / "above.cam"
        above.write_text("EugenixCamera 1 84 2\n0 -.28 .56 1.15 -83 -33 0 1\n2 -.28 .56 1.15 -83 -33 0 0\n")
        below = folder / "below.cam"
        below.write_text("EugenixCamera 1 84 2\n0 -.28 .15 1.15 -83 -23 0 1\n2 -.28 .15 1.15 -83 -23 0 0\n")
        flat = ("--terrain-height", "0", "--water-level", ".25", "--sun-elevation", "45")
        off = ("--water-caustics", "0", "--water-scattering", "0")
        lit = shot("lit", *flat, view=above, expected=("glTF water lighting | caustics 1.00 | scattering 1.00",))
        diffuse = shot("diffuse", *flat, "--water-caustics", "0", view=above)
        if delta(lit, diffuse, "focus") < 1000 or delta(diffuse, shot("old", *flat, *off, view=above), "medium") < 1000:
            raise RuntimeError("Missing caustics or underwater scattering")
        calm = (*flat, "--water-waves", "0")
        if delta(shot("calm", *calm, view=above), shot("smooth", *calm, "--water-caustics", "0", view=above), "calm"):
            raise RuntimeError("A flat surface still focuses light")
        dry = ("--terrain-height", "0", "--water-level", "-.5")
        if delta(shot("dry", *dry), shot("control", *dry, *off), "dry"):
            raise RuntimeError("Underwater light leaked onto dry land")
        # No interface in this view. Only the projected wave pattern should move.
        submerged = (*flat, "--water-reflections", "0", "--water-refraction", "0", "--cpu-culling")
        first = shot("below", *submerged, view=below)
        if delta(first, shot("later", *submerged, view=below, frame=43), "animation") < 1000:
            raise RuntimeError("Static caustics on submerged receivers")
        if delta(first, shot("clear", *submerged, "--water-scattering", "0", view=below), "below") < 1000:
            raise RuntimeError("Missing underwater camera attenuation without water optics")
        for key, value in (("--water-caustics", "-.1"), ("--water-caustics", "3.1"),
                           ("--water-scattering", "nan"), ("--water-scattering", "4.1")):
            render(exe, path, "Use 84 " + key, options=(key, value))
        return

    if mode == "--reflection-reprojection":
        pan = folder / "pan.cam"
        pan.write_text("EugenixCamera 1 84 2\n0 -.51 .69 1.26 -76 -11 0 1\n1.5 -.28 .56 1.15 -83 -10 0 0\n")
        jump = folder / "jump.cam"
        jump.write_text("EugenixCamera 1 84 2\n0 -.51 .69 1.26 -76 -11 0 1\n1 4.5 .69 1.26 -76 -11 0 0\n")
        full = ("--water-reflection-updates", "always")

        def measured(name, *args, view=pan):
            stats = []
            image = shot(name, "--water-level", ".095", "--water-waves", "0", "--water-refraction", "0",
                         *args, view=view, updates=stats)
            if sum(stats) != 29:
                raise RuntimeError(f"Missing reprojection decisions ({name}): {stats}")
            return image, stats

        reference, every = measured("full", *full)
        baseline, disabled = measured("disabled", "--reflection-reprojection", "0")
        if every[0] != 29 or disabled != every or delta(reference, baseline, "disabled"):
            raise RuntimeError("Disabling reprojection did not restore full captures")
        first, one = measured("one", "--frames-in-flight", "1")
        second, two = measured("two", "--frames-in-flight", "2")
        if one != [15, 0, 0, 0, 14] or two != one or delta(first, second, "slot"):
            raise RuntimeError(f"Mirror scheduling depends on frame slots: {one}, {two}")
        error = difference(exe, reference, first, folder / "reprojection.png", 0, 15)
        print(f"Mirror reprojection error: {error}", flush=True)
        if error["mae"] > 1 or error["rmse"] > 5:
            raise RuntimeError(f"Excessive reprojection error: {error}")
        _, cpu = measured("cpu", "--reflection-reprojection", "3", "--water-reflection-cpu")
        if cpu[0] != 8 or cpu[4] != 21:
            raise RuntimeError(f"Incorrect maximum reprojection age: {cpu}")
        _, large = measured("jump", view=jump)
        if large[4]:
            raise RuntimeError("Large camera motion reused an old capture")
        _, cuts = measured("cuts", view=travel)
        if cuts[4] or cuts[0] < 5:
            raise RuntimeError("Camera cuts reused an old projection")
        _, moving = measured("moving", "--spin")
        if moving[4]:
            raise RuntimeError("Dynamic geometry reused an old projection")
        _, scaled = measured("scaled", "--temporal-hiz", "--tsr", "75", "--csm", "--ssr")
        if not scaled[4]:
            raise RuntimeError("TSR camera never reprojected its mirror")
        for value in ("-1", "4", ".5"):
            render(exe, path, "Use 84 --reflection-reprojection", options=("--reflection-reprojection", value))
        return

    if mode == "--adaptive-reflections":
        sky = folder / "sky.cam"
        sky.write_text("EugenixCamera 1 84 2\n0 0 1 0 -90 63 0 1\n2 0 1 0 -90 63 0 0\n")
        bank = folder / "bank.cam"
        bank.write_text("EugenixCamera 1 84 2\n0 0 .56 1.15 -83 -10 0 1\n2 0 .56 1.15 -83 -10 0 0\n")
        dry = folder / "dry.cam"
        dry.write_text("EugenixCamera 1 84 2\n0 0 .56 1.15 -83 -60 0 1\n2 0 .56 1.15 -83 -60 0 0\n")
        full = ("--water-reflection-updates", "always")

        def measured(name, *args, view=bank, plants=False):
            counters = []
            image = shot(name, "--water", *args, view=view, plants=plants, updates=counters)
            if sum(counters) != 29:
                raise RuntimeError(f"Missing scheduling decisions ({name}): {counters}")
            return image, counters

        base = ("--water-level", ".095", "--taa", "--temporal-hiz", "--cloud-no-shadows")
        reference, every = measured("every", *base, *full)
        cached, once = measured("cached", *base)
        if every[0] != 29 or once != [1, 28, 0, 0, 0] or delta(reference, cached, "stable"):
            raise RuntimeError("Caching changed the water image or followed TAA jitter")
        _, cpu = measured("cpu-cache", "--water-reflection-cpu", "--water-level", ".095")
        if cpu[0] != 1 or not cpu[1]:
            raise RuntimeError("CPU fallback did not reuse the mirror")
        skyImage, outside = measured("outside", *base, view=sky)
        skyReference, _ = measured("outside-full", *base, *full, view=sky)
        if outside[2] != 29 or delta(skyImage, skyReference, "sky"):
            raise RuntimeError("Water outside the camera was not culled correctly")
        for slots in ("1", "2"):
            _, hidden = measured("hidden-" + slots, "--terrain-height", "0", "--water-level", "-1",
                                 "--frames-in-flight", slots, "--reflection-interval", "1", "--wind",
                                 view=dry, plants=True)
            if hidden[3] < 24 or hidden[2] or hidden[0] > 4:
                raise RuntimeError(f"Occluded water continued updating: {hidden}")
        _, wind = measured("animated", "--water-level", ".095", "--wind", "--reflection-interval", "4", plants=True)
        if wind != [8, 21, 0, 0, 0]:
            raise RuntimeError(f"Unexpected animation cadence: {wind}")
        _, spin = measured("dynamic", "--water-level", ".095", "--spin")
        if spin[0] != 29:
            raise RuntimeError("Moving geometry did not invalidate the mirror")
        after, cuts = measured("travel", "--temporal-hiz", view=travel)
        original, _ = measured("travel-full", "--temporal-hiz", *full, view=travel)
        if cuts[0] < 5 or delta(after, original, "travel"):
            raise RuntimeError("Stale reflection after camera cuts and terrain streaming")
        for key, value in (("--water-reflection-updates", "invalid"), ("--reflection-interval", "0"),
                           ("--reflection-interval", "17"), ("--reflection-interval", "1.5")):
            render(exe, path, "Use 84 " + key, options=(key, value))
        return

    if mode == "--planar-water":
        # The top ray points 15 degrees down. Even the base of the fixture
        # (13.6 degrees down) is above the screen. Its reflection is visible.
        bank = folder / "mirror.cam"
        bank.write_text("EugenixCamera 1 84 2\n0 0 .23 .95 -90 -36 0 1\n2 0 .23 .95 -90 -36 0 0\n")
        smooth = ("--terrain-height", "0", "--water-level", ".03", "--water-waves", "0", "--water-refraction", "0")
        screen = ("--water-reflection-mode", "screen")
        original = path.read_text()
        bright = json.loads(original)
        bright["materials"][0]["emissiveFactor"] = [1, .06, .01]
        pairs = []
        for tag, data in (("dark", original), ("bright", json.dumps(bright))):
            path.write_text(data)
            pairs.append((
                shot(tag + "-planar", *smooth, view=bank, trees=0, expected=("glTF planar water |",)),
                shot(tag + "-screen", *smooth, *screen, view=bank, trees=0),
                shot(tag + "-submerged", "--terrain-height", "0", "--water-level", ".55",
                     "--water-refraction", "0", "--cpu-culling", trees=0),
                shot(tag + "-submerged-gpu", "--terrain-height", "0", "--water-level", ".55",
                     "--water-refraction", "0", "--temporal-hiz", trees=0),
            ))
        path.write_text(original)
        changes = [delta(a, b, f"capture-{i}") for i, (a, b) in enumerate(zip(*pairs))]
        if changes[0] < 100 or any(changes[1:]):
            raise RuntimeError(f"Incorrect off-screen or submerged reflection: {changes}")
        print(f"Off-screen emissive geometry changed {changes[0]} planar pixels, screen and submerged unchanged")
        opts = ("--water-reflection-mode", "planar", "--water-level", ".095", "--clouds", "--wind",
                "--temporal-hiz", "--taa", "--csm", "--frames-in-flight")
        one = shot("planar-one", *opts, "1", view=travel, plants=True)
        two = shot("planar-two", *opts, "2", view=travel, plants=True)
        if delta(one, two, "planar-rotation"):
            raise RuntimeError("Planar reflection changed with frames in flight")
        # Keep the main view identical. Only the mirrored camera changes path or pixel budget.
        counts = []
        reference = shot("mirror-cpu", "--water-reflection-cpu", "--hiz", expected=("| CPU",))
        fine = shot("mirror-fine", "--reflection-lod-pixels", "0", "--hiz", counts=counts)
        # GPU and CPU transform arithmetic can round one colour step apart.
        if difference(exe, reference, fine, folder / "mirror-error.png", 0, 15)["peak"] > 1:
            raise RuntimeError("Mirror GPU LOD0 differs from the CPU reference")
        shot("mirror-lod", "--reflection-lod-pixels", "4", "--hiz", counts=counts)
        if counts and (len(counts) != 2 or counts[0][:2] != (0, 0) or counts[1][0] != 4 or
                       not counts[1][1] or counts[1][2] >= counts[0][2]):
            raise RuntimeError(f"Reflection LOD did not reduce triangles: {counts}")
        fixed = shot("mirror-fixed", "--no-bindless", "--reflection-lod-pixels", "0", *smooth, view=bank, trees=0)
        direct = shot("mirror-direct", "--temporal-hiz", "--reflection-lod-pixels", "0", *smooth, view=bank, trees=0)
        if delta(fixed, direct, "mirror-direct"):
            raise RuntimeError("Temporal reflection read the wrong source transforms")
        if delta(pairs[0][0], fixed, "mirror-fixed"):
            raise RuntimeError("Fixed-material reflection lost offscreen geometry")
        for value in ("nan", "-1", "65"):
            render(exe, path, "Use 84 --reflection-lod-pixels", options=("--reflection-lod-pixels", value))
        shot("planar-scaled", "--water", "--tsr", "75", "--gtao", "--ssr", expected=("glTF planar water |",))
        render(exe, path, "Use 84 --water-reflection-mode", options=("--water-reflection-mode", "invalid"))
        return

    if mode == "--water-optics":
        shore = folder / "shore.cam"
        shore.write_text("EugenixCamera 1 84 2\n0 -.28 .56 1.15 -83 -10 0 1\n2 -.28 .56 1.15 -83 -10 0 0\n")
        bank = ("--water-level", ".095", "--water-waves", ".38", "--clouds", "--cloud-no-shadows")
        off = ("--water-reflections", "0", "--water-refraction", "0")
        both = shot("optics", *bank, view=shore, expected=("reflection 1.00 | refraction 1.00 | clouds 1",))
        bent = shot("bent", *bank, "--water-reflections", "0", view=shore,
                    expected=("reflection 0.00 | refraction 1.00 | clouds 0",))
        mirror = shot("mirror", *bank, "--water-refraction", "0", view=shore)
        if delta(both, bent, "reflection") < 1000 or delta(both, mirror, "refraction") < 100:
            raise RuntimeError("Missing reflected geometry or refracted lake bed")
        dry = ("--terrain-height", "0", "--water-level", "-.5", "--cpu-culling")
        if delta(shot("empty", *dry), shot("off", *dry, *off), "dry"):
            raise RuntimeError("Optics changed visible land with water below the entire scene")
        opts = ("--water-refraction", ".8", "--heightmap", height, "--temporal-hiz", "--taa", "--csm",
                "--frames-in-flight")
        one = shot("single", *opts, "1", view=travel, plants=True)
        two = shot("double", *opts, "2", view=travel, plants=True)
        if delta(one, two, "rotation"):
            raise RuntimeError("Water snapshot changed with frames in flight")
        shot("scaled", "--water", "--tsr", "75", "--gtao", "--ssr", expected=("glTF water optics | snapshot",))
        for key, value in (("--water-reflections", "nan"), ("--water-refraction", "1.1"),
                           ("--water-reflections", "-.01")):
            render(exe, path, "Use 84 " + key, options=(key, value))
        return

    flat = ("--terrain-height", "0", "--lod-pixels", "0")
    dry = shot("dry", *flat, "--water", trees=0, expected=("submerged 0/",))
    flood = shot("flood", *flat, "--water-level", ".25", "--water", trees=0,
                 expected=("glTF water | level 0.250 | shore 0.120 | waves 1.00",))
    calm = shot("calm", *flat, "--water-waves", "0", "--water-level", ".25", trees=0)
    if delta(dry, flood, "surface") < 1000 or delta(calm, flood, "waves") < 100:
        raise RuntimeError("Water or wave normals missing on flooded plain")
    shot("plants", *flat, "--water-level", ".25", "--moisture", "1", plants=True,
         expected=("glTF forest | patches 0/112 | trees 0", "| trees 0 | bushes 0 |"))
    ref = shot("lake", "--water")
    back = shot("return", "--water", view=travel, expected=("rebuilt 11 | matched 3", "rebuilt 21 | matched 5"))
    if delta(ref, back, "return"):
        raise RuntimeError("Water changed after revisiting the same page")
    narrow = shot("narrow", "--shore-height", ".02", "--cpu-culling", trees=0)
    wide = shot("wide", "--shore-height", ".4", "--cpu-culling", trees=0)
    if delta(narrow, wide, "shore") < 1000:
        raise RuntimeError("Shore height did not affect the bank material")
    opts = ("--water", "--heightmap", height, "--wind", "--temporal-hiz", "--taa", "--csm", "--frames-in-flight")
    one = shot("one", *opts, "1", view=travel, plants=True)
    two = shot("two", *opts, "2", view=travel, plants=True)
    if delta(one, two, "rotation"):
        raise RuntimeError("Water vertex stream changed with frames in flight")
    for key, value in (("--water-level", "nan"), ("--water-level", "2.1"),
                       ("--shore-height", "0"), ("--water-waves", "-1")):
        render(exe, path, "Use 84 " + key, options=(key, value))


def check_biomes(exe, folder):
    path = fixture(folder, "biomes.gltf")
    static, travel = forest_cameras(folder)
    bare = terrain_image(folder, "stone", 2, 2, [0, 0, 255] * 4)
    height = terrain_image(folder, "hills", 3, 3, [0, 32, 96, 55, 221, 80, 23, 200, 99])
    counts = []

    def shot(name, *args, view=static, plants=False, expected=()):
        extra = ("--grass-density", "5") if plants else ()
        return render(exe, path, meshes=691 + 2 * plants, instances=799 + 117 * plants,
                      materials=4 + 3 * plants, frame=27, variant="-" + name, forest_counts=counts,
                      ssr_cuts=5 if view == travel else 1, expected=expected,
                      options=("--camera-play", view, "--fps", "60", "--tree-count", "12",
                               "--bush-count", "12" if plants else "0", *extra, *args))

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"biomes-diff-{name}.png", 0, 15)["changed"]

    flat = ("--terrain-height", "0", "--lod-pixels", "0")
    dry = shot("dry", *flat, "--moisture", "0")
    normal = shot("default", *flat, "--biomes")
    wet = shot("wet", *flat, "--moisture", "1")
    if not counts[0] < counts[1] < counts[2] <= 112 * 12 or delta(dry, wet, "climate") < 1000:
        raise RuntimeError(f"Biome density did not follow moisture: {counts}")
    back = shot("return", *flat, "--biomes", view=travel, expected=("rebuilt 11 | matched 3", "rebuilt 21 | matched 5"))
    if delta(normal, back, "return") or counts[-1] != counts[1]:
        raise RuntimeError("Biome distribution changed after revisiting a page")
    shot("bare", "--biomes", "--moisture", "1", "--splatmap", bare, expected=("glTF forest | patches 0/112 | trees 0",))
    diagnostic = shot("map", *flat, "--biome-view", "--biomes", "--stream-seed", "17",
                      expected=("glTF biomes | seed 17 | moisture 0.500 | scale 1.000 | map 1",))
    scaled = shot("scale", *flat, "--biome-scale", "2", "--biome-view", "--cpu-culling")
    if delta(normal, diagnostic, "map") < 1000 or delta(diagnostic, scaled, "scale") < 1000:
        raise RuntimeError("Missing biome diagnostic or region scaling")
    opts = ("--biomes", "--heightmap", height, "--wind", "--temporal-hiz", "--taa", "--csm", "--frames-in-flight")
    one = shot("one", *opts, "1", view=travel, plants=True)
    two = shot("two", *opts, "2", view=travel, plants=True)
    if delta(one, two, "rotation"):
        raise RuntimeError("Biome vegetation changed with frames in flight")
    for key, value in (("--moisture", "-.01"), ("--moisture", "nan"), ("--biome-scale", "0"), ("--biome-scale", "5")):
        render(exe, path, "Use 84 " + key, options=(key, value))


def check_forest(exe, folder):
    path = fixture(folder, "forest.gltf")
    static, travel = forest_cameras(folder)
    bare = terrain_image(folder, "bare", 2, 2, [0, 0, 255] * 4)
    height = terrain_image(folder, "ridge", 3, 3, [0, 32, 96, 55, 221, 80, 23, 200, 99])

    def shot(name, *args, view=static, forest=True, expected=(), trees=12):
        patches = 112 if forest and trees else 0
        setting = ("--forest",) if forest else ("--terrain-horizon", "--impostors")
        return render(exe, path, meshes=578 + int(trees > 0) + patches, instances=579 + trees * 9 + patches,
                      materials=2 + 2 * int(trees > 0), frame=27, variant="-" + name,
                      ssr_cuts=5 if view == travel else 1, expected=expected,
                      options=("--camera-play", view, "--fps", "60", "--tree-count", str(trees),
                               "--bush-count", "0", *setting, *args))

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"forest-diff-{name}.png", 0, 15)["changed"]

    flat = ("--terrain-height", "0", "--lod-pixels", "0")
    count = "glTF forest | patches 112/112 | trees 1344 | rebuilt 112 | matched 0"
    ref = shot("flat", *flat, expected=(count,))
    if delta(ref, shot("near", *flat, forest=False), "visible") < 1000:
        raise RuntimeError("The distant forest did not affect the rendered terrain")
    back = shot("return", *flat, view=travel, expected=(count, "rebuilt 11 | matched 3", "rebuilt 21 | matched 5"))
    if delta(ref, back, "return"):
        raise RuntimeError("Different forest after returning to the same viewpoint")
    shot("bare", "--splatmap", bare, expected=("glTF forest | patches 0/112 | trees 0",))
    shot("cpu", *flat, "--cpu-culling", expected=(count,))
    shot("disabled", "--terrain-height", "0", trees=0)
    opts = ("--heightmap", height, "--wind", "--temporal-hiz", "--taa", "--csm", "--frames-in-flight")
    one = shot("one", *opts, "1", view=travel)
    two = shot("two", *opts, "2", view=travel)
    if delta(one, two, "rotation"):
        raise RuntimeError("Forest changed with frames in flight")


def check_terrain_horizon(exe, folder):
    path = fixture(folder, "horizon.gltf")
    static, travel = folder / "overview.cam", folder / "travel.cam"
    start = "0 2.7 0 -90 -14 0"
    static.write_text(f"EugenixCamera 1 84 2\n0 {start} 1\n2 {start} 0\n")
    travel.write_text(f"EugenixCamera 1 84 5\n0 {start} 1\n.10 4 3 0 -90 -15 0 1\n"
                      ".20 -24 6 20 -90 -19 0 1\n"
                      f".30 {start} 1\n2 {start} 0\n")
    topology = "glTF horizon | radius 40 | edge 1536 | vertices 17600 | triangles 33344"
    changes = ("center 1 0 | resident 9 | generated 3", "center -6 5 | resident 9 | generated 9",
               "center 0 0 | resident 9 | generated 9 | retained 0 | total 30")

    def shot(name, *args, view=static, density=.06):
        expected = () if density is None else (topology + f" | fog {density:.3f}",)
        if view == travel:
            expected += changes
        extra = int(density is not None)
        return render(exe, path, meshes=577 + extra, instances=578 + extra, materials=2,
                      frame=26, variant="-" + name, ssr_cuts=4 if view == travel else 1,
                      options=("--camera-play", view, "--fps", "60", "--lod-pixels", "0", *args),
                      expected=expected)

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"horizon-diff-{name}.png", 0, 15)["changed"]

    near = shot("near", "--terrain-stream", density=None)
    clear = shot("clear", "--distance-fog", "0", "--terrain-horizon", density=0)
    fog = shot("fog", "--terrain-horizon")
    if delta(near, clear, "extent") < 10000:
        raise RuntimeError("Horizon did not extend the terrain")
    if delta(clear, fog, "fog") < 10000:
        raise RuntimeError("Distance fog did not change the horizon")
    if delta(fog, shot("back", "--terrain-horizon", view=travel), "return"):
        raise RuntimeError("Horizon changed after returning to the origin")
    height = terrain_image(folder, "hill", 3, 3, [0, 32, 96, 55, 221, 80, 23, 200, 99])
    opts = ("--heightmap", height, "--terrain-horizon", "--distance-fog", ".08", "--taa", "--csm",
            "--temporal-hiz", "--frames-in-flight")
    one = shot("one", *opts, "1", view=travel, density=.08)
    two = shot("two", *opts, "2", view=travel, density=.08)
    if delta(one, two, "rotation"):
        raise RuntimeError("Horizon differs between frame slots")
    shot("cpu", "--terrain-horizon", "--cpu-culling", view=travel)
    for value in ("nan", "-.1", "1"):
        render(exe, path, "Use 84 --distance-fog", options=("--distance-fog", value))


def check_terrain_stream(exe, folder):
    path = fixture(folder, "stream.gltf")
    static, travel = folder / "start.cam", folder / "cross.cam"
    start = "0 1.6 0 -90 -19 0"
    static.write_text(f"EugenixCamera 1 84 2\n0 {start} 1\n2 {start} 0\n")
    travel.write_text(f"EugenixCamera 1 84 7\n0 {start} 1\n.08 {start} 0\n"
                      ".10 4 1.6 0 -90 -19 0 1\n.20 8 1.6 -4 -90 -19 0 1\n"
                      f".30 -28 1.6 20 -90 -19 0 1\n.40 {start} 1\n2 {start} 0\n")
    initial = "center 0 0 | resident 9 | generated 9 | retained 0 | total 9"
    changes = ("center 1 0 | resident 9 | generated 3 | retained 6 | total 12",
               "center 2 -1 | resident 9 | generated 5 | retained 4 | total 17",
               "center -7 5 | resident 9 | generated 9 | retained 0 | total 26",
               "center 0 0 | resident 9 | generated 9 | retained 0 | total 35")

    def shot(name, *args, view=static, plants=False):
        vegetation = ("--grass-density", "5", "--impostors", "--tree-count", "6", "--bush-count", "12") if plants else ()
        return render(exe, path, meshes=577 + 3 * plants, instances=578 + 171 * plants,
                      ssr_cuts=5 if view == travel else 1,
                      materials=2 + 5 * plants, frame=36, variant="-" + name,
                      options=("--terrain-stream", "--camera-play", view, "--fps", "60", "--cloud-no-shadows",
                               *vegetation, *args),
                      expected=(initial, *changes) if view == travel else (initial,))

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"stream-diff-{name}.png", 0, 15)

    ref = shot("start", "--lod-pixels", "0")
    back = shot("return", "--lod-pixels", "0", view=travel)
    if delta(ref, back, "return")["changed"]:
        raise RuntimeError("Reloaded terrain did not restore the original surface")
    if delta(ref, shot("seed", "--stream-seed", "42", "--lod-pixels", "0"), "seed")["changed"] < 1000:
        raise RuntimeError("Stream seed did not affect the generated pages")
    motion = ("--wind", "--temporal-hiz", "--taa", "--csm", "--shadow-split",
              "--lod-smooth", "--frames-in-flight")
    one = shot("one", *motion, "1", view=travel, plants=True)
    two = shot("two", *motion, "2", view=travel, plants=True)
    if delta(one, two, "rotation")["changed"]:
        raise RuntimeError("Streamed geometry depends on the frame slot")
    # Jump just past the boundary without a prefetch run-up. The reverse
    # crossing must reuse all three retired pages, independent of CPU speed.
    reverse = folder / "reverse.cam"
    reverse.write_text(f"EugenixCamera 1 84 4\n0 {start} 1\n.1 2.01 1.6 0 -90 -19 0 1\n"
                       f".2 {start} 1\n2 {start} 0\n")
    height = terrain_image(folder, "ridge", 3, 3, [128, 245, 129, 53, 230, 60, 143, 160, 50])
    paint = terrain_image(folder, "grass", 2, 2, [255, 0, 0] * 4)
    render(exe, path, meshes=577, instances=578, materials=2, frame=21, variant="-reverse",
           options=("--terrain-stream", "--camera-play", reverse, "--fps", "60", "--heightmap", height,
                    "--splatmap", paint, "--cpu-culling"),
           expected=(initial, changes[0], "center 0 0 | resident 9 | generated 3 | retained 6 | total 15",
                     "total 15 | trees 0 | bushes 0 | prefetched 3"))
    render(exe, path, "Use 84 --stream-seed", options=("--stream-seed", "65536"))
    render(exe, path, "Terrain streaming requires a fixed world", options=("--terrain-stream", "--grid"))


def check_impostors(exe, folder):
    path = fixture(folder, "impostors.gltf")
    near, far = folder / "close.cam", folder / "distant.cam"
    near.write_text("EugenixCamera 1 84 2\n0 0 .45 2.45 -90 -10 0 1\n2 0 .45 2.45 -90 -10 0 0\n")
    far.write_text("EugenixCamera 1 84 2\n0 0 4 5 -90 -38 0 1\n2 0 4 5 -90 -38 0 0\n")
    turf = terrain_image(folder, "turf", 2, 2, [255, 0, 0] * 4)

    def shot(name, *args, view=far, atlas=True, gpu=(), trees=15, bushes=48):
        kinds = int(trees > 0) + int(bushes > 0)
        setting = ("--impostors",) if atlas else ()
        return render(exe, path, meshes=65 + kinds, instances=66 + trees + bushes, materials=2 + kinds * (1 + atlas),
                      frame=16, variant="-" + name, gpu_expected=gpu,
                      options=("--terrain", "--terrain-height", "0", "--splatmap", turf, "--tree-count", str(trees),
                               "--bush-count", str(bushes), "--camera-play", view, "--fps", "60", *setting, *args))

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"atlas-diff-{name}.png", 0, 15)

    full = ("--lod-pixels", "0")
    for option in (full, ("--cpu-culling",)):
        fine = shot("mesh" + option[0], *option, atlas=False)
        if delta(fine, shot(option[0], *option), option[0])["changed"]:
            raise RuntimeError(f"Impostors affected full detail with {option}")

    # All 64 terrain chunks have 112 triangles. Each of the 63 plants
    # contributes exactly two and the imported fixture has two triangles.
    coarse = ("--lod-pixels", "64", "--impostor-pixels", "512", "--shadow-lod-texels", "2")
    expected = ("glTF impostors | limit 512.0 px | trees 15 | bushes 48", "| triangles 7296")
    distant = shot("distant", *coarse, gpu=expected)
    mesh = shot("mesh", "--lod-pixels", "64", "--shadow-lod-texels", "2", atlas=False)
    if delta(mesh, distant, "replace")["changed"] < 100:
        raise RuntimeError("The distant grove did not switch to impostors")
    for mode in ("--no-bindless", "--hiz", "--temporal-hiz"):
        if delta(distant, shot(mode, *coarse, mode, gpu=expected), mode)["mae"] > .01:
            raise RuntimeError(f"Impostor depth or coverage mismatch with {mode}")

    shot("small", "--impostor-pixels", "1", view=near, gpu=("limit 1.0 px | trees 0 | bushes 0",))
    shot("trees", *coarse, bushes=0, gpu=("limit 512.0 px | trees 15 | bushes 0",))
    shot("bushes", *coarse, trees=0, gpu=("limit 512.0 px | trees 0 | bushes 48",))
    travel = folder / "travel.cam"
    travel.write_text("EugenixCamera 1 84 3\n0 0 4 5 -90 -38 0 1\n.09 0 4 5 -90 -38 0 0\n.25 0 .85 2.3 -90 -17 0 0\n")
    motion = ("--lod-smooth", "--wind", "--temporal-hiz", "--taa", "--csm", "--shadow-split", "--frames-in-flight")
    one = shot("one", *motion, "1", view=travel)
    two = shot("two", *motion, "2", view=travel)
    if delta(one, two, "motion")["changed"]:
        raise RuntimeError("Impostor transition depends on frame slot")
    for value in ("0", "513", "nan"):
        render(exe, path, "Use 84 --impostor-pixels", options=("--impostor-pixels", value))


def check_grove(exe, folder):
    path = fixture(folder, "grove.gltf")
    camera = folder / "grove.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 0 4 5 -90 -38 0 1\n2 0 4 5 -90 -38 0 0\n")
    turf = terrain_image(folder, "lawn", 2, 2, [255, 0, 0] * 4)
    path_map = terrain_image(folder, "trail", 2, 2, [0, 255, 0] * 4)

    def shot(name, *args, trees=15, bushes=48, placed=None, seed=41, mask=turf, gpu=(), grass=False, height="0"):
        actual = placed if placed is not None else (trees, bushes)
        kinds = int(trees > 0) + int(bushes > 0) + int(grass)
        plants = ("--grass-density", "7") if grass else ()
        return render(exe, path, meshes=65 + kinds, instances=66 + sum(actual) + grass, materials=2 + kinds,
                      frame=16, variant="-" + name, gpu_expected=gpu,
                      options=("--terrain", "--terrain-height", height, "--splatmap", mask, "--tree-count", str(trees),
                               "--bush-count", str(bushes), "--grove-seed", str(seed), "--camera-play", camera,
                               "--fps", "60", *plants, *args),
                      expected=(f"glTF grove | trees {actual[0]}/{trees} | bushes {actual[1]}/{bushes} | seed {seed}",))

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"grove-diff-{name}.png", 0, 15)

    fine = ("--lod-pixels", "0")
    full = shot("fine", *fine, gpu=("glTF grove | GPU | tree LOD 15/0/0 | bush LOD 48/0/0",))
    for mode in ("--cpu-culling", "--no-bindless", "--temporal-hiz"):
        if delta(full, shot(mode, *fine, mode), mode)["mae"] > .01:
            raise RuntimeError(f"Different grove coverage with {mode}")
    # More than two 64-lane waves in a single mesh/material run.
    shot("dense", *fine, trees=0, bushes=193, gpu=("bush LOD 193/0/0",))
    reduced = shot("reduced", "--lod-pixels", "64", gpu=("tree LOD 0/0/15 | bush LOD 0/0/48",))
    if delta(full, reduced, "lod")["changed"] < 100:
        raise RuntimeError("Distant vegetation still uses full geometry")
    for name, image in (("seed", shot("seed", *fine, seed=49)), ("wind", shot("wind", *fine, "--wind")),
                        ("trees", shot("trees", *fine, bushes=0)), ("bushes", shot("bushes", *fine, trees=0))):
        if delta(full, image, name)["changed"] < 100:
            raise RuntimeError(f"Missing grove variation for {name}")

    bare = shot("bare", *fine, trees=0, bushes=0, mask=path_map)
    blocked = shot("blocked", *fine, placed=(0, 0), mask=path_map)
    if delta(bare, blocked, "trail")["changed"]:
        raise RuntimeError("Plants on fully painted soil")
    ridges = terrain_image(folder, "ridges", 5, 2, [0, 255, 0, 255, 0] * 2)
    shot("steep", *fine, "--heightmap", ridges, height="2", placed=(0, 0))

    motion = ("--wind", "--temporal-hiz", "--taa", "--csm", "--shadow-split", "--lod-smooth", "--frames-in-flight")
    one = shot("one", *motion, "1", grass=True)
    two = shot("two", *motion, "2", grass=True)
    if delta(one, two, "motion")["changed"]:
        raise RuntimeError("Grove motion differs between frame slots")
    for option, value in (("--tree-count", "-1"), ("--bush-count", "257"), ("--grove-seed", "65536")):
        render(exe, path, "Use 84 --tree-count", options=(option, value))


def check_terrain_maps(exe, folder):
    path = fixture(folder, "paint.gltf")
    near, far = folder / "near.cam", folder / "far.cam"
    near.write_text("EugenixCamera 1 84 2\n0 .12 .38 1.6 -90 -30 0 1\n2 .12 .38 1.6 -90 -30 0 0\n")
    far.write_text("EugenixCamera 1 84 2\n0 0 4 5 -90 -38 0 1\n2 0 4 5 -90 -38 0 0\n")

    def shot(name, *args, grass=False, view=near, expected=()):
        plants = ("--grass-density", "9") if grass else ()
        return render(exe, path, meshes=65 + grass, instances=66 + grass, materials=2 + grass,
                      frame=10, variant="-" + name, expected=expected,
                      options=("--terrain-height", "0", *plants, "--camera-play", view, "--fps", "60", *args))

    def changed(a, b, name):
        return difference(exe, a, b, folder / f"paint-diff-{name}.png", 0, 15)["changed"]

    def paint(name, pixel):
        return terrain_image(folder, name, 3, 2, pixel * 6)

    auto = shot("auto")
    for name, pixel in (("black", [0, 0, 0]), ("clear", [20, 200, 30, 0])):
        if changed(auto, shot(name, "--splatmap", paint(name, pixel)), name):
            raise RuntimeError(f"{name} splat texels changed automatic shading")
    turf = ("--splatmap", paint("turf", [255, 0, 0]))
    soil = ("--splatmap", paint("soil", [0, 255, 0]))
    red = shot("red", *turf, expected=("glTF terrain maps | splat 3x2 | detail 128x128 | strength 0.85",))
    if changed(red, shot("dim", "--splatmap", paint("dim", [1, 0, 0])), "normalization"):
        raise RuntimeError("RGB splat brightness affected normalized weights")
    if changed(red, shot("meadow", *turf, grass=True), "meadow") < 1000:
        raise RuntimeError("Turf layer failed to plant grass")
    if changed(shot("soil", *soil), shot("path", *soil, grass=True), "path"):
        raise RuntimeError("Grass remained on painted soil")

    mode = ("--terrain-material", "weights")
    half = shot("half", *mode, "--splatmap", paint("half-rock", [0, 0, 255, 128]))
    full = shot("full", *mode, "--splatmap", paint("rock", [0, 0, 255]))
    base = shot("base", *mode)
    if min(changed(half, base, "partial"), changed(half, full, "opaque")) < 1000:
        raise RuntimeError("Partial splat opacity did not blend with automatic coverage")

    demo = (*mode, "--splatmap", "demo")
    mask = shot("demo", *demo)
    if changed(mask, base, "mask") < 1000:
        raise RuntimeError("Paint did not affect layer weights")
    for option in ("--cpu-culling", "--no-bindless", "--temporal-hiz"):
        if changed(mask, shot("demo" + option, *demo, option), option):
            raise RuntimeError(f"Painted terrain differs with {option}")

    grain = terrain_image(folder, "grain", 16, 16, [(i * 47) % 256 for i in range(256)])
    custom = ("--detail-map", grain)
    off = ("--terrain-detail", "0")
    close = shot("detail", *custom, expected=("detail 16x16",))
    if min(changed(close, auto, "custom"), changed(close, shot("off", *off), "detail")) < 1000:
        raise RuntimeError("Detail map missing at close range")
    if changed(shot("far", *custom, view=far), shot("flat", *off, view=far), "distance"):
        raise RuntimeError("Detail map visible beyond fade distance")

    render(exe, path, "Terrain splat map requires RGB or RGBA", options=("--splatmap", grain))
    pixel = terrain_image(folder, "pixel", 1, 1, [64])
    render(exe, path, "Terrain detail map must be at least 2x2", options=("--detail-map", pixel))
    render(exe, path, "Use 84 --splatmap", options=(*soil, *turf))
    render(exe, path, "Use 84 --terrain-detail", options=("--terrain-detail", "2.01"))


def check_terrain(exe, folder):
    path = fixture(folder, "terrain.gltf")
    camera = folder / "hills.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 .1 1.15 3 -92 -20 0 1\n2 .1 1.15 3 -92 -20 0 0\n")

    def image(name, w, h, pixels):
        return terrain_image(folder, name, w, h, pixels)

    # A non-square linear ramp. Both halves have a slope close to 14 degrees.
    ramp = image("red ramp", 3, 2, [0, 128, 255] * 2)
    saddle = image("saddle", 2, 2, [255, 0, 0, 255])

    def shot(name, *args, source=ramp, grass=True, expected=(), gpu_expected=(), view=camera, frame=18):
        ground = ("--heightmap", source) if source else ("--terrain",)
        plants = ("--grass-density", "9") if grass else ()
        kind = "heightmap" if source else "hills"
        return render(exe, path, meshes=65 + grass, instances=66 + grass, materials=2 + grass,
                      frame=frame, variant="-" + name, gpu_expected=gpu_expected,
                      options=(*ground, *plants, "--camera-play", view, "--fps", "60", *args),
                      expected=(f"glTF terrain | {kind} | 129x129 | triangles 32768", *expected))

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"terrain-diff-{name}.png", 0, 15)

    # All chunks fit inside the frustum. The full rim is unchanged even on the coarsest level.
    overview = folder / "overview.cam"
    overview.write_text("EugenixCamera 1 84 2\n0 0 4 5 -90 -38 0 1\n2 0 4 5 -90 -38 0 0\n")
    full = ("glTF chunks | 8x8 | LOD 64/0/0 | triangles 32768",)
    coarse = ("glTF chunks | 8x8 | LOD 0/0/64 | triangles 7168",)
    flat = ("--terrain-height", "0")
    fine = shot("plane", *flat, source=None, grass=False, view=overview, expected=full)
    low = shot("reduced", *flat, "--lod-pixels", "3", source=None, grass=False, view=overview,
               gpu_expected=coarse)
    if delta(fine, low, "flat")["mae"] > .05:
        raise RuntimeError("Simplifying a flat field changed its shading or coverage")
    # A horizontal plane has exactly one projection. The difference must appear
    # only when side projections start contributing on steep sections.
    plane = shot("planar-flat", *flat, "--terrain-material", "planar", source=None, grass=False, view=overview)
    if delta(fine, plane, "flat-projection")["mae"] > .01:
        raise RuntimeError("Triplanar projection changed horizontal terrain")

    cliff = image("cliff", 2, 6, [255, 255, 255, 255, 255, 255, 0, 0, 0, 0, 0, 0])

    def material(mode, *args):
        return shot("cliff-" + mode + "".join(args), "--terrain-material", mode, "--terrain-height", "1.5",
                    *args, source=cliff, grass=False, view=overview, expected=(f"glTF terrain material | {mode} |",))

    steep = material("triplanar")
    for mode in ("planar", "baked", "weights"):
        if delta(steep, material(mode), mode)["changed"] < 1000:
            raise RuntimeError(f"No visible change on cliff with {mode} material")
    if delta(steep, material("triplanar", "--no-bindless"), "descriptors")["mae"] > .01:
        raise RuntimeError("Terrain material differs between descriptor paths")
    render(exe, path, "Use 84 --terrain-material", options=("--terrain-material", "unknown"))

    shot("far", "--lod-pixels", "64", source=None, grass=False, view=overview, gpu_expected=coarse)
    shot("mixed", "--terrain-lod-view", "--lod-pixels", "1", source=None, grass=False, view=overview)
    overlay = shot("overlay", *flat, "--terrain-lod-view", "--hiz", "--lod-smooth", source=None,
                   grass=False, view=overview, gpu_expected=coarse)
    if delta(low, overlay, "overlay")["changed"] < 1000:
        raise RuntimeError("Missing terrain LOD overlay")

    # Cross multiple LOD boundaries, then hold exactly the same camera pose.
    jump = folder / "jump.cam"

    def move(cut=0):
        jump.write_text("EugenixCamera 1 84 4\n0 0 .28 1.15 -90 -19 0 1\n.06 0 .28 1.15 -90 -19 0 0\n"
                        f".075 0 4 5 -90 -38 0 {cut}\n2 0 4 5 -90 -38 0 0\n")

    def transition(tag, *flags, frame=9, smooth=True, grass=False, active=True):
        expected = ("glTF terrain morph | chunks ",) if active and smooth else ()
        options = ("--lod-smooth",) if smooth else ()
        if not grass:
            options += ("--terrain-lod-view",)
        return shot(tag, "--lod-pixels", "3", *options, *flags, source=None, grass=grass,
                    view=jump, frame=frame, gpu_expected=expected)

    move()
    final = transition("discrete", smooth=False)
    mid = transition("morph")
    for mode in ("--hiz", "--temporal-hiz", "--no-bindless"):
        if delta(mid, transition("morph" + mode, mode), mode)["changed"]:
            raise RuntimeError(f"Different terrain transition with {mode}")
    if delta(final, transition("settled", frame=34), "settled")["changed"]:
        raise RuntimeError("Terrain failed to settle on the destination mesh")
    wind = ("--wind", "--temporal-hiz", "--taa", "--frames-in-flight")
    one = transition("grass-one", *wind, "1", grass=True)
    two = transition("grass-two", *wind, "2", grass=True)
    if delta(one, two, "grass-morph")["changed"]:
        raise RuntimeError("Grass reprojection during terrain morph depends on frame slot")
    move(cut=1)
    if delta(final, transition("cut", "--temporal-hiz", active=False), "cut")["changed"]:
        raise RuntimeError("Camera cut retained terrain morph history")

    ground = shot("ground", grass=False)
    rejected = shot("steep", "--grass-slope", "10", expected=("height 1.00 | LOD 0/0/0",))
    if delta(ground, rejected, "slope")["changed"]:
        raise RuntimeError("Grass remained on steep terrain")
    planted = shot("ramp", "--grass-slope", "20")
    if delta(ground, planted, "plant")["changed"] < 1000:
        raise RuntimeError("No visible grass on allowed terrain")
    if delta(ground, shot("flat", "--terrain-height", "0", grass=False), "height")["changed"] < 1000:
        raise RuntimeError("Heightmap did not displace terrain")
    for tag, source in (("ramp", ramp), ("saddle", saddle), ("hills", None)):
        wind = ("--wind-strength", "1.25", "--grass-slope", "40")
        gpu = shot(tag + "-gpu", *wind, source=source)
        cpu = shot(tag + "-cpu", *wind, "--cpu-culling", source=source)
        diff = delta(gpu, cpu, tag)
        if diff["mae"] > .01 or diff["percent"] > .05:
            raise RuntimeError(f"Different CPU/GPU terrain placement on {tag}: {diff}")
    combo = ("--wind", "--temporal-hiz", "--lod-pixels", "2", "--lod-smooth", "--csm", "--shadow-split",
             "--local-lights", "mixed", "--taa", "--frames-in-flight")
    if delta(shot("one", *combo, "1"), shot("two", *combo, "2"), "slots")["changed"]:
        raise RuntimeError("Terrain depends on frame slot")
    render(exe, path, "Terrain heightmap must be at least 2x2",
           options=("--heightmap", image("narrow", 1, 2, [255, 0])))
    render(exe, path, "Cannot decode image", options=("--heightmap", folder / "missing.png"))
    for flag, value in (("--terrain-height", "nan"), ("--terrain-height", "3"), ("--grass-slope", "-1")):
        render(exe, path, "Use 84 " + flag, options=(flag, value))


def check_grass(exe, folder):
    path = fixture(folder, "grass.gltf")
    camera = folder / "grass.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 0 -.36 4 -90 -9 0 1\n2 0 -.36 4 -90 -9 0 0\n")

    def capture(tag, *args, frame=18, expected=(), gpu_expected=()):
        options = ("--open-roof", "--grass-density", "11", "--camera-play", camera, "--fps", "60", *args)
        return render(exe, path, variant="-" + tag, options=options, frame=frame, meshes=3,
                      materials=9, instances=30, gpu_expected=gpu_expected,
                      expected=("patches 1 | tufts 605/patch", *expected))

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"grass-diff-{name}.png", 0, 15)["changed"]

    # 605 is intentionally not divisible by either the scatter or the cull group size.
    still = capture("still", expected=("seed 17 | height 1.00 | LOD 605/0/0",))
    for tag, flag in (("cpu", "--cpu-culling"), ("bound", "--no-bindless"), ("depth", "--hiz"),
                      ("temporal", "--temporal-hiz")):
        # Direct and indirect paths may round depth differently on intersecting blades.
        if changes(still, capture(tag, flag), tag) > (32 if tag == "cpu" else 0):
            raise RuntimeError(f"Grass scatter differs in {tag}")
    for budget, levels in (("2", "0/605/0"), ("16", "0/0/605")):
        capture("lod" + budget, "--lod-pixels", budget,
                gpu_expected=("glTF grass | GPU", "height 1.00 | LOD " + levels))
    for tag, value in (("seed", "0"), ("height", ".35")):
        if changes(still, capture(tag, "--grass-" + tag, value), tag) < 1000:
            raise RuntimeError(f"Grass ignores {tag}")
    wind = ("--wind-strength", "1.6", "--wind-azimuth", "15")
    moving = capture("moving", *wind)
    if changes(moving, capture("later", *wind, frame=49), "time") < 1000:
        raise RuntimeError("Wind did not animate the grass")
    if changes(moving, capture("direct", *wind, "--cpu-culling"), "direct") > 32:
        raise RuntimeError("Grass bending differs between direct and indirect draws")
    motion = capture("motion", "--motion-view", *wind)
    if motion and changes(motion, capture("static", "--motion-view"), "velocity") < 100:
        raise RuntimeError("Missing grass velocities")
    combo = (*wind, "--shadow-split", "--csm", "--local-lights", "mixed", "--taa", "--temporal-hiz",
             "--lod-pixels", "2", "--lod-smooth", "--shadow-lod", "--frames-in-flight")
    if changes(capture("one", *combo, "1"), capture("two", *combo, "2"), "slots"):
        raise RuntimeError("Grass depends on frame slot")
    for option, value in (("density", "3"), ("density", "33"), ("seed", "-1"), ("height", "nan")):
        render(exe, path, "Use 84 --grass-density", options=("--grass-" + option, value))


def check_foliage(exe, folder):
    path = fixture(folder, "leaves.gltf")
    rear = folder / "reverse.cam"
    rear.write_text("EugenixCamera 1 84 2\n0 0 0 -4 90 0 0 1\n2 0 0 -4 90 0 0 0\n")

    def compare(a, b, name):
        return difference(exe, a, b, folder / f"leaf-diff-{name}.png", 0, 15)

    def view(tag, *args, source=path):
        return render(exe, source, variant="-" + tag, options=("--fps", "60", *args))

    # Look at the back of a single-sided triangle and its mirrored instance.
    reverse = ("--camera-play", rear)
    leaf = ("--foliage-material", "0")
    off = ("--leaf-transmission", "0")
    hidden = view("hidden", *reverse)
    visible = view("visible", *reverse, *leaf, *off)
    delta = compare(hidden, visible, "sides")
    if delta["changed"] < 1000 or not delta["bounds"][0] < delta["width"] // 2 < delta["bounds"][2]:
        raise RuntimeError(f"Missing back faces on the mirrored pair: {delta}")
    masked = fixture(folder, "cutout.gltf", mask=True)
    if compare(hidden, view("mask", *reverse, *leaf, source=masked), "mask")["changed"]:
        raise RuntimeError("Transmission filled a transparent cutout")

    sun = (*reverse, *leaf, "--physical-sky", "--sun-elevation", "24", "--ibl-intensity", ".01", "--sun-azimuth")
    plain = view("plain", *sun, "90", *off)
    lit = view("lit", *sun, "90")
    back = compare(plain, lit, "sun")["mae"]
    thick = compare(plain, view("thick", *sun, "90", "--leaf-thickness", "4"), "thickness")["mae"]
    front = compare(view("front", *sun, "-90"), view("flat", *sun, "-90", *off), "front")["mae"]
    if not back > max(2 * thick, 2 * front, .1):
        raise RuntimeError(f"Expected directional transmission, got {back}, thick {thick}, front {front}")
    for tag, flag in (("cpu", "--cpu-culling"), ("bound", "--no-bindless"), ("depth", "--hiz")):
        if compare(lit, view(tag, *sun, "90", flag), tag)["changed"]:
            raise RuntimeError(f"Foliage shading differs in {tag}")

    camera = Path(__file__).resolve().parent / "Benchmark" / "GltfLocalVolume.cam"

    def plants(tag, *args):
        return render(exe, path, variant="-" + tag, meshes=3, materials=9, instances=56, frame=16,
                      options=("--open-roof", "--foliage", "--camera-play", camera, "--fps", "60", *args),
                      expected=("glTF foliage | imported -1 | gallery 1",))

    night = ("--night", "--ibl-intensity", ".01", "--local-lights")
    def response(mode):
        return compare(plants(mode, *night, mode), plants(mode + "-off", *night, mode, *off), mode)["mae"]

    if response("mixed") <= response("off"):
        raise RuntimeError("Local lights did not illuminate the back of the leaves")
    combo = ("--wind", "--shadow-split", "--csm", "--pcss", "--local-lights", "mixed", "--gtao",
             "--contact-shadows", "--probes", "corrected", "--ssr-temporal", "--taa", "--frames-in-flight")
    one = plants("one", *combo, "1")
    if one and compare(one, plants("two", *combo, "2"), "slots")["changed"]:
        raise RuntimeError("Foliage lighting depends on frame slot")
    render(exe, path, "Invalid glTF foliage material", options=("--foliage-material", "99"))
    for option, value in (("transmission", "nan"), ("transmission", "1.1"), ("thickness", "0")):
        render(exe, path, "Use 84 --leaf-" + option, options=("--leaf-" + option, value))


def check_wind(exe, folder):
    path = fixture(folder, "wind.gltf")
    camera = folder / "foliage.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 -.62 -.13 1.94 -101 -11 0 1\n2 -.62 -.13 1.94 -101 -11 0 0\n")

    def capture(tag, *args, frame=22, expected=()):
        options = ("--open-roof", "--foliage", "--camera-play", camera, "--fps", "60", *args)
        return render(exe, path, variant="-" + tag, options=options, frame=frame, meshes=3,
                      materials=9, instances=56, expected=expected)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"wind-diff-{name}.png", 0, 15)["changed"]

    still = capture("still")
    if changes(still, capture("zero", "--wind-strength", "0"), "disabled"):
        raise RuntimeError("Zero strength deformed the plants")
    wind = ("--wind-strength", "1.6", "--wind-azimuth", "45")
    moving = capture("wind", *wind, expected=("glTF wind | material 7 | strength 1.600",))
    if changes(still, moving, "bend") < 1000 or changes(moving, capture("later", *wind, frame=51), "time") < 1000:
        raise RuntimeError("Missing or stationary wind")
    if changes(moving, capture("reverse", "--wind-strength", "1.6", "--wind-azimuth", "-135"), "reverse") < 1000:
        raise RuntimeError("Ignored wind direction")
    if changes(capture("paused", "--wind-speed", "0"), capture("paused-later", "--wind-speed", "0", frame=51), "pause"):
        raise RuntimeError("Paused wind continued moving")

    for tag, flag in (("cpu", "--cpu-culling"), ("bound", "--no-bindless"), ("depth", "--hiz"),
                      ("temporal", "--temporal-hiz")):
        if changes(moving, capture(tag, *wind, flag), tag):
            raise RuntimeError(f"Wind geometry differs in {tag}")
    csm = (*wind, "--csm", "--local-lights", "mixed", "--wet")
    split = capture("split", *csm, "--shadow-split",
                    expected=("glTF shadow split | static 50 | dynamic 6 | restored 1",))
    if changes(split, capture("full", *csm), "shadows"):
        raise RuntimeError("Wind shadows differ after restoring static depth")

    motion = capture("motion", "--motion-view", *wind)
    if motion and changes(motion, capture("no-motion", "--motion-view"), "velocity") < 500:
        raise RuntimeError("Missing foliage velocities")
    combo = (*wind, "--probes", "corrected", "--rain", "--droplets", "--tsr", "67", "--ssr-temporal",
             "--motion-blur", "--frames-in-flight")
    if changes(capture("one", *combo, "1"), capture("two", *combo, "2"), "slots"):
        raise RuntimeError("Wind history depends on frame slot")

    original = render(exe, path)
    imported = render(exe, path, variant="-imported", options=("--wind-material", "0"))
    if changes(original, imported, "imported") < 100:
        raise RuntimeError("No wind on the mirrored glTF pair")
    render(exe, path, "Invalid glTF wind material", options=("--wind-material", "99"))
    for option, value in (("strength", "nan"), ("speed", "-1"), ("azimuth", "181")):
        render(exe, path, "Use 84 --wind-" + option, options=("--wind-" + option, value))


def check_droplets(exe, folder):
    path = fixture(folder, "droplets.gltf")
    camera = Path(__file__).resolve().parent / "Benchmark" / "GltfLocalVolume.cam"

    def capture(tag, *args, frame=20, expected=(), meter=None):
        options = ("--open-roof", "--night", "--camera-play", camera, "--fps", "60", *args)
        return render(exe, path, variant="-" + tag, options=options, frame=frame, meshes=2,
                      materials=7, instances=28, expected=expected, meter=meter)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"droplet-diff-{name}.png", 0, 15)["changed"]

    if changes(capture("wet", "--wet"), capture("after", "--wet", "--droplets"), "wet"):
        raise RuntimeError("Lens droplets rendered after rainfall stopped")
    rain = ("--rain", "--probes", "global")
    plain = capture("rain", *rain)
    if changes(plain, capture("zero", *rain, "--drop-density", "0"), "disabled"):
        raise RuntimeError("Zero density altered the camera image")
    lens = capture("lens", *rain, "--droplets", expected=("glTF droplets | density 0.720 | refraction 1.000",))
    covered = changes(plain, lens, "coverage")
    sparse = capture("sparse", *rain, "--drop-density", ".1")
    if not 100 < changes(plain, sparse, "sparse") < covered:
        raise RuntimeError("Droplet coverage did not increase with density")
    if changes(lens, capture("flat", *rain, "--drop-refraction", "0"), "refraction") < 100:
        raise RuntimeError("Lens refraction did not change the scene")

    # Compare against a clean lens at each time to exclude moving world-space streaks.
    later = capture("later", *rain, "--droplets", frame=56)
    clean = capture("clean", *rain, frame=56)
    changes(clean, later, "later")
    if changes(folder / "droplet-diff-coverage.png", folder / "droplet-diff-later.png", "animation") < 100:
        raise RuntimeError("Stationary droplet field")

    preview = (*rain, "--bloom-view")
    if changes(capture("preview", *preview), capture("preview-lens", *preview, "--droplets"), "preview"):
        raise RuntimeError("Lens droplets contaminated a diagnostic view")
    # Metering and temporal history see exactly the same input with either lens.
    automatic = (*rain, "--auto-exposure", "--exposure-trace", "--taa")
    a, b = [], []
    capture("meter", *automatic, meter=a)
    capture("meter-lens", *automatic, "--droplets", meter=b)
    if not a or a != b:
        raise RuntimeError("Droplets changed scene metering or temporal history")

    combo = ("--rain-intensity", ".5", "--drop-density", ".8", "--tsr", "67", "--spin",
             "--dof", "--motion-blur", "--bloom", "--grade", "cinema", "--frames-in-flight")
    one = capture("one", *combo, "1", expected=("| coverage 0.400 |",))
    if changes(one, capture("two", *combo, "2"), "slots"):
        raise RuntimeError("Lens droplets depend on the frame slot")
    render(exe, path, "Use 84 --drop-density", options=("--drop-density", "nan"))
    render(exe, path, "Use 84 --drop-refraction", options=("--drop-refraction", "2.1"))


def check_rain(exe, folder):
    path = fixture(folder, "weather.gltf")
    camera = folder / "terrace.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 -.88 -.39 1.58 -73 -17 0 1\n2 -.88 -.39 1.58 -73 -17 0 0\n")

    def capture(tag, *args, roof=False, frame=16, expected=()):
        options = ("--probe-room" if roof else "--open-roof", "--night", "--camera-play", camera,
                   "--fps", "60", *args)
        return render(exe, path, variant="-" + tag, options=options, frame=frame, meshes=2,
                      materials=7, instances=29 if roof else 28, expected=expected)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"rain-diff-{name}.png", 0, 15)["changed"]

    sky = ("--probes", "global")
    dry = capture("dry", *sky)
    if changes(dry, capture("zero", *sky, "--rain", "--wetness", "0", "--rain-intensity", "0"), "disabled"):
        raise RuntimeError("Zero weather settings changed dry shading")
    wet = capture("wet", *sky, "--wet", expected=("wetness 1.000 | rain 0.000 | drops 0", "atlas 1024x1024 | cached 1"))
    exposed = changes(dry, wet, "film")
    sheltered = changes(capture("roof", *sky, roof=True), capture("covered", *sky, "--wet", roof=True), "roof")
    if exposed < 1000 or sheltered >= exposed * .4:
        raise RuntimeError(f"Unexpected wet coverage under roof {sheltered}, outside {exposed}")
    if changes(wet, capture("direct", *sky, "--wet", "--no-bindless"), "direct"):
        raise RuntimeError("Wet shading changed with the material binding path")

    drops = (*sky, "--rain-intensity", ".7", "--wetness", "0")
    rain = capture("drops", *drops, expected=("wetness 0.000 | rain 0.700 | drops 10000",))
    if changes(dry, rain, "drops") < 100 or changes(rain, capture("later", *drops, frame=24), "animation") < 100:
        raise RuntimeError("Missing or stationary rain streaks")
    combo = ("--rain", "--probes", "corrected", "--local-lights", "mixed", "--spin", "--local-shadows", "1",
             "--ssgi", "--taa", "--volume-density", ".08", "--frames-in-flight")
    atlas = ("atlas 3072x3072 | cached 0",)
    one = capture("one", *combo, "1", expected=atlas)
    two = capture("two", *combo, "2", expected=atlas)
    if changes(one, two, "slots"):
        raise RuntimeError("Rain or shelter depends on the frame slot")
    render(exe, path, "Use 84 --rain-intensity", options=("--rain-intensity", "nan"))
    render(exe, path, "Use 84 --wetness", options=("--wetness", "1.1"))


def check_ssgi(exe, folder):
    path = fixture(folder, "bounce.gltf")
    camera = Path(__file__).resolve().parent / "Benchmark" / "GltfLocalVolume.cam"
    gallery = ("--probe-room", "--probes", "global", "--night", "--local-lights", "off")

    def capture(tag, *args):
        options = (*gallery, "--camera-play", camera, "--fps", "60", *args)
        return render(exe, path, variant="-" + tag, options=options, frame=16,
                      meshes=2, materials=7, instances=29)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"ssgi-diff-{name}.png", 0, 15)["changed"]

    off = capture("off")
    if changes(off, capture("zero", "--ssgi-strength", "0"), "disabled"):
        raise RuntimeError("Zero SSGI strength changed opaque lighting")
    on = capture("on", "--ssgi")
    if changes(off, on, "resolve") < 100:
        raise RuntimeError("No visible SSGI contribution")
    if changes(on, capture("direct", "--ssgi", "--no-bindless"), "bindless"):
        raise RuntimeError("SSGI receiver changed with the material binding path")

    # Isolate diffuse bounce from the panels. The diagnostic excludes the panels' own emission.
    view = ("--ssgi-view", "--emissive-strength")
    bright = capture("bright", *view, "3")
    if changes(bright, capture("dark", *view, "0"), "emission") < 100:
        raise RuntimeError("SSGI did not gather emissive light")
    if changes(bright, capture("small", *view, "3", "--ssgi-radius", ".1"), "radius") < 100:
        raise RuntimeError("SSGI radius did not affect the gather")
    spatial = capture("spatial", *view, "3", "--ssgi-spatial")
    # Keep the same ray rotation so only the accumulated history can change the result.
    if changes(bright, capture("no-history", *view, "3", "--ssgi-history", "0"), "history") < 100:
        raise RuntimeError("SSGI ignored the temporal history weight")

    args = ("--ssgi", "--spin", "--ssgi-history", ".8", "--frames-in-flight")
    if changes(capture("one", *args, "1"), capture("two", *args, "2"), "slots"):
        raise RuntimeError("SSGI history depends on frame slots")
    cut = folder / "ssgi.cam"
    cut.write_text("EugenixCamera 1 84 3\n0 .49 .12 2.7 -100 -4 0 1\n"
                   ".31 -1.10 .18 2.98 -69 1 0 1\n1 -1.10 .18 2.98 -69 1 0 0\n")
    reset = render(exe, path, variant="-cut", options=(*gallery, "--camera-play", cut, "--fps", "60", *view, "3"),
                   frame=19, meshes=2, materials=7, instances=29, ssr_cuts=2)
    if changes(reset, spatial, "cut"):
        raise RuntimeError("SSGI retained history across a camera cut")

    capture("combined", "--ssgi", "--ssr-temporal", "--taa", "--gtao", "--contact-shadows", "--temporal-hiz")
    render(exe, path, "Use --ssgi-view", options=("--ssgi-view", "--gtao-view"))
    render(exe, path, "Use 84 --ssgi-radius", options=("--ssgi-radius", "0"))


def check_night(exe, folder):
    path = fixture(folder, "night.gltf")
    data = json.loads(path.read_text())
    material = data["materials"][0]
    material["emissiveFactor"] = [.8, .5, .25]
    material["emissiveTexture"] = {"index": 0}
    path.write_text(json.dumps(data))
    camera = folder / "lunar.cam"
    camera.write_text("EugenixCamera 1 84 2\n0 0 5 0 -90 11 0 1\n1 0 5 0 -90 11 0 0\n")

    def capture(tag, *args, room=False, expected=()):
        options = ("--night", "--fps", "60", *args)
        if room:
            options += ("--probe-room", "--probes", "corrected")
        return render(exe, path, variant="-" + tag, options=options, meshes=2 if room else 1,
                      materials=7 if room else 1, instances=29 if room else 2,
                      expected=("glTF IBL | night sky | bake 1", *expected))

    def delta(a, b, name):
        return difference(exe, a, b, folder / f"night-diff-{name}.png", 0, 15)

    render(exe, path, "Invalid glTF emissive material index", options=("--emissive-material", "9"))
    sky = ("--camera-play", camera, "--sun-azimuth", "-90", "--sun-elevation", "11")
    moon = delta(capture("moon", *sky), capture("hidden", *sky, "--sky-no-disc"), "moon")
    if not 10 < moon["changed"] < 1000:
        raise RuntimeError(f"Unexpected lunar disc footprint: {moon}")
    no_sky = ("--ibl-no-sky", "--emissive-strength", "0")
    day = render(exe, path, variant="-sun", options=("--physical-sky", *no_sky))
    dark = capture("dark", *no_sky)
    if delta(day, dark, "lighting")["changed"] < 100:
        raise RuntimeError("Moonlight did not change surface lighting")
    if delta(dark, capture("no-disc", *no_sky, "--sky-no-disc"), "disc")["changed"]:
        raise RuntimeError("Camera-only moon entered the lighting integrals")

    gain = ("--emissive-strength", "4", "--emissive-material", "0")
    lit = capture("lit", *gain, "--ibl-no-sky")
    if delta(dark, lit, "emission")["changed"] < 100:
        raise RuntimeError("No emissive texture contribution")
    for option in ("--no-bindless", "--cpu-culling"):
        if delta(lit, capture(option, *gain, "--ibl-no-sky", option), option)["changed"]:
            raise RuntimeError(f"Material selection changed with {option}")

    # The asset strength and the viewer multiplier must each be applied once.
    data["extensionsUsed"] = ["KHR_materials_emissive_strength"]
    material["extensions"] = {"KHR_materials_emissive_strength": {"emissiveStrength": 4}}
    path.write_text(json.dumps(data))
    if delta(lit, capture("asset", "--ibl-no-sky"), "asset")["changed"]:
        raise RuntimeError("glTF emissive strength did not match the viewer multiplier")

    panels = ("--local-lights", "points", "--emissive-strength", "0", "--link-panels")
    linked = capture("linked", *panels, room=True, expected=("| linked 1",))
    unlit = capture("unlit", "--local-lights", "off", "--emissive-strength", "0", room=True)
    if delta(linked, unlit, "linked")["changed"]:
        raise RuntimeError("Linked lights remained on with dark panels")
    for slot in ("5", "6"):
        opts = (*panels, "--emissive-material", slot, "--bloom-view")
        image = capture("panel" + slot, *opts, room=True)
        direct = capture("direct" + slot, *opts, "--no-bindless", room=True)
        if delta(image, direct, "direct" + slot)["changed"]:
            raise RuntimeError("Bindless panel selection mismatch")
        if slot == "5":
            first = image
        elif delta(first, image, "panels")["changed"] < 100:
            raise RuntimeError("Selecting a different emissive panel did not affect bloom")

    combo = ("--clouds", "--local-lights", "mixed", "--volume-local", ".7", "--auto-exposure",
             "--bloom", "--taa", "--ssr-temporal", "--spin", "--frames-in-flight")
    a = capture("one", *combo, "1", room=True)
    b = capture("two", *combo, "2", room=True)
    if delta(a, b, "slots")["changed"]:
        raise RuntimeError("Night lighting depends on frame slot")


def check_local_volume(exe, folder):
    path = fixture(folder, "local-fog.gltf")

    def capture(tag, *args, expected=()):
        options = ("--probe-room", "--volume-density", ".16", "--fps", "60", *args)
        return render(exe, path, meshes=2, instances=29, materials=7, variant="-" + tag,
                      options=options, expected=expected)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"fog-diff-{name}.png", 0, 15)["changed"]

    view = ("--volume-view", "local")
    dark = capture("dark", *view, "--volume-local", "0", expected=("| local 0.00",))
    for mode in ("points", "spots", "mixed"):
        options = (*view, "--local-lights", mode)
        lit = capture(mode, *options, expected=("| local 1.00",))
        clear = capture(mode + "-clear", *options, "--volume-no-shadows")
        if changes(dark, lit, mode) < 100 or changes(lit, clear, mode + "-shadow") < 100:
            raise RuntimeError(f"Missing scattering or volume shadows for {mode}")
        if mode == "mixed":
            disabled = capture("no-atlas", *options, "--local-shadows", "off")
            if changes(clear, disabled, "atlas"):
                raise RuntimeError("Disabling local shadows did not bypass the atlas")
            for tag, args in (("range", ("--volume-range", ".25")),
                              ("phase", ("--volume-anisotropy", "-.3")),
                              ("half", ("--volume-local", ".5"))):
                if changes(lit, capture(tag, *options, *args), tag) < 100:
                    raise RuntimeError(f"Local volume ignored {tag}")

    for tag, args in (("disabled", ("--local-lights", "off")),
                      ("empty", ("--volume-density", "0")),
                      ("zero", ("--local-intensity", "0"))):
        if changes(dark, capture(tag, *view, *args), tag):
            raise RuntimeError(f"Residual local scattering with {args}")

    for channel in ("visibility", "transmittance"):
        options = ("--volume-view", channel)
        if changes(capture(channel, *options), capture(channel + "-lit", *options, "--volume-local", "2"), channel):
            raise RuntimeError(f"Local scattering changed {channel}")

    lights = ("--local-lights", "mixed")
    if changes(capture("off", *lights, "--volume-local", "0"), capture("on", *lights), "scene") < 100:
        raise RuntimeError("Missing local contribution to the HDR composite")
    temporal = (*lights, "--spin", "--taa", "--ssr-temporal", "--csm", "--god-rays")
    one = capture("single", *temporal, "--frames-in-flight", "1")
    two = capture("double", *temporal, "--frames-in-flight", "2")
    if changes(one, two, "slots"):
        raise RuntimeError("Local volumetrics depend on the frame slot")


def check_local_shadows(exe, folder):
    path = fixture(folder, "atlas.gltf")

    def capture(tag, preset, strength, *args, expected=()):
        options = ("--probe-room", "--probes", "corrected", "--local-lights", preset,
                   "--local-shadows", strength, *args)
        return render(exe, path, meshes=2, instances=29, materials=7, variant="-" + tag,
                      options=options, expected=expected)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"atlas-diff-{name}.png", 0, 15)["changed"]

    for mode, faces in (("points", 12), ("spots", 2), ("mixed", 14)):
        off = capture(mode + "-off", mode, "off", expected=("strength 0.000 | faces 0 | draws 0 | cached 0 | builds 0",))
        # One static probe capture and one full camera atlas, then no depth draws.
        on = capture(mode + "-on", mode, "on",
                     expected=(f"strength 1.000 | faces {faces} | draws 0 | cached 1 | builds 2",))
        if changes(off, on, mode) < 100:
            raise RuntimeError(f"No visible local shadows for {mode}")
        if mode == "mixed":
            half = capture("half", mode, ".5")
            if min(changes(off, half, "half-off"), changes(half, on, "half-on")) < 100:
                raise RuntimeError("Local shadow strength did not interpolate visibility")
            if changes(on, capture("direct", mode, "on", "--no-bindless"), "direct"):
                raise RuntimeError("Local shadows changed without bindless materials")

            # The gallery has overlapping edges whose draw order differs on CPU.
            # Compare against this device's unshadowed result, with no fixed tolerance.
            def cpu_delta(reference, strength):
                cpu = capture("cpu-" + strength, mode, strength, "--cpu-culling")
                return difference(exe, reference, cpu, folder / f"cpu-{strength}.png", 0, 15)

            baseline = cpu_delta(off, "off")
            shaded = cpu_delta(on, "on")
            if shaded["changed"] > baseline["changed"] or (
                    shaded["changed"] and shaded["bounds"] != baseline["bounds"]):
                raise RuntimeError(f"New CPU/GPU differences with local shadows: {baseline} -> {shaded}")

    first = capture("spin1", "mixed", "on", "--spin", "--fps", "60", "--frames-in-flight", "1")
    second = capture("spin2", "mixed", "on", "--spin", "--fps", "60", "--frames-in-flight", "2")
    if changes(first, second, "slots"):
        raise RuntimeError("Animated local shadows differ between frame slots")

    # The fixture has zero base alpha. MASK must discard in the depth pass,
    # matching the same fully transparent BLEND mesh excluded from the list.
    path = fixture(folder, "cutout.gltf", mask=True)
    mask = capture("mask", "mixed", "on")
    path = fixture(folder, "clear.gltf", blend=True)
    blend = capture("blend", "mixed", "on")
    if changes(mask, blend, "alpha"):
        raise RuntimeError("Invisible geometry cast a local shadow")


def check_local_lights(exe, folder):
    path = fixture(folder, "local.gltf")

    def capture(tag, *args, **kwargs):
        return render(exe, path, variant="-" + tag, options=args, **kwargs)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"local-diff-{name}.png", 0, 15)["changed"]

    off = capture("default", expected=("glTF local lights | off",))
    zero = capture("zero", "--local-lights", "mixed", "--local-intensity", "0")
    if changes(off, zero, "disabled"):
        raise RuntimeError("Zero local intensity changed the scene")

    # The spot preset skips the first two slots. Its lights must be compacted
    # before the shader encounters the first zero range.
    points = capture("points", "--local-lights", "points")
    spots = capture("spots", "--local-lights", "spots")
    mixed = capture("mixed", "--local-lights", "mixed")
    if min(changes(off, points, "point"), changes(off, spots, "spot"),
           changes(points, mixed, "add-spots"), changes(spots, mixed, "add-points")) < 100:
        raise RuntimeError("Missing point or spot contribution")
    if changes(mixed, capture("half", "--local-intensity", ".5"), "power") < 100:
        raise RuntimeError("Local light multiplier had no effect")
    for option in ("--cpu-culling", "--no-bindless"):
        direct = capture(option, "--local-lights", "mixed", option)
        if changes(mixed, direct, option):
            raise RuntimeError(f"Local lighting changed with {option}")

    # The contact visibility mask depends on depth and the sun, not local lights.
    view = ("--contact-view", "--probe-room")
    room = dict(meshes=2, instances=29, materials=7)
    mask = capture("mask", *view, **room)
    lit_mask = capture("mask-lit", *view, "--local-lights", "mixed", **room)
    if changes(mask, lit_mask, "sun"):
        raise RuntimeError("Local lighting changed the contact shadow mask")

    # Static lights should not invalidate the probes or temporal histories each frame.
    temporal = ("--probe-room", "--probes", "corrected", "--taa", "--ssr-temporal", "--fps", "60")
    first = capture("slot1", *temporal, "--local-lights", "mixed", "--frames-in-flight", "1", **room)
    second = capture("slot2", *temporal, "--local-lights", "mixed", "--frames-in-flight", "2", **room)
    if changes(first, second, "slots"):
        raise RuntimeError("Local lights differ between frame slots")


def check_parallax(exe, folder):
    path = fixture(folder, "relief.gltf")
    data = json.loads(path.read_text())
    # One shared image drives four channels, including emission. The depth
    # override must leave both the cache and original material data intact.
    material = data["materials"][0]
    material["pbrMetallicRoughness"]["metallicRoughnessTexture"] = {"index": 0}
    material["emissiveTexture"] = {"index": 0}
    material["emissiveFactor"] = [.4, .4, .4]
    material["occlusionTexture"] = {"index": 0}
    path.write_text(json.dumps(data))
    depth = ("--pom-depth", "color stripe.png", "--pom-material", "0")

    def capture(tag, *args, **kwargs):
        return render(exe, path, variant="-" + tag, options=args, **kwargs)

    def changes(a, b, name):
        return difference(exe, a, b, folder / f"pom-{name}.png", 0, 15)["changed"]

    reference = capture("reference")
    flat = capture("flat", *depth, "--pom", "0")
    if changes(reference, flat, "disabled"):
        raise RuntimeError("Zero POM depth changed the original glTF material")
    hit = capture("hit", *depth, "--pom", ".08", expected=("glTF POM | file | material 0 | depth 0.0800",))
    if changes(flat, hit, "depth") < 100:
        raise RuntimeError("No UV displacement on a material without normals")
    for option in ("--cpu-culling", "--no-bindless"):
        if changes(hit, capture(option, *depth, "--pom", ".08", option), option):
            raise RuntimeError(f"POM changed with {option}")

    capture("bad-index", "--pom-depth", "color stripe.png", "--pom-material", "23",
            error="Invalid glTF POM material index")
    capture("missing", "--pom-depth", "missing.png", error="Cannot decode image")

    # A non-square depth map must not silently rescale metallic/roughness.
    def write_map(name, pixel):
        rows = [b"\0" + b"".join(bytes(pixel(x, y)) for x in range(64)) for y in range(32)]
        image = (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", struct.pack(">2I5B", 64, 32, 8, 6, 0, 0, 0))
                 + png_chunk(b"IDAT", zlib.compress(b"".join(rows))) + png_chunk(b"IEND", b""))
        (folder / name).write_bytes(image)

    write_map("height.png", lambda x, y: (255 if x % 8 < 4 else 0, 0, 0, 255))
    capture("mismatch", "--pom-depth", "height.png", error="POM depth must match")
    # Constant RGB isolates MASK coverage. Neither the ray hit nor the Hi-Z
    # prepass may move a hole. Also exercise the white properties fallback.
    write_map("color stripe.png", lambda x, y: (204, 65, 27, 255 if x % 8 < 4 else 0))
    material.clear()
    material.update(alphaMode="MASK", alphaCutoff=.6, pbrMetallicRoughness={"baseColorTexture": {"index": 0}})
    path.write_text(json.dumps(data))
    mask = capture("mask")
    masked = capture("masked", "--pom-depth", "height.png", "--hiz", "--pom-shadows", "off",
                     expected=("depth 0.0250 | self-shadow 0.000",))
    if changes(mask, masked, "coverage"):
        raise RuntimeError("POM changed cutout coverage or disagreed with Hi-Z")

    # The grooves run along V. A light travelling parallel to them cannot
    # hit the adjacent ridge. Across them, strength must scale the darkening.
    material["alphaMode"] = "OPAQUE"
    material["pbrMetallicRoughness"]["metallicFactor"] = 0
    path.write_text(json.dumps(data))
    grooves = ("--pom-depth", "height.png", "--pom", ".08", "--sun-elevation", "25")
    across = (*grooves, "--sun-azimuth", "140")
    along = (*grooves, "--sun-azimuth", "90")
    lit = capture("lit", *across, "--pom-shadows", "off")
    half = capture("half", *across, "--pom-shadows", ".5", expected=("self-shadow 0.500",))
    shadow = capture("shadow", *across, expected=("self-shadow 1.000",))
    medium = difference(exe, lit, half, folder / "half-diff.png", 0, 15)
    full = difference(exe, lit, shadow, folder / "full-diff.png", 0, 15)
    if full["changed"] < 100 or not 0 < medium["mae"] < full["mae"]:
        raise RuntimeError(f"Incorrect parallax self-shadow strength: {medium}, {full}")
    for option in ("--cpu-culling", "--no-bindless"):
        direct = capture("shadow" + option, *across, "--pom-shadows", "on", option)
        if changes(shadow, direct, "shadow" + option):
            raise RuntimeError(f"Parallax self-shadows changed with {option}")
    parallel = capture("parallel", *along, "--pom-shadows", "0")
    if changes(parallel, capture("parallel-on", *along, "--pom-shadows", "1"), "parallel"):
        raise RuntimeError("Parallel light should not shadow the grooves")

    # Same normal map and camera at both depths, including local probe captures.
    room = dict(meshes=3, instances=29, materials=7, expected=("glTF POM | tiles | material 2",))
    normal = capture("normal", "--pom", "0", "--probes", "corrected", **room)
    tiles = capture("tiles", "--pom", ".03", "--probes", "corrected", "--pom-shadows", "off", **room)
    if changes(normal, tiles, "gallery") < 1000:
        raise RuntimeError("Missing parallax relief in the gallery")
    shaded = capture("shaded", "--pom", ".03", "--probes", "corrected", **room)
    if changes(tiles, shaded, "self-shadow") < 100:
        raise RuntimeError("Missing parallax self-shadows in the gallery")


def check_filtering(exe, folder):
    path = fixture(folder, "filter.gltf")
    data = json.loads(path.read_text())
    geometry = folder / "geometry.bin"
    positions = geometry.read_bytes()[:36]
    side = 128
    # Red and blue lines run along the heavily minified U axis. An isotropic
    # footprint averages them away even though V still resolves the pattern.
    rows = [b"\0" + bytes((235, 60, 32, 255) if y % 4 < 2 else (35, 75, 235, 255)) * side
            for y in range(side)]

    def stripes(rows):
        image = (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", struct.pack(">2I5B", side, side, 8, 6, 0, 0, 0))
                 + png_chunk(b"IDAT", zlib.compress(b"".join(rows))) + png_chunk(b"IEND", b""))
        (folder / "color stripe.png").write_bytes(image)

    stripes(rows)
    filters = []

    def capture(tag, *args, expected=()):
        return render(exe, path, variant="-" + tag, options=args, expected=expected, filtering=filters)

    def compare(a, b, name):
        return difference(exe, a, b, folder / f"filter-diff-{name}.png", 0, 15)

    geometry.write_bytes(positions + struct.pack("<6f", 0, 0, 20, 0, 10, 2))
    linear = capture("linear", "--anisotropy", "1", expected=("glTF filtering | AF 1x requested 1",))
    default = capture("default", expected=("requested 4 | bias auto effective 0.0000",))
    explicit = capture("explicit", "--anisotropy", "4", "--mip-bias", "0")
    if compare(default, explicit, "defaults")["changed"]:
        raise RuntimeError("Automatic bias changed the native resolution")
    for option in ("--no-bindless", "--cpu-culling"):
        if compare(default, capture(option, option), option)["changed"]:
            raise RuntimeError(f"Material filtering changed with {option}")

    # Clamp-to-edge needs the same AF as repeat, without wrapping out-of-range UVs.
    data["samplers"] = [{"wrapS": 33071, "wrapT": 33071}]
    data["textures"][0]["sampler"] = 0
    path.write_text(json.dumps(data))
    clamped = capture("clamp")
    if compare(default, clamped, "wrap")["changed"] < 100:
        raise RuntimeError("AF lost the glTF addressing mode")
    ordinary = capture("ordinary", "--no-bindless")
    if compare(clamped, ordinary, "clamp")["changed"]:
        raise RuntimeError("Clamp filtering differs between texture table and ordinary descriptors")
    clamp_linear = capture("clamp-linear", "--anisotropy", "1")
    repeat_delta = compare(linear, default, "repeat-af")["changed"]
    clamp_delta = compare(clamp_linear, clamped, "clamp-af")["changed"]
    print(f"AF changed pixels | repeat {repeat_delta} | clamp {clamp_delta}", flush=True)
    if filters[1] > 1 and min(repeat_delta, clamp_delta) < 100:
        raise RuntimeError("AF did not resolve stripes in both addressing modes")
    if filters[1] == 1 and (repeat_delta or clamp_delta):
        raise RuntimeError("Unsupported AF did not fall back to trilinear filtering")

    # A shorter U footprint puts the LOD transition inside the manual bias range.
    data["textures"][0].pop("sampler")
    path.write_text(json.dumps(data))
    geometry.write_bytes(positions + struct.pack("<6f", 0, 0, 3, 0, 1.5, 2))
    opts = ("--anisotropy", "1", "--tsr", "67", "--fps", "60")
    fine = capture("fine", *opts, "--mip-bias", "-1")
    soft = capture("soft", *opts, "--mip-bias", "1")
    if compare(fine, soft, "bias")["changed"] < 100:
        raise RuntimeError("Missing camera texture bias")
    auto = capture("auto", *opts, "--mip-bias", "auto")
    if not compare(auto, soft, "auto")["changed"]:
        raise RuntimeError("TSR did not apply the automatic bias")

    # Changing the colour bias must not move holes in a MASK primitive.
    # A constant RGB isolates the cutoff in the camera and depth-only paths.
    stripes([b"\0" + bytes((235, 60, 32, 255 if y % 4 < 2 else 0)) * side for y in range(side)])
    data["materials"][0].update(alphaMode="MASK", alphaCutoff=.6)
    data["materials"][0]["pbrMetallicRoughness"]["baseColorFactor"][3] = 1
    path.write_text(json.dumps(data))
    mask = capture("mask", "--mip-bias", "-1")
    depth = capture("depth", "--hiz", "--mip-bias", "1")
    if compare(mask, depth, "coverage")["changed"]:
        raise RuntimeError("Camera bias changed alpha coverage or disagreed with Hi-Z")


def check_specular(exe, folder):
    path = fixture(folder, "specular.gltf")
    data = json.loads(path.read_text())
    material = data["materials"][0]
    material["pbrMetallicRoughness"].update(baseColorFactor=[1, 1, 1, 1], metallicFactor=.7, roughnessFactor=.14)

    def capture(tag, *args, mode="filtered"):
        path.write_text(json.dumps(data))
        return render(exe, path, variant="-" + tag, options=args, expected=(f"glTF specular AA {mode}",))

    def compare(a, b, name):
        return difference(exe, a, b, folder / f"specular-diff-{name}.png", 0, 15)

    # Without a normal texture, both modes use only geometric derivatives.
    plain = capture("plain")
    if compare(plain, capture("classic", "--specular-aa", "classic", mode="classic"), "plain")["changed"]:
        raise RuntimeError("Filtering changed a material without a normal map")

    def normal_texture(pair):
        side = 64
        row = bytes(pair) * (side // 2)
        image = (b"\x89PNG\r\n\x1a\n" + png_chunk(b"IHDR", struct.pack(">2I5B", side, side, 8, 6, 0, 0, 0))
                 + png_chunk(b"IDAT", zlib.compress((b"\0" + row) * side)) + png_chunk(b"IEND", b""))
        (folder / "color stripe.png").write_bytes(image)

    # Linear normals and sRGB albedo share a source. A flat map with an
    # imperfect blue channel must not introduce artificial roughness.
    material["normalTexture"] = {"index": 0}
    normal_texture([128, 128, 240, 255] * 2)
    flat = capture("flat-classic", "--specular-aa", "classic", mode="classic")
    if compare(flat, capture("flat-filtered"), "flat")["peak"] > 1:
        raise RuntimeError("Constant normal length error was mistaken for variance")

    # Opposite slopes have the same averaged direction in every mip above LOD0.
    # The second moment must survive mip generation independently of direction.
    normal_texture([204, 128, 230, 0, 51, 128, 230, 0])
    geometry = folder / "geometry.bin"
    original = geometry.read_bytes()
    geometry.write_bytes(original[:36] + struct.pack("<6f", 0, 0, 64, 0, 32, 64))
    classic = capture("mip-classic", "--specular-aa", "classic", mode="classic")
    filtered = capture("mip-filtered")
    delta = compare(classic, filtered, "mip")
    print(f"Normal mip variance | changed pixels {delta['changed']}", flush=True)
    if delta["changed"] < 100:
        raise RuntimeError("Missing normal variance in minified glossy material")
    for option in ("--no-bindless", "--cpu-culling"):
        explicit = capture(option, "--specular-aa", "filtered", option)
        if compare(filtered, explicit, option)["changed"]:
            raise RuntimeError(f"Filtered normals changed with {option}")

    material["normalTexture"]["scale"] = 0
    disabled = capture("zero")
    del material["normalTexture"]
    if compare(disabled, capture("none"), "zero")["changed"]:
        raise RuntimeError("A zero normal scale still changes the material")

    # At close range the texture has visible gradients. Both filtering stages
    # should now produce distinct images even without temporal anti-aliasing.
    geometry.write_bytes(original)
    material["normalTexture"] = {"index": 0}
    off = capture("near-off", "--specular-aa", "off", mode="off")
    classic = capture("near-classic", "--specular-aa", "classic", mode="classic")
    if compare(off, classic, "derivatives")["changed"] < 100:
        raise RuntimeError("Missing derivative-based specular AA")
    if compare(classic, capture("near-filtered"), "taps")["changed"] < 100:
        raise RuntimeError("Missing normal filtering on magnified surfaces")


def check_stability(exe, folder):
    path = mixed_fixture(folder)
    camera = folder / "turn.cam"
    # Reverse the pan at frame 18 without a cut. The first frame in the new
    # direction must still use history, but less than the old filter.
    camera.write_text("EugenixCamera 1 84 3\n0 -.54 .13 2.12 -79 -4 0 1\n"
                      ".3 -.54 .13 2.12 -76 -4 0 0\n1 -.54 .13 2.12 -83 -4 0 0\n")

    def capture(tag, *args):
        options = ("--fps", "60", "--camera-play", camera, "--probe-room", "--spin", "--taa-weights", *args)
        enabled = "off" not in args
        return render(exe, path, variant="-stability-" + tag, options=options,
                      expected=(f"| stability {int(enabled)}",), meshes=4, materials=8, instances=30, frame=19)

    def compare(a, b, name):
        return difference(exe, a, b, folder / f"stability-{name}.png", 0, 15)

    black = capture("zero", "--taa-history", "0")
    for mode, args in (("taa", ()), ("tsr", ("--tsr", "67"))):
        old = capture(mode + "-old", *args, "--taa-stability", "off")
        new = capture(mode + "-new", *args)
        before = compare(black, old, mode + "-before")["mae"]
        after = compare(black, new, mode + "-after")["mae"]
        print(f"{mode} reversal | mean weight (0..255) {before:.3f} -> {after:.3f}", flush=True)
        if not 0 < after < before:
            raise RuntimeError("Unexpected history contribution after reversing direction")
        single = capture(mode + "-single", *args, "--taa-stability", "on", "--frames-in-flight", "1")
        if compare(new, single, mode + "-slots")["changed"]:
            raise RuntimeError("Velocity history depends on frame slots")

    disabled = capture("disabled", "--taa-anti-ghost", "0")
    baseline = capture("baseline", "--taa-anti-ghost", "0", "--taa-stability", "off")
    if compare(disabled, baseline, "disabled")["changed"]:
        raise RuntimeError("Stability changed history at zero anti-ghosting strength")

    # After an abrupt stop, compare the first stationary frame to a later
    # frame with the same jitter phase. The object and camera are now still.
    camera.write_text("EugenixCamera 1 84 3\n0 -.54 .13 2.12 -79 -4 0 1\n"
                      ".3 -.54 .13 2.12 -76 -4 0 0\n2 -.54 .13 2.12 -76 -4 0 0\n")

    def stopped(tag, mode, frame):
        options = ("--fps", "60", "--camera-play", camera, "--probe-room", "--tsr", "67", "--taa-stability", mode)
        return render(exe, path, variant="-stop-" + tag, options=options,
                      meshes=4, materials=8, instances=30, frame=frame)

    reference = stopped("settled", "on", 67)
    before = compare(reference, stopped("old", "off", 19), "stop-old")["mae"]
    after = compare(reference, stopped("new", "on", 19), "stop-new")["mae"]
    print(f"TSR stop | distance to settled image {before:.4f} -> {after:.4f}", flush=True)
    if not 0 < after < before:
        raise RuntimeError("TSR did not converge faster after a camera stop")


def check_drs(exe, folder):
    path = mixed_fixture(folder)
    camera = Path(__file__).parent / "Benchmark" / "GltfExposure.cam"
    levels = (100, 85, 75, 67)
    for slots, fps, effect in ((1, 30, "GTAO"), (2, 360, "GTAO"), (2, 360, "SSGI")):
        options = ("--rain", "--droplets", "--ssgi") if effect == "SSGI" else ("--gtao",)
        # Hardware speeds vary. Verify the decisions against the submitted frames
        # rather than requiring a particular GPU to exceed the budget.
        process = subprocess.run(
            [exe, "84", "--scene", path.name, "--probe-room", "--spin", *options, "--temporal-hiz",
             "--dof", "--motion-blur", "--camera-play", camera, "--fps", "60", "--no-ui", "--frames", "124",
             "--frames-in-flight", str(slots), "--drs", str(fps), "--drs-trace"],
            cwd=folder, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, timeout=40)
        log = process.stdout.decode(errors="replace")
        if process.returncode or any(token in log for token in ("VUID-", "SYNC-HAZARD", "ERROR VALIDATION")):
            raise RuntimeError(log[-3000:])
        display = re.search(rf"glTF DRS \| target {fps} FPS \| budget \S+ ms \| display (\d+)x(\d+)", log)
        if not display or log.count("glTF TAA | history reset") != 1 or "Halton 16" not in log:
            raise RuntimeError(f"Missing DRS or invalid display history: {log[-1500:]}")
        width, height = map(int, display.groups())
        lens = re.findall(r"glTF droplets [^\n]* display (\d+x\d+)", log)
        if lens != ([f"{width}x{height}"] if "--droplets" in options else []):
            raise RuntimeError("DRS changed the display-space droplet target")
        trace = re.findall(r"glTF DRS frame (\d+) \| scale (\d+)% \| GPU (\S+) ms \| next (\d+)%", log)
        if len(trace) != 124 - slots:
            raise RuntimeError(f"Wrong number of completed DRS frames: {len(trace)}")
        for i, (frame, scale, gpu, decision) in enumerate(trace):
            expected = 100 if i < slots else int(trace[i - slots][3])
            if int(frame) != i + 1 or int(scale) != expected or int(decision) not in levels:
                raise RuntimeError(f"GPU timing assigned to the wrong scale at frame {frame}")
            previous = 100 if not i else int(trace[i - 1][3])
            if int(decision) != previous and (float(gpu) <= 0 or int(scale) != previous or
                                              abs(levels.index(previous) - levels.index(int(decision))) != 1):
                raise RuntimeError(f"Invalid DRS transition at frame {frame}")
        counts = " ".join(str(sum(int(row[1]) == level for row in trace[:120])) for level in levels)
        if f"glTF DRS | frames 100/85/75/67 {counts} |" not in log:
            raise RuntimeError("Incorrect per-scale counters")
        if all(float(row[2]) > 1.05 * 1000 / fps for row in trace) and trace[-1][1] != "67":
            raise RuntimeError("Sustained overload did not reach minimum resolution")
        switches = re.findall(r"glTF DRS \| scale (\d+)% \| raster (\d+)x(\d+) \| (\w+) \| history (\d+)", log)
        filters = re.findall(r"bias auto effective (\S+) \| raster (\d+)x(\d+)", log)
        sizes = [(width, height)] + [(int(w), int(h)) for _, w, h, _, _ in switches]
        if [(int(w), int(h)) for _, w, h in filters] != sizes:
            raise RuntimeError("DRS filtering does not follow raster changes")
        for bias, w, h in filters:
            if abs(float(bias) - .25 * math.log2(int(w) * int(h) / (width * height))) > .0001:
                raise RuntimeError("Incorrect DRS material LOD bias")
        visited = {100}
        for scale, w, h, action, history in switches:
            level, index = int(scale), int(history)
            if (int(w), int(h)) != ((width * level + 50) // 100, (height * level + 50) // 100):
                raise RuntimeError("Incorrect raster extent after a DRS switch")
            if action != ("reuse" if level in visited else "allocate") or not slots <= index < 124:
                raise RuntimeError("DRS lost cached targets or reset its history")
            if int(trace[index - slots][3]) != level:
                raise RuntimeError("DRS history does not match the submission timeline")
            visited.add(level)
        if log.count(f"glTF temporal {effect} | history reset") != len(switches) + 1:
            raise RuntimeError("Incorrect raster history invalidation")
        print(f"DRS {fps} FPS | {effect} | slots {slots} | first 120 frames {counts} | switches {len(switches)}", flush=True)


def check_tsr(exe, folder):
    path = mixed_fixture(folder)
    camera = Path(__file__).parent / "Benchmark" / "GltfFocus.cam"

    def capture(tag, *args, track=camera, cuts=1, expected=(), frame=18):
        options = ("--fps", "60", "--camera-play", track, "--probe-room", *args)
        return render(exe, path, variant="-tsr-" + tag, options=options, expected=expected,
                      meshes=4, materials=8, instances=30, frame=frame, ssr_cuts=cuts)

    def compare(a, b, name):
        return difference(exe, a, b, folder / f"tsr-{name}.png", 0, 15)

    opts = ("--spin", "--physical-sky", "--lens-effects", "--grade", "cinema")
    native = capture("taa", *opts, "--taa")
    if compare(native, capture("native", *opts, "--tsr", "100"), "native")["changed"]:
        raise RuntimeError("TSR 100 changed native TAA")
    for scale in (85, 75, 67):
        scaled = capture(str(scale), *opts, "--tsr", str(scale))
        delta = compare(native, scaled, str(scale))
        width, height = delta["width"], delta["height"]
        if not 0 < delta["mae"] < 12:
            raise RuntimeError(f"Unexpected TSR {scale}% reconstruction error: {delta}")
        print(f"TSR {scale}% at {width}x{height}, mean absolute error {delta['mae']:.3f}", flush=True)

    # Export velocity and receiver depth on the display grid in the same resolve.
    lens = (*opts, "--tsr", "67", "--dof", "--motion-blur")
    tiles = f"tiles {(width + 7) // 8}x{(height + 7) // 8} | neighbors {(width + 3) // 4}x{(height + 3) // 4}"
    combined = capture("lens", *lens, "--frames-in-flight", "2", expected=("glTF DOF |", tiles))
    single = capture("single", *lens, "--temporal-hiz", "--frames-in-flight", "1")
    if not compare(scaled, combined, "lens")["changed"] or compare(combined, single, "slots")["changed"]:
        raise RuntimeError("Missing TSR lens effects or inconsistent frame slots")

    # A stationary camera must not see the 16-phase jitter as object motion.
    static = capture("steady", "--tsr", "75", "--blur-view", "velocity")
    black = capture("zero", "--tsr", "75", "--blur-view", "velocity", "--shutter-angle", "0")
    if compare(static, black, "jitter")["changed"]:
        raise RuntimeError("TSR jitter produced motion blur")

    cut = folder / "tsr.cam"
    cut.write_text("EugenixCamera 1 84 3\n0 -.47 .15 2.67 -80 -4 0 1\n"
                   ".31 .49 .12 2.7 -100 -4 0 1\n1 .49 .12 2.7 -100 -4 0 0\n")
    weights = ("--tsr", "67", "--taa-weights")
    warm = capture("warm", *weights, track=cut, frame=16)
    reset = capture("reset", *weights, track=cut, frame=19, cuts=2)
    if not compare(warm, black, "warm")["changed"] or compare(reset, black, "reset")["changed"]:
        raise RuntimeError("TSR did not accumulate history or retained history across a cut")


def check_mixed(exe, folder):
    path = mixed_fixture(folder)
    cpu = render(exe, path, variant="-cpu", meshes=3, materials=2, instances=3,
                 options=("--cpu-culling",), expected=("camera 3/3 | shadow 2/2",))
    gpu = render(exe, path, variant="-gpu", meshes=3, materials=2, instances=3, commands=2,
                 options=("--hiz",), multi_draw="camera 2/3 | shadow 1/2")
    if difference(exe, cpu, gpu, folder / "mixed-diff.png", 0, 15)["changed"]:
        raise RuntimeError("Transparent tail or multi-draw differs from CPU")
    temporal = render(exe, path, variant="-temporal", meshes=3, materials=2, instances=3, commands=2,
                      options=("--temporal-hiz",), hiz=("camera 3/3 | shadow 1/2",))
    if difference(exe, cpu, temporal, folder / "mixed-temporal-diff.png", 0, 15)["changed"]:
        raise RuntimeError("Transparent tail after late rendering differs from CPU")

    options = ("--grid", "--spin", "--temporal-hiz")
    redraw = render(exe, path, variant="-redraw", meshes=3, materials=2, instances=3, options=options)
    split = render(exe, path, variant="-split", meshes=3, materials=2, instances=3,
                   options=(*options, "--shadow-split"),
                   expected=("glTF shadow split | static 16 | dynamic 2 | restored 1",))
    if difference(exe, redraw, split, folder / "mixed-split-diff.png", 0, 15)["changed"]:
        raise RuntimeError("Transparent tail differs with split shadow casters")


if __name__ == "__main__":
    exe = Path(sys.argv[1]).resolve()
    with tempfile.TemporaryDirectory(prefix="Scene loader ") as tmp:
        folder = Path(tmp)
        os.environ["EUGENIX_VK_PIPELINE_CACHE_DIR"] = tmp
        if sys.argv[2:] in (["--water"], ["--water-optics"], ["--planar-water"], ["--adaptive-reflections"],
                           ["--reflection-reprojection"], ["--water-lighting"], ["--underwater"],
                           ["--underwater-captures"], ["--water-pacing"], ["--water-resolution"],
                           ["--water-particles"], ["--water-shafts"], ["--waterline"], ["--water-exit"],
                           ["--water-impacts"], ["--boat-wakes"], ["--buoyancy"], ["--water-current"], ["--boat-steering"],
                           ["--boat-collisions"], ["--engine-effects"]):
            check_water(exe, folder, sys.argv[2])
            sys.exit(0)
        if sys.argv[2:] in (["--boat-lookahead"], ["--boat-adaptive"]):
            check_boat_lookahead(exe, folder, adaptive=sys.argv[2] == "--boat-adaptive")
            sys.exit(0)
        if sys.argv[2:] in (["--boat-reservations"], ["--boat-scheduling"], ["--boat-turns"],
                           ["--boat-radius"], ["--boat-debug"], ["--boat-pursuit"], ["--boat-predictive"], ["--boat-wave"],
                           ["--boat-current-guard"], ["--boat-recovery"]):
            check_boat_reservations(exe, folder, sys.argv[2])
            sys.exit(0)
        if sys.argv[2:] == ["--boat-network"]:
            check_boat_network(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-channel"]:
            check_boat_channel(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-colregs"]:
            check_boat_colregs(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-traffic"]:
            check_boat_traffic(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-docking"]:
            check_boat_docking(exe, folder)
            sys.exit(0)
        if sys.argv[2:] in (["--boat-pathfinding"], ["--boat-hybrid"]):
            check_boat_pathfinding(exe, folder, hybrid=sys.argv[2] == "--boat-hybrid")
            sys.exit(0)
        if sys.argv[2:] == ["--boat-avoidance"]:
            check_boat_avoidance(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-autopilot"]:
            check_boat_autopilot(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-route"]:
            check_boat_route(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-radar"]:
            check_boat_radar(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-hud"]:
            check_boat_hud(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--boat-camera"]:
            check_boat_camera(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--biomes"]:
            check_biomes(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--forest"]:
            check_forest(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--terrain-horizon"]:
            check_terrain_horizon(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--terrain-stream"]:
            check_terrain_stream(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--impostors"]:
            check_impostors(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--grove"]:
            check_grove(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--terrain-maps"]:
            check_terrain_maps(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--terrain"]:
            check_terrain(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--grass"]:
            check_grass(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--foliage"]:
            check_foliage(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--wind"]:
            check_wind(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--droplets"]:
            check_droplets(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--rain"]:
            check_rain(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--ssgi"]:
            check_ssgi(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--night"]:
            check_night(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--local-volume"]:
            check_local_volume(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--local-shadows"]:
            check_local_shadows(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--local-lights"]:
            check_local_lights(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--parallax"]:
            check_parallax(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--filtering"]:
            check_filtering(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--specular"]:
            check_specular(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--stability"]:
            check_stability(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--drs"]:
            check_drs(exe, folder)
            sys.exit(0)
        if sys.argv[2:] == ["--tsr"]:
            check_tsr(exe, folder)
            sys.exit(0)
        external = render(exe, fixture(folder, "nested.gltf"))
        check_instancing(exe, folder / "nested.gltf")
        check_culling(exe, folder)
        check_mixed(exe, folder)
        check_ibl(exe, folder)
        check_probes(exe, folder)
        check_ssr(exe, folder)
        check_taa(exe, folder)
        check_gtao(exe, folder)
        check_contacts(exe, folder)
        check_volume(exe, folder)
        check_physical_sky(exe, folder)
        check_clouds(exe, folder)
        check_god_rays(exe, folder)
        check_exposure(exe, folder)
        check_bloom(exe, folder)
        check_grading(exe, folder)
        check_focus(exe, folder)
        check_motion_blur(exe, folder)
        check_bindless(exe, folder)
        check_occlusion(exe, folder)
        check_lod(exe, folder)
        check_lod_transitions(exe, folder)
        check_shadow_lod(exe, folder)
        check_shadow_cache(exe, folder)
        check_split_shadows(exe, folder)
        check_cascades(exe, folder)
        check_pcss(exe, folder)
        embedded = render(exe, fixture(folder, "flat.glb", embedded=True))
        masked = render(exe, fixture(folder, "masked.gltf", mask=True))
        delta = difference(exe, external, embedded, folder / "delta.png", 0, 15)
        if delta["changed"]:
            raise RuntimeError(f"Node transforms or embedded image differ: {delta}")
        visible = difference(exe, masked, external, folder / "visible.png", 0, 15)
        if (visible["changed"] < 1000 or not visible["bounds"] or
                not visible["bounds"][0] < visible["width"] // 2 < visible["bounds"][2]):
            raise RuntimeError(f"No visible geometry: {visible}")
        print("glTF and GLB match", visible, flush=True)
        # Fully transparent BLEND must leave exactly the same background as a rejected mask.
        blended = render(exe, fixture(folder, "blend.gltf", blend=True),
                         expected=("glTF draws | camera 2/2 | shadow 0/0",))
        if difference(exe, masked, blended, folder / "alpha.png", 0, 15)["changed"]:
            raise RuntimeError("BLEND changed the background at zero alpha")
        front = render(exe, layers(folder, False), meshes=2)
        back = render(exe, layers(folder, True), meshes=2)
        if difference(exe, front, back, folder / "order.png", 0, 15)["changed"]:
            raise RuntimeError("Transparent layers depend on traversal order")
        if difference(exe, front, masked, folder / "coverage.png", 0, 15)["changed"] < 1000:
            raise RuntimeError("Transparent layers are invisible")
        (folder / "color stripe.png").unlink()
        render(exe, folder / "nested.gltf", "Cannot decode image")
