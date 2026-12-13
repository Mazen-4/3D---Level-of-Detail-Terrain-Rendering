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

| File | What it is |
|---|---|
| [docs/DEMO.md](docs/DEMO.md) | Steps for the live demonstration, one part per role |
| [docs/REPORT.md](docs/REPORT.md) | The project report, with its figures in `docs/figures/` and `docs/screenshots/` |
| `docs/LOD Terrain Rendering - Report.docx` | The same report as a Word file |
| `docs/LOD Terrain Rendering.pptx` | The slides, with speaker notes (each slide is one picture) |

## Team

| Role | Member | Areas |
|---|---|---|
| A: Engine and Chunked LOD | Mazen Ismail Mahmoud (246063) | rendering pipeline, camera, shaders, Chunked LOD, shading |
| B: Terrain data and ROAM | Marwan Ismail Mahmoud (246069) | heightmap loading, terrain grid and chunks, ROAM, ROAM vs Chunked |
| C: Culling, UI and evaluation | Abdelaziz Ahmed Elbadawy Diab (244847) | frustum and occlusion culling, control panel, debug views, benchmark, results |
