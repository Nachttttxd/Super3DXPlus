"""Summarise a player's perf.log (and log.txt beside it, if there is one): the device, the settings that matter for the frame
rate, and each race's frames in 10 s blocks, for reading an issue's logs quickly.

    python tools/perf_summary.py <perf.log> [log.txt]

Each race block shows how many frames missed their vsync, how many ran more than one step (the game catching up), the
longest draw, and the GPU samples in it (the render's own time, then how long the GPU took after it). The frame rate's
governor steps (render_hq level) are listed where they happened.
"""
import re
import sys


def device(log_path):
    out = []
    try:
        text = open(log_path, encoding="utf-8", errors="replace").read()
    except OSError:
        return out
    for pat, label in ((r"vkgl on (.+?) \(Vulkan", "GPU"), (r"swapchain (\d+ x \d+)", "screen"), (r"render_hq: (\d+x\d+) in (\w+)", "3D target"),
                       (r"render_hq: dynamic resolution (\w+)", "DYNAMIC RESOLUTION"), (r"render_hq: frame rate steps ([^\n]+)", "steps"),
                       (r"render_flare: ([^,\n]+)", "NEON GLOW"), (r"render_hq: (\d+x MSAA[^\n]*)", "AA")):
        m = re.search(pat, text)
        if m:
            out.append("%s: %s" % (label, " ".join(g.strip() for g in m.groups())))
    return out


def main(perf_path, log_path=None):
    for line in device(log_path) if log_path else []:
        print(line)
    race = None
    gpu = []
    for line in open(perf_path, encoding="utf-8", errors="replace"):
        line = line.rstrip("\n")
        m = re.match(r"-+ race, course (\d+), zone (\d+).*\((.+)\)$", line)
        if m:
            race = m.group(0)
            print("\nrace: course %s, %s (%s)" % (m.group(1), "night" if m.group(2) == "1" else "day", m.group(3)))
            print("   at   slow  steps  max draw  GPU samples (render + GPU, ms)")
            gpu = []
            continue
        if race is None:
            continue
        m = re.match(r"\s*([\d.]+)s gpu sample: render ([\d.]+) ms, then the GPU ([\d.]+) ms", line)
        if m:
            gpu.append("%.0f+%.0f" % (float(m.group(2)), float(m.group(3))))
            continue
        m = re.match(r"\s*([\d.]+)s render_hq level (\d+)", line)
        if m:
            print("  %5.0fs  governor: level %s" % (float(m.group(1)), m.group(2)))
            continue
        m = re.match(r"\s*([\d.]+)s 600 frames: (\d+) slow, (\d+) not one step, max phys [\d.]+ ms, max draw ([\d.]+) ms", line)
        if m:
            print("  %5.0fs %5s %6s %8.1f   %s" % (float(m.group(1)), m.group(2), m.group(3), float(m.group(4)), " ".join(gpu)))
            gpu = []
            continue
        if line.startswith("menu screen"):
            race = None


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2] if len(sys.argv) > 2 else None)
