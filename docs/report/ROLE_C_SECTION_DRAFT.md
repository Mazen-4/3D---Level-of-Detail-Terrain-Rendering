# Report draft: Culling, Evaluation and Results (Role C)

> **How to use this draft.** This is Role C's section of the final report (plan Section 5,
> "Report section: Culling, results and charts"), written as report text ready to paste into the
> team document. It follows the same layout as Role A's draft. Before submitting:
> - renumber sections and figures to match the full report;
> - Section 6 (ROAM on the GPU) is an extra experiment beyond the plan. Agree with Role B whether it
>   goes here or in the ROAM vs Chunked comparison;
> - the numbers in the appendix are for Role A's Section 6 and Role B's comparison, which still
>   hold placeholder figures.
>
> All screenshots are in [`screenshots/`](screenshots/) and all charts in [`figures/`](figures/).

---

## 1. Overview

Level of detail decides **how many** triangles each part of the terrain gets. Culling decides
**which parts are drawn at all**. Both work on whole chunks (128 × 128 quads) and only look at each
chunk's axis-aligned bounding box, never at its triangles, so their cost depends on the number of
chunks (64 on the 1025 map, 256 on the 2049 map), not on the number of triangles.

Each frame, culling runs **before** the LOD update:

1. start with every chunk;
2. **frustum culling** removes chunks outside the camera's view (Section 2);
3. **occlusion culling** removes chunks that the GPU reported as hidden behind terrain (Section 3);
4. the active LOD method refines and draws only what is left.

Role C also built the control panel and debug views used to show and verify every feature
(Section 4), and the benchmark that produced every number in this report (Section 5).

## 2. Frustum culling

### 2.1 Planes from the view-projection matrix

The six planes of the view frustum (left, right, bottom, top, near, far) are taken directly from the
combined matrix M = P × V, where P is the projection matrix and V the view matrix (Gribb and
Hartmann, 2001). With rᵢ the rows of M:

```text
left   = r₃ + r₀        right = r₃ − r₀
bottom = r₃ + r₁        top   = r₃ − r₁
near   = r₃ + r₂        far   = r₃ − r₂
```

Each plane (a, b, c, d) is then divided by |(a, b, c)|, so that n · x + d is the signed distance of a
point x from the plane, with n = (a, b, c) pointing into the frustum. A point is inside the frustum
when n · x + d ≥ 0 for all six planes. (GLM stores matrices column by column, so row i is read as
`m[0][i], m[1][i], m[2][i], m[3][i]`.)

### 2.2 Box test

For a chunk box [min, max] and one plane, the only corner that matters is the one furthest along the
plane's normal, the **positive vertex** p:

```text
pᵢ = maxᵢ  if nᵢ ≥ 0,   else minᵢ        (i = x, y, z)
```

If n · p + d < 0, even that corner is behind the plane, so the whole box is outside and the chunk is
culled. A box is kept if its positive vertex is inside all six planes. The test is conservative: a
box near a corner of the frustum can pass every plane while lying outside, so a few invisible chunks
are drawn, but a visible chunk is never removed.

The cost is at most 6 dot products per chunk: 1,536 per frame on the 2049 map, too small to measure.

### 2.3 Effect

Over the benchmark flights (Section 5), frustum culling removes on average **28.6 of 64 chunks** on
the 1025 map and **152 of 256** on the 2049 map. It cuts the triangles drawn by 45 % and 59 % and
raises the frame rate by 36 % and 65 % respectively (Table 2). It helps more on the large map
because the camera sees a smaller fraction of it.

**Figure C.1** ([`screenshots/10_frustum_debug.png`](screenshots/10_frustum_debug.png)): culling
frozen at the start view and seen from above. Green boxes are kept, grey boxes are culled, and the
yellow lines are the frozen frustum.

## 3. Occlusion culling

### 3.1 Hardware occlusion queries

Some chunks are inside the frustum but hidden behind a ridge. We let the GPU find them with
occlusion queries (`GL_ANY_SAMPLES_PASSED`): after the terrain has been drawn, each chunk's bounding
box is drawn inside a query with colour and depth writes turned off, but the depth test on. The query
answers whether **any** pixel of the box would have passed the depth test. If none did, the box is
completely behind terrain that is already in the depth buffer, and so is every triangle of the chunk.

```text
hidden(chunk) = (samples passed = 0)  and  camera not inside the chunk's box
```

