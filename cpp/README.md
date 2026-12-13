# LOD Terrain Rendering: standalone C++ folder

This folder is a self-contained copy of the C++ project: the same viewer, with
every feature (Chunked LOD, CPU ROAM, GPU ROAM, frustum and occlusion culling,
the control panel, debug views and the benchmark). It has its own `src/`,
`shaders/`, `assets/` and `external/` libraries, so it needs nothing outside
this folder.

## Build and run

```text
cmake -S . -B build
cmake --build build --config Release
build/Release/LODTerrain.exe                                  1025 development map
build/Release/LODTerrain.exe assets/heightmaps/demo_2049.png  2049 demonstration map
```

Controls: WASD to move, E and Q to go up and down (Shift for 4x speed), the
mouse to look around, Esc to quit.

## Benchmark

Open the Benchmark header in the panel and press *Run benchmark*. The CSV files
go to `bench_results/`, and `python src/bench/plot_results.py` prints the
tables and draws the charts.

The runs in `bench_1025/` and `bench_2049/` were made from this folder on the
NVIDIA T1200 laptop on mains power; every frame rate is within 5 % of the
report's Table 5.

## Documents

`docs/` holds the report (`REPORT.md` and the Word version) and the slides as a
PowerPoint file.
