"""Check volumetric scattering, transmission and the zero-density limit on Bistro."""

from pathlib import Path
import sys
import tempfile

sys.dont_write_bytecode = True
from BistroCapture import capture_frames, pixels
from PerformanceTuning import environment


def capture(exe, folder, mode, haze):
    env = environment("performance", lighting="pbr", dof="off", volumetrics=mode, aa="fxaa")
    env["EUGENIX_BISTRO_HAZE"] = str(haze)
    capture_frames(exe, folder, env, (44,), 55)
    w, h, data = pixels(folder, 44)
    if len(data) != 3 * w * h:
        raise RuntimeError(f"Incomplete {mode} capture")
    return data


def main():
    with tempfile.TemporaryDirectory(prefix="BistroVolumes") as tmp:
        def shot(mode, haze):
            return capture(sys.argv[1], Path(tmp) / f"{mode}-{haze}", mode, haze)

        # The unjittered warm-up camera sees near geometry, distant facades and the sky.
        clear = shot("transmittance", 0)
        normal = shot("transmittance", 1)
        dense = shot("transmittance", 2)
        empty = shot("scatter", 0)
        scatter = shot("scatter", 1)

    if not all(len(data) == len(clear) for data in (normal, dense, empty, scatter)):
        raise RuntimeError("Incompatible capture sizes")
    if min(clear) < 254 or max(empty) > 1:
        raise RuntimeError("Vacuum should have unit transmission and no scattering")
    if normal[0::3] != normal[1::3] or normal[0::3] != normal[2::3]:
        raise RuntimeError("Expected achromatic transmission")
    # FXAA can select different neighbours near silhouettes. Compare whole-frame
    # averages to avoid depending on the swapchain transfer function or one pixel.
    means = [sum(image) / len(image) for image in (clear, normal, dense)]
    if not (means[0] > means[1] > means[2] and max(normal) - min(normal) > 8):
        raise RuntimeError(f"Expected depth-dependent attenuation with density, got {means}")
    if max(scatter) - min(scatter) <= 8 or scatter[0::3] == scatter[2::3]:
        raise RuntimeError("Expected spatially varying, coloured in-scattering")
    print("Mean transmission by density", means, "scattering range", min(scatter), max(scatter))


if __name__ == "__main__":
    main()