A box around the camera is cut by the near plane and can report 0 samples even though the camera is
standing on that chunk, so a chunk is always treated as visible when the camera is inside its box
(enlarged by twice the near-plane distance).

### 3.2 Never waiting for the GPU

Reading a query result immediately would make the CPU wait for the GPU to finish the frame, which
would cost more than culling saves. The plan was to read each result one frame later. This did not
work: the driver queues several frames, so a result was almost never ready one frame later, and
"not ready" had been treated as visible. Occlusion culling therefore hid **nothing**. We found this
with the freeze-culling view (Section 4.2) and confirmed it with a CPU line-of-sight check, which
found 17 hidden chunks from a test position where the GPU method reported 0.

The fix keeps, for every chunk, its **latest available answer**:

1. at the start of the query pass, read every result that is ready (`GL_QUERY_RESULT_AVAILABLE`),
   without ever waiting for one that is not;
2. a chunk gets a new query only when its previous one has been answered;
3. the culling step uses each chunk's latest answer.

After the fix, the GPU method and the CPU check agree on exactly the same 17 hidden chunks. The
trade-off is latency: a chunk that comes into view can be drawn a few frames late. At the frame rates
measured here (over 1,000 FPS for every Chunked LOD configuration) that is a few milliseconds and we
did not see it in use; at 60 FPS it could show as a brief gap at the edge of a ridge.

### 3.3 Two interactions with the debug views

- **Freeze culling.** While the culling camera is frozen, the depth buffer comes from the moving view
  camera, so new answers would be wrong for the frozen one. No queries are issued while frozen; the
  answers from the moment of freezing are kept.
- **Wireframe.** In wireframe mode the depth buffer only holds thin lines, so boxes behind a mountain
  are seen through the gaps and nothing is hidden (on the 2049 map, 1 to 2 chunks instead of 33 from
  the start view).
  When wireframe and occlusion are both on, the terrain is now drawn a second time just before the
  queries, filled but writing depth only. The picture does not change, and wireframe hides the same
  chunks as normal shading (62 in the canyon view instead of 2).

### 3.4 Effect

Occlusion culling depends heavily on the terrain. On the 1025 map, which has few tall ridges, it hides
on average **2.3** extra chunks (at most 14, in 54 % of frames) and gains about 1 % in frame rate. On
the 2049 map, whose flight goes through a canyon, it hides **32** chunks on average (at most 117, in
94 % of frames), removing a further 31 % of the triangles and raising the frame rate by 14 % on top
of frustum culling (Table 2).

**Figure C.2** ([`screenshots/11_occlusion_debug.png`](screenshots/11_occlusion_debug.png)): culling
frozen low in the canyon and seen from above. Only the strip of terrain visible from the canyon floor
is drawn; the boxes of the hidden chunks are dark grey.

## 4. Control panel and debug views

### 4.1 Control panel

The panel (Dear ImGui) shows live statistics: FPS and frame time, triangles and draw calls, LOD
update time, and the number of chunks culled by the frustum and by occlusion. Below them it has every
control from the project brief, grouped under collapsible headers:

- **Level of Detail:** Chunked LOD, ROAM, or ROAM (GPU); Enable LOD (off = brute-force baseline);
  LOD Distance; Max Triangles per chunk; Height Scale (rebuilds the terrain).
- **Culling:** Frustum Culling, Occlusion Culling, Freeze Culling.
- **Debug Views:** Wireframe, LOD colours, V-Sync.
- **Benchmark:** record or stop a camera path, run or stop the benchmark, with its progress.

Every control has a tooltip explaining what it does and how it affects the picture, so the program
can be explored without this report.

### 4.2 Freeze culling and the debug lines

Freeze culling stops updating a separate **culling camera**, so the user can fly away from it and see
what was culled. While frozen, the program draws, as lines on top of the scene:

- every chunk's bounding box, coloured by what happened to it: **green** drawn, **grey** removed by
  frustum culling, **dark grey** removed by occlusion culling;
- the frozen **frustum** in yellow, with its far plane pulled in to the size of the terrain so it
  stays on screen.

The colours are computed with the same tests as the frame loop, so the picture always matches what
was really drawn. This view is how both occlusion bugs above were found.

## 5. Evaluation

### 5.1 Method

Every configuration is measured on **the same recorded camera flight**, so the runs are comparable:

