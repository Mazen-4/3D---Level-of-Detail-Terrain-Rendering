"""
plot_results.py  -  Owner: Role C

Reads the benchmark CSV files and makes the charts for the report (plan Section 7):
  * fps_bar.png          average FPS for runs 1-7 (worst-1% frame time printed too)
  * triangles_line.png   triangles per frame along the camera path (brute force vs Chunked vs ROAM)
  * cpu_vs_rest.png      LOD update (CPU) vs the rest of the frame, for Chunked and ROAM
                         (for ROAM the rest includes draw(): building + uploading its mesh)

Usage:  python src/bench/plot_results.py [bench_results/]
Needs:  pip install matplotlib
"""
import csv
import sys
from pathlib import Path

import matplotlib
matplotlib.use("Agg")   # write PNG files, no window needed
import matplotlib.pyplot as plt

RUNS = [
    ("1_brute_force",       "Brute force"),
    ("2_frustum",           "Frustum"),
    ("3_frustum_occlusion", "Frustum +\nocclusion"),
    ("4_chunked_lod",       "LOD only"),
    ("5_chunked_full",      "Chunked\n(full)"),
    ("6_roam_full",         "ROAM\n(full)"),
    ("7_roam_gpu_full",     "ROAM GPU\n(full)"),
]


def read_run(folder, name):
    """Returns {column: [values]} for one run's CSV, or None if it's missing."""
    path = folder / f"{name}.csv"
    if not path.exists():
        print(f"missing {path}, skipped")
        return None
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    return {key: [float(r[key]) for r in rows] for key in rows[0]}


def mean(values):
    return sum(values) / len(values)


def worst_1_percent(frame_ms):
    """Average of the slowest 1% of frames (at least one frame)."""
    slowest = sorted(frame_ms, reverse=True)
    count = max(1, len(slowest) // 100)
    return mean(slowest[:count])


def plot_fps(runs, out):
    labels = [label for name, label in RUNS if runs.get(name)]
    # FPS from the average frame time (more exact than averaging the smoothed FPS column).
    fps = [1000.0 / mean(runs[name]["frameMs"]) for name, _ in RUNS if runs.get(name)]
    plt.figure(figsize=(9, 5))
    bars = plt.bar(labels, fps, color="#4C78A8")
    plt.bar_label(bars, fmt="%.0f")
    plt.ylabel("Average FPS")
    plt.title("Average FPS per configuration (same camera path, V-Sync off)")
    plt.tight_layout()
    plt.savefig(out / "fps_bar.png", dpi=150)
    plt.close()


def plot_triangles(runs, out):
    plt.figure(figsize=(9, 5))
    for name, label in [("1_brute_force", "Brute force"), ("5_chunked_full", "Chunked"), ("6_roam_full", "ROAM"),
                        ("7_roam_gpu_full", "ROAM GPU")]:
        if runs.get(name):
            plt.plot(runs[name]["frame"], runs[name]["triangles"], label=label)
    plt.xlabel("Frame along the camera path")
    plt.ylabel("Triangles drawn")
    plt.title("Triangles per frame")
    plt.legend()
    plt.tight_layout()
    plt.savefig(out / "triangles_line.png", dpi=150)
    plt.close()


def plot_cpu_vs_rest(runs, out):
    names = [(n, l) for n, l in [("5_chunked_full", "Chunked"), ("6_roam_full", "ROAM"),
                                    ("7_roam_gpu_full", "ROAM GPU")] if runs.get(n)]
    if not names:
        return
    labels = [label for _, label in names]
    lod = [mean(runs[n]["lodUpdateMs"]) for n, _ in names]
    rest = [mean(runs[n]["frameMs"]) - l for (n, _), l in zip(names, lod)]
    plt.figure(figsize=(6, 5))
    plt.bar(labels, lod, label="LOD update (for ROAM GPU: waiting on its GPU passes)", color="#E45756")
    plt.bar(labels, rest, bottom=lod, label="Rest of frame (draw, incl. ROAM mesh upload)", color="#4C78A8")
    plt.ylabel("Average ms per frame")
    plt.title("Where the frame time goes")
    plt.legend()
    plt.tight_layout()
    plt.savefig(out / "cpu_vs_rest.png", dpi=150)
    plt.close()


def print_table(runs):
    print(f"{'run':<22}{'avg ms':>8}{'worst 1% ms':>13}{'avg FPS':>9}{'avg tris':>11}{'lod ms':>8}")
    for name, _ in RUNS:
        r = runs.get(name)
        if r:
            avg_ms = mean(r["frameMs"])
            print(f"{name:<22}{avg_ms:>8.2f}{worst_1_percent(r['frameMs']):>13.2f}"
                  f"{1000.0 / avg_ms:>9.0f}{mean(r['triangles']):>11.0f}{mean(r['lodUpdateMs']):>8.2f}")


def main():
    folder = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[2] / "bench_results"
    runs = {name: read_run(folder, name) for name, _ in RUNS}
    if not any(runs.values()):
        sys.exit(f"no benchmark CSVs found in {folder}")
    print_table(runs)
    plot_fps(runs, folder)
    plot_triangles(runs, folder)
    plot_cpu_vs_rest(runs, folder)
    print(f"charts written to {folder}")


if __name__ == "__main__":
    main()