1. **Record:** the benchmark saves the camera's position, yaw and pitch every frame to
   `assets/bench/camera_path_<map>.csv`, one file per heightmap. For reproducibility, the two flights
   used here were generated by a script rather than flown by hand: a 1,201-frame flight over the
   1025 map (overview, low behind a ridge, across a valley, up to a corner) and a 1,441-frame flight
   over the 2049 map (overview, then low along the river valley and through the canyon, then up over
   the mountains). Both stay at least 15 units above the ground.
2. **Replay:** "Run benchmark" replays the flight once per configuration, with V-Sync off and culling
   unfrozen, after 30 warm-up frames that are not recorded. The user's settings are restored at the
   end.
3. **Record per frame:** frame time, FPS, triangles, draw calls, chunks frustum-culled, chunks
   occluded, and the time spent in the LOD method's `update()`. One CSV file per configuration.
4. **Analyse:** `src/bench/plot_results.py` prints averages and worst-1 % frame times (the mean of the
   slowest 1 % of frames) and draws the charts.

| Run | LOD method | Frustum | Occlusion | Shows |
|---|---|---|---|---|
| 1 | off (brute force) | ✗ | ✗ | baseline |
| 2 | off | ✓ | ✗ | frustum culling alone |
| 3 | off | ✓ | ✓ | extra gain from occlusion |
| 4 | Chunked | ✗ | ✗ | LOD alone |
| 5 | Chunked | ✓ | ✓ | full system, Chunked |
| 6 | ROAM | ✓ | ✓ | full system, ROAM |
| 7 | ROAM on the GPU | ✓ | ✓ | full system, GPU ROAM (Section 6) |

*Table 1: benchmark configurations (plan Section 7, plus run 7).*

All runs: NVIDIA T1200 laptop GPU, OpenGL 3.3 Core, Windows 11, 1600 × 900 window, LOD Distance
2.5, Height Scale 200, **on mains power**. On battery the GPU driver capped the frame rate at
48–85 FPS, which hid most differences, so those runs were discarded.

### 5.2 Results

| Run | 1025: avg ms | worst 1 % | FPS | triangles | 2049: avg ms | worst 1 % | FPS | triangles |
|---|---|---|---|---|---|---|---|---|
| 1 Brute force | 0.96 | 10.51 | 1,039 | 2,097,152 | 2.06 | 3.34 | 486 | 8,388,608 |
| 2 + Frustum | 0.71 | 2.29 | 1,417 | 1,161,149 | 1.25 | 4.02 | 802 | 3,405,666 |
| 3 + Frustum + occlusion | 0.70 | 2.33 | 1,431 | 1,085,027 | 1.10 | 3.98 | 911 | 2,349,745 |
| 4 Chunked LOD only | 0.64 | 2.38 | 1,561 | 1,017,794 | 0.83 | 4.04 | 1,203 | 1,425,154 |
| 5 **Chunked LOD, full** | **0.57** | 2.32 | **1,742** | 440,774 | **0.70** | 3.80 | **1,423** | 466,706 |
| 6 ROAM, full | 15.65 | 23.74 | 64 | 177,574 | 6.02 | 15.61 | 166 | 64,589 |
| 7 ROAM on the GPU, full | 2.28 | 3.99 | 438 | 170,235 | 2.07 | 3.01 | 482 | 87,832 |

*Table 2: averages over the whole flight. Chunks culled on average: frustum 28.6 / 64 (1025) and
152 / 256 (2049); occlusion a further 2.3 and 32. Draw calls: 64 or 256 for brute force, 33 and 72
for full Chunked LOD, 1 for both ROAMs. LOD update time: 0.00 ms for Chunked LOD, 3.59 / 1.38 ms for
ROAM, 1.86 / 1.62 ms for GPU ROAM.*

![Average FPS per configuration, 1025 map](figures/1025_fps_bar.png)

*Figure C.3: average FPS per configuration on the 1025 map ([`figures/2049_fps_bar.png`](figures/2049_fps_bar.png) for the 2049 map).*

![Triangles per frame along the flight, 2049 map](figures/2049_triangles_line.png)

*Figure C.4: triangles per frame along the 2049 flight. Brute force is flat at 8.39 M; the full
Chunked system stays between about 0.25 M and 0.75 M; both ROAMs stay lower still.*

![Frame time split into LOD update and the rest, 1025 map](figures/1025_cpu_vs_rest.png)

*Figure C.5: where the frame time goes, 1025 map. For CPU ROAM most of the time is outside
`update()`: collecting every leaf triangle and uploading the whole mesh in `draw()`.*

### 5.3 Discussion

- **Every technique reduces the work, and they combine.** On the 2049 map, frustum culling removes
  59 % of the triangles, occlusion a further 31 % of what is left, and Chunked LOD reduces the rest
  to **466,706 triangles: 18× fewer than brute force**, at **2.9× the frame rate**. On the 1025 map the
  full system draws 4.8× fewer triangles at 1.7× the frame rate.
- **The gains grow with the terrain.** Brute force scales with the whole map (4× the triangles from
  1025 to 2049), while the full Chunked system scales with what is near and visible: it draws almost
  the same number of triangles on both maps (441 k and 467 k).
- **Frame rate does not follow triangle count one to one.** At under 1 ms per frame, fixed costs
  (the control panel, buffer swap, occlusion queries, draw-call overhead) are a large part of each
  frame, so 4.8× fewer triangles gives 1.7× the frame rate, not 4.8×.
- **Occlusion culling is terrain-dependent.** It is almost free when nothing is hidden (1025 map) and
  worth 14 % when the camera is low between ridges (2049 map). It never made a run slower.
- **ROAM draws the fewest triangles but is the slowest.** CPU ROAM rebuilds its mesh every frame:
  3.6 ms to split, and about 12 ms more to collect and upload 178 k triangles. On a modern GPU,
  drawing 2.5× more triangles (Chunked LOD) is far cheaper than deciding which ones to skip on the
  CPU. Moving ROAM to the GPU (Section 6) closes most, but not all, of the gap.
- **Worst-case frames** are steady (2–4 ms) for every configuration except CPU ROAM (16–24 ms),
  whose cost depends on how much rough terrain is near the camera.
- **Run-to-run variation.** An earlier run of the same benchmark on the 1025 map, before Section 6 was
  added, gave the same triangle counts, frame rates about 6 % lower for runs 1–5 (for example 1,630
  instead of 1,742 FPS for the full Chunked system) and 9 % higher for CPU ROAM (70 instead of
  64 FPS). Differences smaller than about 10 % should not be read as real.

## 6. Experiment: ROAM on the GPU

The results above show that CPU ROAM is limited by the CPU, not by triangles. As an experiment we
moved its splitting to the GPU, keeping OpenGL 3.3 (no tessellation or compute shaders):

1. **CPU:** each frame, upload only the 2 root triangles of every visible chunk (24 bytes each).
2. **GPU, about 14 passes:** draw the triangle list as points through a geometry shader that either
   keeps each triangle or splits it in two at the middle of its long edge. Transform feedback writes
   the result into a second buffer, which feeds the next pass. The loop stops when a pass splits
   nothing.
3. **GPU, 1 draw call:** a second geometry shader turns each stored triangle into a real one, reading
   heights and normals from textures, and Role A's terrain fragment shader colours it.

The CPU version avoids cracks by forcing the neighbour across a split edge to split too, which needs
neighbour links that a GPU pass cannot follow. Instead, the split rule is made **nested** (Lindstrom
and Pascucci, 2001). For every grid point M (the middle of some long edge), the error e(M) and a
radius r(M) are computed once at load time, from the finest level up:

```text
e(M) = max( |h(M) − (h(L) + h(R)) / 2| ,  e(C) for every child C )
r(M) = max( |M − C| + r(C)  for every child C )
split if  e(M) > t × (distance(camera, M) − r(M))
```

where L and R are the ends of the long edge and the children C are the middle points of the two
halves. Because e never decreases and r never shrinks going up the hierarchy, whenever a vertex is
used, every vertex it depends on is used too, so each triangle can decide on its own and the mesh
stays watertight. We checked this by reading back three GPU meshes (20 k, 33 k and 72 k triangles) and
searching them for T-junctions (a vertex lying on another triangle's edge, which is where a crack
opens): **none were found**. The same check finds the T-junction in a deliberately broken mesh.

The constant in t was tuned so that both ROAMs draw about the same number of triangles on the 1025
flight (170 k against 178 k). Results (Table 2, runs 6 and 7):

| | 1025, CPU | 1025, GPU | 2049, CPU | 2049, GPU |
|---|---|---|---|---|
| Triangles | 178 k | 170 k | 65 k | 88 k |
| Splitting per frame | 3.6 ms | 1.9 ms | 1.4 ms | 1.6 ms |
| Average frame | 15.7 ms (64 FPS) | 2.3 ms (438 FPS) | 6.0 ms (166 FPS) | 2.1 ms (482 FPS) |
| Worst 1 % | 23.7 ms | 4.0 ms | 15.6 ms | 3.0 ms |

*Table 3: CPU vs GPU ROAM.*

GPU ROAM is about **7× faster on the 1025 map and 3× on the 2049 map**, with much steadier frames.
The splitting itself is not much quicker, because each pass has to wait for the previous pass's
triangle count before it can start. The gain comes from the mesh never leaving the GPU. Chunked LOD
remains the fastest method overall (1,742 FPS against 438 on the 1025 map).

## 7. Limitations and future work

- **Late answers.** A chunk that comes into view behind a ridge is drawn a few frames late. Faster
  feedback, or conservatively drawing chunks near the edge of an occluder, would hide this.
- **No front-to-back order.** The plan suggested drawing near chunks first so they fill the depth
  buffer early. We draw in chunk order. Since the queries run after the whole terrain is drawn this
  does not change the answers, but sorting would let the GPU skip more hidden pixels while drawing.
- **Coarse occludees.** A whole chunk is drawn if any part of its box is visible. Smaller boxes
  (e.g. 4 per chunk), a hierarchical Z-buffer, or precomputed visibility (Zhang et al., 2021) would
  hide more.
- **Benchmark scope.** One machine, one run per configuration, two scripted flights. Repeating each
  run and reporting the spread would make small differences (under about 10 %) meaningful.
- **GPU ROAM.** Each pass waits for the previous pass's count. OpenGL 4's `glDrawTransformFeedback`
  or indirect draws would remove the waits, and tessellation shaders or concurrent binary trees
  (Dupuy, 2020) would move the whole refinement onto the GPU.

## References

- Gribb, G. and Hartmann, K. (2001). *Fast Extraction of Viewing Frustum Planes from the
  World-View-Projection Matrix.*
- Bittner, J., Wimmer, M., Piringer, H. and Purgathofer, W. (2004). *Coherent Hierarchical Culling:
  Hardware Occlusion Queries Made Useful.* Eurographics.
- Lindstrom, P. and Pascucci, V. (2001). *Visualization of Large Terrains Made Easy.* IEEE Visualization.
- Duchaineau, M. et al. (1997). *ROAMing Terrain: Real-time Optimally Adapting Meshes.* IEEE Visualization.
- Dupuy, J. (2020). *Concurrent Binary Trees (with application to longest edge bisection).*
  Proceedings of the ACM on Computer Graphics and Interactive Techniques.
- Zhang, L., Wang, P., Huang, C., Ai, B. and Feng, W. (2021). A method of optimizing terrain rendering
  using digital terrain analysis. *ISPRS International Journal of Geo-Information*, 10(10), 666.
  https://doi.org/10.3390/ijgi10100666

## Appendix: numbers for the other sections

**For Role A, Section 6** (replaces the preliminary table): runs 1 and 5 of Table 2.
Brute force 2,097,152 triangles, 0.96 ms (1,039 FPS) on the 1025 map and 8,388,608 triangles,
2.06 ms (486 FPS) on the 2049 map; full Chunked system 440,774 triangles, 0.57 ms (1,742 FPS) and
466,706 triangles, 0.70 ms (1,423 FPS). Chunked LOD alone (run 4): 1,017,794 and 1,425,154 triangles.
LOD update time is below 0.01 ms in every Chunked run.

**For Role B, ROAM vs Chunked:** runs 5 and 6 of Table 2 and Figure C.5. ROAM's split constant was
tuned to 0.005 by measurement (1.0 never splits, as the largest error-to-distance ratio on the map
is about 0.09; 0.01 gives about 22 k triangles; 0.0025 about 400–500 k).

## Figure checklist

| Figure | File |
|---|---|
| C.1 Frozen frustum, culled boxes | `screenshots/10_frustum_debug.png` |
| C.2 Occlusion from the canyon | `screenshots/11_occlusion_debug.png` |
| C.3 FPS per configuration | `figures/1025_fps_bar.png`, `figures/2049_fps_bar.png` |
| C.4 Triangles along the flight | `figures/2049_triangles_line.png` (`1025_` also available) |
| C.5 Where the frame time goes | `figures/1025_cpu_vs_rest.png` (`2049_` also available) |
| Optional: brute force vs full system | `screenshots/04_brute_force_wireframe.png`, `01_overview.png` |
| Optional: CPU vs GPU ROAM | `screenshots/07_valley_roam_wireframe.png` |
