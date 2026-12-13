# Level of Detail Terrain Rendering

**Chunked LOD and ROAM, with frustum and occlusion culling, in OpenGL 3.3**

CS427 Computer Graphics, project report

| Role | Member | Areas |
|---|---|---|
| A: Engine and Chunked LOD | Mazen Ismail Mahmoud (246063) | rendering pipeline, camera, shaders, Chunked LOD, shading |
| B: Terrain data and ROAM | Marwan Ismail Mahmoud (246069) | heightmap loading, terrain grid and chunks, ROAM, ROAM vs Chunked |
| C: Culling, UI and evaluation | Abdelaziz Ahmed Elbadawy Diab (244847) | frustum and occlusion culling, control panel, debug views, benchmark, results |

---

## Abstract

A 2049 × 2049 heightmap drawn at full resolution is 8.4 million triangles every frame, most of them
off screen, hidden behind hills, or too far away to see. We built a real-time terrain viewer in
C++ and OpenGL 3.3 that draws far less without a visible loss of quality. Two level-of-detail
methods are implemented side by side behind one interface: **Chunked LOD**, which picks one of four
precomputed meshes per chunk by distance, and **ROAM**, which rebuilds an adaptive triangle mesh
every frame where the ground is rough. Two culling methods remove whole chunks before either LOD
method runs: **frustum culling** with planes extracted from the view-projection matrix, and
**occlusion culling** with hardware occlusion queries. A control panel switches every feature live,
debug views show what each one does, and a benchmark replays one recorded camera flight in seven
configurations. On the 2049 map the full Chunked system draws **18× fewer triangles** than brute
force at **2.9× the frame rate**. ROAM draws the fewest triangles but is the slowest, because it
works on the CPU; moving its splitting to the GPU, still within OpenGL 3.3, makes it **3 to 7×
faster**, while Chunked LOD remains the fastest method overall.

## Contents

1. Introduction
2. Background and related work
3. System overview
4. Terrain data (Role B)
5. Chunked LOD (Role A)
6. ROAM (Role B)
7. ROAM on the GPU (experiment)
8. Culling (Role C)
9. Shading, control panel and debug views (Roles A and C)
10. Evaluation (Role C)
11. ROAM vs Chunked LOD (Role B)
12. Limitations and future work
13. Conclusion
14. References

Appendix A: building and running the program

Appendix B: figures and data files

---

## 1. Introduction

Terrain is one of the largest objects a real-time renderer has to draw. A heightmap is a regular
grid of heights, and turning every sample into a vertex gives a mesh whose triangle count grows with
the square of the map's side: 2.1 million triangles for a 1025 × 1025 map and 8.4 million for a
2049 × 2049 one. Most of those triangles do not contribute to the picture. They are outside the
camera's view, behind a closer hill, or so far away that they cover less than a pixel.

The project brief asked for a terrain viewer that avoids that work, with:

- at least one level-of-detail (LOD) method, so that distant terrain uses fewer triangles;
- frustum culling and occlusion culling, so that invisible terrain is not drawn at all;
- a control panel with Enable LOD, Frustum Culling, Occlusion Culling, LOD Distance, Max Triangles
  and Height Scale controls, and live statistics;
- an evaluation showing what each technique gains.

Our contributions:

1. two LOD methods behind one interface, switchable at runtime: Chunked LOD (Section 5) and
   split-only ROAM (Section 6);
2. frustum culling and occlusion culling at chunk granularity (Section 8), including a scheme that
   never makes the CPU wait for an occlusion result;
3. a control panel with tooltips and debug views (wireframe, LOD colours, freeze culling with box and
   frustum lines) that make every technique visible (Section 9);
4. a benchmark that replays one recorded camera flight in seven configurations and writes one CSV row
   per frame, plus the charts and analysis in Sections 10 and 11;
5. an experiment that runs ROAM's splitting on the GPU with geometry shaders and transform feedback,
   crack-free without neighbour links (Section 7).

## 2. Background and related work

**Discrete LOD.** The terrain is cut into blocks, and each block has a few precomputed versions at
decreasing resolution. *Geometrical mipmapping* (de Boer, 2000) and *Chunked LOD* (Ulrich, 2002) are
the classic examples: the CPU only chooses a version per block, and the GPU draws large static
buffers. The cost is that neighbouring blocks at different levels leave cracks that must be hidden,
and that a block changes level all at once ("popping").

**Continuous LOD.** *ROAM* (Duchaineau et al., 1997) refines a binary triangle tree so that every
triangle's error, seen from the camera, stays below a threshold. It places triangles exactly where
the terrain needs them, but the refinement runs on the CPU and the mesh must be sent to the GPU
again whenever it changes. Lindstrom and Pascucci (2001) showed that with *nested* error and radius
values the same kind of refinement can be decided for every vertex independently, without the
neighbour bookkeeping that ROAM needs to avoid cracks.

**GPU refinement.** Modern methods move refinement onto the GPU. Fu, Yang and Chen (2021) refine
terrain patches with hardware tessellation, using distance, screen-space error and height variance
to set tessellation levels. Zhang et al. (2021) also use tessellation, take terrain roughness from
digital terrain analysis as an LOD factor, and precompute a *potentially visible patch set* for each
region of camera positions to cull hidden terrain. Dupuy (2020) introduced *concurrent binary trees*,
which let one GPU thread per leaf split or merge longest-edge bisection triangles in parallel and
produce crack-free adaptive terrain entirely on the GPU. Cornel et al. (2023) maintain a watertight,
incrementally refined triangulation of large heightfields with compute shaders. Li (2023) builds a
hierarchical LOD for terrain models reconstructed from real elevation and LiDAR data. Dalei,
Venkataramanan and Panigrahi (2022) survey LOD techniques for real-time terrain rendering.

**Culling.** View-frustum planes can be read directly from the view-projection matrix (Gribb and
Hartmann, 2001). Hardware occlusion queries report how many pixels of a test object would pass the
depth test; Bittner et al. (2004) showed how to use them without stalling the CPU by exploiting
frame-to-frame coherence.

**Our choices.** The project had to be built and explained by three students in OpenGL 3.3, so we
implemented the simple, classic version of each idea: Chunked LOD with four levels and skirts,
split-only ROAM rebuilt from scratch every frame, plane-based frustum culling and per-chunk occlusion
queries. Tessellation shaders, compute shaders, merge queues, geomorphing and precomputed visibility
were left out on purpose and are discussed as future work. The GPU ROAM experiment (Section 7) shows
how far the ROAM idea can be moved onto the GPU without leaving OpenGL 3.3.

## 3. System overview

### 3.1 Technology

The viewer is a C++17 application on **OpenGL 3.3 Core**, with small libraries for everything outside
the scope of the project: GLFW (window and input), GLAD (OpenGL function loading), GLM (vectors and
matrices), Dear ImGui (control panel) and stb_image (PNG loading). The main renderer uses only vertex
and fragment shaders; the GPU ROAM experiment adds geometry shaders. It builds with CMake; the
README gives steps for Windows, Linux and macOS, and all results here were measured on Windows.

### 3.2 The frame

The program has two phases. **At start-up** the heightmap becomes a terrain grid of heights and
normals, cut into square chunks, and each LOD method builds its data once (Chunked LOD: GPU buffers;
ROAM: variance trees and neighbour links). **Every frame** then runs the same sequence:

1. update the fly camera from the keyboard and mouse (WASD, E/Q and mouse look);
2. start from the list of all chunks and remove those outside the view frustum (Section 8.1);
3. remove the chunks that occlusion queries found hidden (Section 8.2);
4. let the active LOD method choose the detail of what is left;
5. draw it with the terrain shader, counting triangles and draw calls;
6. issue occlusion queries for the following frames;
7. draw the debug lines and the control panel, and record the frame for the benchmark.

Culling runs **before** the LOD update, so neither LOD method spends time on chunks that will not be
drawn.

![The demonstration map from the default start view, with the control panel](screenshots/01_overview.png)

*Figure 1: the 2049 × 2049 demonstration map with Chunked LOD and both culling methods on
(511,232 triangles; brute force would draw 8,388,608). The control panel is at the top left.*

### 3.3 One interface for two LOD methods

Both LOD methods implement one small interface, `TerrainLOD`, with three operations:

```text
build(grid)                          once, and again when the Height Scale changes
update(camera, settings, visible)    every frame: choose the detail
draw(shader, visible, stats)         every frame: draw, and count triangles and draw calls
```

The frame loop does not depend on which method is active, so switching between Chunked LOD, ROAM
and GPU ROAM at runtime is a single pointer assignment. Four small types are shared by the whole
team and were agreed before any code was written: `Chunk` (grid position, bounding box, chosen LOD,
occlusion flag), `TerrainLOD`, `Settings` (everything the panel can change) and `Stats` (everything
it displays).

### 3.4 Units

| Unit | What it is | Size |
|---|---|---|
| Pixel | One heightmap sample, and one vertex | 1 world unit from its neighbours; height = brightness × Height Scale |
| Quad | The square between 4 neighbouring pixels | 1 × 1 world unit, drawn as 2 triangles |
| Chunk | 128 × 128 quads, culled and given a level as one piece | 129 × 129 vertices, 128 units wide, 32,768 triangles at full detail |
| Map | 2ⁿ + 1 pixels a side | 1025 → 8 × 8 = 64 chunks (2.1 M triangles); 2049 → 16 × 16 = 256 chunks (8.4 M) |

*Table 1: units. Neighbouring chunks share their border row of vertices, which is why a chunk has
129 vertices a side but 128 quads.*

**Why 2ⁿ + 1.** A side of 2ⁿ quads needs 2ⁿ + 1 pixels, as 8 gaps need 9 fence posts. With 2048 quads
the map divides into whole chunks of 128 (2048 = 16 × 128) with nothing left over. Because 128 = 2⁷,
every coarser Chunked LOD level (strides 2, 4, 8) and every ROAM split (which halves an edge,
128 → 64 → … → 1) lands exactly on a pixel, and the two ends of a chunk edge are always kept, which is
what lets neighbouring chunks line up.

## 4. Terrain data (Role B)

### 4.1 Heightmap loading

The heightmap is a square grayscale PNG, 8-bit or 16-bit, read with stb_image. The loader first
checks the size without decoding the image and rejects anything that is not square with a side of
2ⁿ + 1, so a wrong file fails with a clear message instead of producing ragged chunks. Pixel values
are rescaled to 0..1 (÷ 255 or ÷ 65535); 16-bit maps are preferred because 8 bits give only 256
height steps, which show as terraces on gentle slopes. If no file can be loaded, a procedural test
terrain (a sum of three sine waves) is generated instead, so nobody on the team was ever blocked
waiting for data.

Two maps are used:

- **test_1025** (1025 × 1025, 16-bit): the development map, rolling hills with a few ridges.
- **demo_2049** (2049 × 2049, 16-bit), generated for the demonstration and the large-map benchmark:
  a ridged mountain range crossing rolling hills, an isolated peak, a lake basin, and a winding river
  valley that cuts a canyon through the range. It was made from fractal noise (9 octaves of ridged
  noise for the mountains, so the finest bumps are about 2 pixels wide), with a light blur and a few
  passes of thermal erosion. The canyon gives occlusion culling something to hide; the flat valley
  floor and the rough walls show the difference between distance-based and roughness-based LOD.
  An early version had a cliff of up to 17 units along the map border, because the erosion step
  wrapped around the edges; it was fixed by padding the edges instead of wrapping.

![The demonstration map from a corner](screenshots/05_corner_overview.png)

*Figure 2: the 2049 map from its north-east corner: the mountain range, the peak, and the river
valley.*

### 4.2 Terrain grid, normals and chunk boxes

`TerrainGrid` turns the 0..1 values into the data the rest of the program uses:

1. **Heights** in world units: value × Height Scale (default 200).
2. **Normals** by central differences, for lighting:
   `n = normalize( h(x−1, z) − h(x+1, z),  2,  h(x, z−1) − h(x, z+1) )`.
   Heights outside the map are clamped to the border, so the edges need no special case.
3. **Chunks**, each with a **tight bounding box**: x and z cover its 128 × 128 quads, and y covers the
   real minimum and maximum height of its 129 × 129 points, not 0..Height Scale. Tight boxes matter
   for culling: a flat valley chunk has a thin box that the frustum's bottom plane or a ridge can
   hide completely.

When the Height Scale slider moves, the grid and every LOD method are rebuilt from the same heightmap.

## 5. Chunked LOD (Role A)

### 5.1 Terrain data on the GPU

Each vertex stores a world-space position and a normal (24 bytes). Positions are already in world
coordinates (one sample = one world unit horizontally), so no per-chunk model matrix is needed, and
the vertex shader only multiplies by the combined view-projection matrix. Each chunk owns one vertex
array object (VAO) and one static vertex buffer of 17,157 vertices: its 16,641 grid vertices plus
516 skirt vertices (Section 5.4). That is about 0.4 MB per chunk: 26 MB for the 1025 map and 105 MB
for the 2049 map.

### 5.2 Shared index buffers

Chunked LOD (Ulrich, 2002) keeps every chunk at full resolution in its vertex buffer and draws it
more coarsely by **skipping vertices with a stride**:

| Level | Stride | Grid drawn | Triangles per chunk |
|---|---|---|---|
| 3 (finest) | 1 | 128 × 128 | 32,768 |
| 2 | 2 | 64 × 64 | 8,192 |
| 1 | 4 | 32 × 32 | 2,048 |
| 0 (coarsest) | 8 | 16 × 16 | 512 |

*Table 2: the four levels. Triangles per chunk = 2 × (128 ÷ stride)².*

Every chunk stores its vertices in the same layout (vertex (x, z) at index 129·z + x), so the index
list for a given stride is the same for every chunk. The whole terrain needs only **four index
buffers**, built once, instead of one per chunk and level. Changing a chunk's level costs nothing:
the draw call binds a different index buffer. All terrain data stays on the GPU; the CPU only picks
an index buffer per chunk.

### 5.3 Choosing the level

Each frame, every visible chunk takes its level from the distance d between the camera and the
**closest point of the chunk's bounding box**:

```text
D = LOD Distance × 128              (2.5 × 128 = 320 units by default)
level = 3 if d < D,   2 if d < 2D,   1 if d < 4D,   0 otherwise
```

The thresholds double for each coarser level, matching the halving of triangle density, so the
projected size of a triangle stays roughly constant. Using the closest point rather than the centre
keeps a large chunk directly under the camera from being treated as distant. The *Max Triangles*
slider sets a per-chunk budget: if the chosen level is over it, the chunk steps down one level at a
time (level 0 is always allowed); at the default of 50,000 it never triggers. Disabling LOD puts every
chunk at level 3, which gives the **brute-force baseline** without a separate renderer. The cost of
the whole selection is below 0.01 ms per frame.

![LOD colours](screenshots/02_overview_lod_colours.png)

*Figure 3: LOD colours: red is level 3 (finest), then green, blue and purple, in rings around the
camera.*

### 5.4 Cracks and skirts

When neighbouring chunks use different levels, their shared edge is sampled differently: the finer
chunk follows every height sample, the coarser one interpolates across several. The two edges no
longer meet, and thin gaps (cracks) appear through which the sky is visible.

We hide cracks with **skirts**. Each chunk's vertex buffer also holds a copy of its four edges,
lowered by 20 world units, and each level's index buffer adds a strip of triangles joining every edge
vertex to its lowered copy, with that level's stride. The skirt is a vertical curtain under the edge
that fills any gap to the neighbour, and it is lit with the edge's normal, so it looks like terrain.
Skirts need no knowledge of the neighbours' levels, which is why we chose them over stitched edge
index buffers (one variant per combination of neighbour levels).

To verify them, we rendered a top-down view across borders between level 0 and level 1 chunks and
counted sky-coloured pixels, which can only come from cracks in that view: **328 pixels without
skirts, 0 with skirts.** Skirts add 128 to 1,024 triangles per chunk depending on the level.

Testing on the larger map showed two artifacts of the skirts themselves, both fixed:

- **In wireframe** the skirts under every chunk border showed through the mesh as straight lines.
  Wireframe has no solid surface to see through a crack, so skirts are not drawn in wireframe (nor
  when LOD is off, since chunks at one level cannot crack).
- **At the map border** skirts hung into the empty space under the map and were visible from outside
  it as a dark wall and small wedges. There is no neighbour there, so no crack: the skirt depth now
  tapers from full depth one chunk in to zero on the border.

## 6. ROAM (Role B)

### 6.1 The binary triangle tree

ROAM (Duchaineau et al., 1997) represents each chunk (a "patch" in ROAM terms) as two right
isosceles triangles that share the chunk's diagonal. Any triangle can be **split** in two by joining
its apex (the right-angle corner) to the middle M of its long edge (the hypotenuse). The two halves are
again right isosceles triangles, so splitting can repeat until the long edge joins two neighbouring
pixels. From the two roots of a 128-quad chunk that is **14 halvings**. All corners are integer grid
points, because the chunk side is a power of two.

We implemented the simple, well-known **split-only** version: the mesh is thrown away and grown again
from the roots every frame. This avoids the merge queues and frame-to-frame bookkeeping of the
original paper, at the price of redoing all the work each frame. The tree lives in a fixed pool of
nodes (two per split), reset every frame; the whole mesh is capped at **500,000 triangles**, and if the
pool would overflow, splitting stops and the mesh is simply a little coarser, never broken.

### 6.2 Error and split rule

The **error** of a triangle is how far the real ground at M is from the flat triangle, taken as the
worst over the triangle and every triangle below it in the tree, so that a flat-looking triangle
with a bump inside it still splits:

```text
e = max( | h(M) − (h(L) + h(R)) / 2 | ,  e of both children )
split if  e > t × d,   with  t = 0.005 ÷ LOD Distance  (0.002 by default)
```

where L and R are the ends of the long edge and d is the distance from the camera to M (at least 1).
The errors are precomputed once per map, in a heap-ordered "variance tree" per root triangle with 2¹¹
= 2,048 entries (11 levels). Below the stored depth, a triangle reuses its deepest stored ancestor's
error, so refinement near the camera can still reach single grid triangles.

At the defaults, a triangle 10 units away splits if the ground bends more than 0.02 units; 100 units
away, more than 0.2; 1,000 units away, more than 2. The LOD Distance slider divides the constant, so
a bigger value means more detail, as for Chunked LOD. The *Max Triangles* slider caps the triangles
per patch.

**Choosing the constant.** The first version used 1.0 and drew about 105 triangles: no triangle split
at all. We measured the largest ratio e ÷ d anywhere on the map from the default camera: about 0.09,
far below 1.0. Values below it were then measured on the 1025 map:

| Constant | Triangles | FPS | Result |
|---|---|---|---|
| 1.0 | about 105 | | never splits |
| 0.01 | about 22 k | | far coarser than Chunked LOD |
| **0.005** | 150 k to 215 k | about 65 | **chosen**: about half of Chunked LOD's triangles |
| 0.0025 | 400 k to 500 k | under 30 | too slow |

*Table 3: tuning ROAM's detail constant (1025 map, Height Scale 200, LOD Distance 2.5).*

### 6.3 No cracks: forced splits

Splitting a triangle adds a vertex at M. If the neighbour across the long edge (its **base
neighbour**) is not split too, that vertex sits in the middle of the neighbour's edge (a T-junction)
and a crack opens. ROAM prevents this with **forced splits**: two triangles that share their long edge
form a *diamond* and are always split together, and if the base neighbour is coarser (its own long
edge is a different, longer edge), it is split first, recursively.

This needs neighbour links. Every node stores five indices: its two children and its three
neighbours (across the long edge, and across the two short edges). When a triangle splits, its
children inherit its outer neighbours, the neighbours are re-pointed at the right child, and the four
children of a diamond are linked to each other. The links between the roots of *different* chunks are
set once at load time (west, north, east and south edges), which keeps the mesh watertight across
chunk borders even when neighbouring chunks split differently. A forced split may reach into a chunk
that was culled; that is harmless and keeps the border closed.

### 6.4 Drawing

Each frame, the leaves of every visible chunk's trees are collected into one array, three full
vertices (position and normal, 72 bytes) per triangle, uploaded with one `glBufferSubData` and drawn
with **one draw call**. For 178 k triangles that is 12.8 MB uploaded every frame, which, as
Section 10 shows, is where most of ROAM's time goes.

![ROAM in the canyon](screenshots/07_valley_roam_wireframe.png)

*Figure 4: ROAM in wireframe in the canyon: big triangles on the flat river, small ones on the steep
walls (137,809 triangles; Chunked LOD draws 440,320 in the same view).*

## 7. ROAM on the GPU (experiment)

Section 10 shows that CPU ROAM is limited by the CPU, not by the number of triangles. As an
experiment we moved its splitting to the GPU while keeping OpenGL 3.3, which has no tessellation or
compute shaders:

1. **CPU:** each frame, upload only the 2 root triangles of every visible chunk (24 bytes each).
2. **GPU, about 14 passes:** draw the triangle list as points through a **geometry shader** that either
   keeps each triangle or splits it in two at the middle of its long edge. **Transform feedback**
   writes the result into a second buffer, which feeds the next pass. The loop ends when a pass splits
   nothing.
3. **GPU, one draw call:** a second geometry shader turns each stored triangle into a real one,
   reading heights and normals from float textures, and the normal terrain fragment shader colours it.

The neighbour links that keep CPU ROAM watertight cannot be followed by independent GPU threads.
Instead the split rule is made **nested** (Lindstrom and Pascucci, 2001). For every grid point M (the
middle of some long edge), an error e(M) and a radius r(M) are computed once at load time, from the
finest level up:

```text
e(M) = max( | h(M) − (h(L) + h(R)) / 2 | ,  e(C) for every child C )
r(M) = max( |M − C| + r(C)  for every child C )
split if  e(M) > t × ( distance(camera, M) − r(M) )
```

where the children C are the middles of the long edges of the two halves. Because e never decreases
and r never shrinks going up the hierarchy, the left side of the rule is never smaller, and the
right side never larger, for a vertex than for any vertex that depends on it. So whenever a vertex is
used, every vertex it depends on is used too, and each triangle can decide on its own while the mesh
stays watertight. We checked this by reading back three GPU meshes (20 k, 33 k and 72 k triangles)
and searching them for T-junctions: **none were found**, while the same check finds the T-junction in
a deliberately broken mesh. The constant in t (0.002) was tuned so that both ROAMs draw about the same
number of triangles on the 1025 flight (170 k and 178 k). Results are in Section 11.

## 8. Culling (Role C)

Both culling methods work on whole chunks and only look at their bounding boxes, so their cost
depends on the number of chunks (64 or 256), not on the number of triangles.

### 8.1 Frustum culling

**Planes from the matrix.** The six planes of the view frustum are taken from M = P × V, the
projection times the view matrix (Gribb and Hartmann, 2001). With rᵢ the rows of M:

```text
left   = r₃ + r₀        right = r₃ − r₀
bottom = r₃ + r₁        top   = r₃ − r₁
near   = r₃ + r₂        far   = r₃ − r₂
```

Each plane (a, b, c, d) is divided by |(a, b, c)|, so n · x + d is the signed distance of a point x
from it, with n = (a, b, c) pointing into the frustum. (GLM stores matrices by column, so row i is
`m[0][i], m[1][i], m[2][i], m[3][i]`.)

**Box test.** For a box [min, max] and one plane, only the corner furthest along the normal matters,
the **positive vertex** p:

```text
pᵢ = maxᵢ  if nᵢ ≥ 0,   else minᵢ        (i = x, y, z)
```

If n · p + d < 0 even that corner is behind the plane, so the whole box is outside and the chunk is
culled. The test is conservative: a box near a corner of the frustum can pass every plane while lying
outside, so a few invisible chunks are drawn, but a visible chunk is never removed. It costs at most
6 dot products per chunk, 1,536 per frame on the 2049 map, too little to measure.

![Frozen frustum](screenshots/10_frustum_debug.png)

*Figure 5: culling frozen at the start view and seen from above. Green boxes are drawn, grey boxes
are outside the frozen frustum (yellow lines).*

### 8.2 Occlusion culling

**Hardware queries.** After the terrain has been drawn, each chunk's bounding box is drawn inside an
occlusion query (`GL_ANY_SAMPLES_PASSED`) with colour and depth writes off but the depth test on. The
query answers whether **any** pixel of the box would pass the depth test. If none would, the box, and
every triangle of the chunk, is completely behind terrain already drawn:

```text
hidden(chunk) = (samples passed = 0)  and  camera not inside the chunk's box
```

A box around the camera is cut by the near plane and can report 0 samples even though the camera is
standing on that chunk, so a chunk is always visible when the camera is inside its box (enlarged by
twice the near-plane distance).

**Never waiting for the GPU.** Reading a result immediately would make the CPU wait for the GPU to
finish the frame, which would cost more than culling saves. The plan was to read each result one
frame later. This did not work: the driver queues several frames, so a result was almost never ready
one frame later, "not ready" counted as visible, and occlusion culling hid **nothing**. The freeze
view (Section 9.3) showed the problem, and a CPU line-of-sight check confirmed it: 17 chunks hidden
from a test position, 0 reported by the GPU method. The fix keeps, for every chunk, its **latest
available answer**:

1. at the start of the query pass, read every result that is ready (`GL_QUERY_RESULT_AVAILABLE`),
   never waiting for one that is not;
2. give a chunk a new query only once its previous one has been answered;
3. cull with each chunk's latest answer.

After the fix the GPU method and the CPU check agree on the same 17 chunks. The trade-off is latency:
a chunk that comes into view can be drawn a few frames late. At the frame rates measured here (over
1,000 FPS for every Chunked configuration) that is a few milliseconds, and we did not see it in use.

**Two interactions with the debug views.**

- *Freeze culling:* while the culling camera is frozen, the depth buffer comes from the moving view
  camera, so new answers would be wrong for the frozen one. No queries are issued while frozen, and
  the answers from the moment of freezing are kept.
- *Wireframe:* the depth buffer then holds only thin lines, so boxes behind a mountain are seen
  through the gaps (on the 2049 map, 1 to 2 chunks hidden instead of 33). With wireframe and occlusion
  both on, the terrain is drawn a second time just before the queries, filled but writing depth only.
  The picture does not change, and wireframe hides the same chunks as normal shading (62 in the
  canyon view instead of 2).

![Occlusion from the canyon](screenshots/11_occlusion_debug.png)

*Figure 6: culling frozen low in the canyon and seen from above: only the strip of terrain visible
from the canyon floor is drawn.*

## 9. Shading, control panel and debug views (Roles A and C)

### 9.1 Shading (Role A)

The terrain is shaded procedurally in the fragment shader, without textures:

- **Colour by height and slope.** The normalised height picks water, sand, grass, rock and snow,
  blended with `smoothstep` to avoid hard bands. Steep surfaces (normal far from vertical) blend
  towards rock.
- **Lighting.** One directional sun with Lambertian diffuse light, `max(N · L, 0)`, plus a constant
  ambient term of 0.35, so faces turned away from the sun are not black.
- **Distance fog.** The colour blends linearly towards the sky colour between 0.6 and 1.6 times the
  terrain width from the camera. Besides adding depth, fog hides most of the popping when far chunks
  change level.

### 9.2 Control panel (Role C)

The panel shows live statistics (FPS and frame time, triangles and draw calls, LOD update time, chunks
removed by the frustum and by occlusion) and every control from the brief, grouped under collapsible
headers:

- **Level of Detail:** Chunked LOD, ROAM, or ROAM (GPU); Enable LOD; LOD Distance; Max Triangles;
  Height Scale.
- **Culling:** Frustum Culling, Occlusion Culling, Freeze Culling.
- **Debug Views:** Wireframe, LOD colours, V-Sync.
- **Benchmark:** record or stop a camera path, run or stop the benchmark, with its progress.

Every control has a tooltip explaining what it does and how it changes the picture.

### 9.3 Debug views (Roles A and C)

- **Wireframe** shows the triangle density (Figures 4 and 7).
- **LOD colours** replaces the shading with one colour per Chunked LOD level (Figure 3).
- **Freeze culling** stops updating a separate culling camera, so the user can fly away from it and
  see what was culled. While frozen, every chunk box is drawn as lines, coloured by what happened to
  it (**green** drawn, **grey** outside the frustum, **dark grey** occluded), with the frozen frustum
  in yellow (Figures 5 and 6). The colours use the same tests as the frame loop, so the picture always
  matches what was really drawn. This view is how both occlusion bugs were found.

![Brute force in wireframe](screenshots/04_brute_force_wireframe.png)

*Figure 7: the start view with LOD and culling off: 8,388,608 triangles, so dense in wireframe that
the mesh looks solid. Compare with Figure 1 (511,232 triangles).*

## 10. Evaluation (Role C)

### 10.1 Method

Every configuration is measured on **the same camera flight**, so the runs are comparable:

1. **Record.** The benchmark saves the camera's position, yaw and pitch every frame to
   `assets/bench/camera_path_<map>.csv`, one file per heightmap. For reproducibility, the two flights
   used here were generated by a script rather than flown by hand: 1,201 frames over the 1025 map
   (overview, low behind a ridge, across a valley, up to a corner) and 1,441 frames over the 2049 map
   (overview, then low along the river valley and through the canyon, then up over the mountains).
   Both stay at least 15 units above the ground.
2. **Replay.** "Run benchmark" replays the flight once per configuration, with V-Sync off and culling
   unfrozen, after 30 warm-up frames that are not recorded. The user's settings are restored at the end.
3. **Record per frame:** frame time, FPS, triangles, draw calls, chunks culled by the frustum and by
   occlusion, and the time spent in the LOD method's `update()`. One CSV per configuration.
4. **Analyse.** `src/bench/plot_results.py` prints the averages and the worst-1 % frame time (the mean
   of the slowest 1 % of frames) and draws the charts.

| Run | LOD method | Frustum | Occlusion | Shows |
|---|---|---|---|---|
| 1 | off (brute force) | ✗ | ✗ | baseline |
| 2 | off | ✓ | ✗ | frustum culling alone |
| 3 | off | ✓ | ✓ | extra gain from occlusion |
| 4 | Chunked | ✗ | ✗ | LOD alone |
| 5 | Chunked | ✓ | ✓ | full system, Chunked |
| 6 | ROAM | ✓ | ✓ | full system, ROAM |
| 7 | ROAM on the GPU | ✓ | ✓ | full system, GPU ROAM |

*Table 4: benchmark configurations.*

All runs used an NVIDIA T1200 laptop GPU, OpenGL 3.3 Core, Windows 11, a 1600 × 900 window, LOD
Distance 2.5 and Height Scale 200, **on mains power**. On battery the GPU driver capped the frame rate
at 48 to 85 FPS, which hid most differences, so those runs were discarded.

### 10.2 Results

| Run | 1025: avg ms | worst 1 % | FPS | triangles | 2049: avg ms | worst 1 % | FPS | triangles |
|---|---|---|---|---|---|---|---|---|
| 1 Brute force | 0.96 | 10.51 | 1,039 | 2,097,152 | 2.06 | 3.34 | 486 | 8,388,608 |
| 2 + Frustum | 0.71 | 2.29 | 1,417 | 1,161,149 | 1.25 | 4.02 | 802 | 3,405,666 |
| 3 + Frustum + occlusion | 0.70 | 2.33 | 1,431 | 1,085,027 | 1.10 | 3.98 | 911 | 2,349,745 |
| 4 Chunked LOD only | 0.64 | 2.38 | 1,561 | 1,017,794 | 0.83 | 4.04 | 1,203 | 1,425,154 |
| 5 **Chunked LOD, full** | **0.57** | 2.32 | **1,742** | 440,774 | **0.70** | 3.80 | **1,423** | 466,706 |
| 6 ROAM, full | 15.65 | 23.74 | 64 | 177,574 | 6.02 | 15.61 | 166 | 64,589 |
| 7 ROAM on the GPU, full | 2.28 | 3.99 | 438 | 170,235 | 2.07 | 3.01 | 482 | 87,832 |

*Table 5: averages over each flight. Chunks culled on average: frustum 28.6 of 64 (1025) and 152 of
256 (2049); occlusion a further 2.3 and 32. Draw calls: 64 or 256 for brute force, 33 and 72 for the
full Chunked system, 1 for both ROAMs. LOD update time: under 0.01 ms for Chunked LOD, 3.59 and
1.38 ms for ROAM, 1.86 and 1.62 ms for GPU ROAM.*

![Average FPS per configuration, 1025 map](figures/1025_fps_bar.png)

*Figure 8: average FPS per configuration on the 1025 map (the 2049 chart is
[`figures/2049_fps_bar.png`](figures/2049_fps_bar.png)).*

![Triangles per frame along the 2049 flight](figures/2049_triangles_line.png)

*Figure 9: triangles per frame along the 2049 flight. Brute force is flat at 8.39 M; the full Chunked
system stays between about 0.25 M and 0.75 M; both ROAMs stay lower still.*

### 10.3 Discussion

- **Every technique reduces the work, and they combine.** On the 2049 map, frustum culling removes
  59 % of the triangles, occlusion a further 31 % of what is left, and Chunked LOD reduces the rest to
  **466,706 triangles: 18× fewer than brute force**, at **2.9× the frame rate**. On the 1025 map the
  full system draws 4.8× fewer triangles at 1.7× the frame rate.
- **The gains grow with the terrain.** Brute force scales with the whole map (4× the triangles from
  1025 to 2049). The full Chunked system scales with what is near and visible: it draws almost the
  same number of triangles on both maps (441 k and 467 k).
- **Frame rate does not follow triangle count one to one.** At under 1 ms per frame, fixed costs (the
  control panel, the buffer swap, occlusion queries, draw-call overhead) are a large part of each
  frame, so 4.8× fewer triangles gives 1.7×, not 4.8×, the frame rate.
- **Frustum culling helps more on the large map** (152 of 256 chunks against 28.6 of 64), because the
  camera sees a smaller fraction of it.
- **Occlusion culling depends on the terrain.** On the 1025 map, with few tall ridges, it hides 2.3
  chunks on average (at most 14, in 54 % of frames) and gains about 1 %. On the 2049 flight through
  the canyon it hides 32 on average (at most 117, in 94 % of frames), removes a further 31 % of the
  triangles and gains 14 % on top of frustum culling. It never made a run slower.
- **Worst-case frames** are steady (2 to 4 ms) for every configuration except CPU ROAM (16 to 24 ms),
  whose cost depends on how much rough terrain is near the camera.
- **Run-to-run variation.** An earlier run of the same benchmark on the 1025 map gave the same
  triangle counts, frame rates about 6 % lower for runs 1 to 5 and 9 % higher for CPU ROAM. Differences
  smaller than about 10 % should not be read as real.

## 11. ROAM vs Chunked LOD (Role B)

| | Chunked LOD (run 5) | ROAM (run 6) | GPU ROAM (run 7) |
|---|---|---|---|
| Where the work is done | load time | CPU, every frame | GPU, every frame |
| Triangles, 1025 flight | 441 k | 178 k | 170 k |
| Triangles, 2049 flight | 467 k | 65 k | 88 k |
| LOD update per frame (1025) | < 0.01 ms | 3.6 ms | 1.9 ms |
| Uploaded to the GPU per frame | nothing | the whole mesh (12.8 MB) | 2 root triangles per visible chunk |
| Draw calls | 33 to 72 | 1 | 1 |
| Average frame (1025 / 2049) | 0.57 / 0.70 ms | 15.65 / 6.02 ms | 2.28 / 2.07 ms |
| FPS (1025 / 2049) | **1,742 / 1,423** | 64 / 166 | 438 / 482 |
| Worst 1 % (1025 / 2049) | 2.32 / 3.80 ms | 23.74 / 15.61 ms | 3.99 / 3.01 ms |

*Table 6: the three LOD methods with both culling methods on.*

![Where the frame time goes](figures/1025_cpu_vs_rest.png)

*Figure 10: where the frame time goes on the 1025 map. For CPU ROAM most of the time is outside
`update()`: collecting every leaf triangle and uploading the whole mesh in `draw()`.*

**ROAM puts triangles where they matter.** It draws 2.5× fewer triangles than Chunked LOD on the 1025
flight and 7× fewer on the 2049 flight, because it follows the shape of the ground: the flat river
floor gets a handful of large triangles while the canyon walls get many small ones (Figure 4).
Chunked LOD gives every near chunk full detail, flat or not.

**But ROAM is the slowest method.** CPU ROAM spends 3.6 ms splitting and about 12 ms more collecting
178 k triangles and uploading 12.8 MB every frame, so it runs at 64 FPS against Chunked LOD's 1,742.
On a modern GPU, drawing 2.5× more triangles from static buffers is far cheaper than deciding on the
CPU which ones to skip and sending them again. ROAM was designed in 1997, when the GPU was the
bottleneck and every triangle counted; today the balance is reversed.

**Moving ROAM to the GPU closes most of the gap.** GPU ROAM is 7× faster than CPU ROAM on the 1025
map and 3× on the 2049 map, with far steadier frames (worst 1 % under 4 ms). The splitting itself is
not much quicker, because each of its passes waits for the previous pass's triangle count; the gain
comes from the mesh never leaving the GPU. It is still slower than Chunked LOD (438 against 1,742 FPS
on the 1025 map), which does almost no work per frame at all.

**Conclusion of the comparison.** For a terrain that fits in GPU memory, Chunked LOD is the better
choice on current hardware: simplest, fastest and steadiest. ROAM's adaptivity pays off only when the
refinement runs on the GPU, and even then the per-frame refinement costs more than drawing extra
triangles from static buffers at these map sizes.

## 12. Limitations and future work

**Chunked LOD**
- *Popping:* a chunk changes level instantly. Fog hides most of it at a distance; geomorphing,
  blending heights between two levels over a band, would remove it.
- *Distance-only metric:* a flat chunk gets as much detail as a mountain at the same distance.
  Choosing levels by projected error (Ulrich, 2002) or roughness (Fu et al., 2021; Zhang et al., 2021)
  would put triangles where the terrain needs them.
- *Draw calls and memory:* one draw call per visible chunk is cheap at 256 chunks, but much larger maps
  would need instancing or indirect draws, and streaming from disk instead of keeping every chunk on
  the GPU.

**ROAM**
- *Rebuilt every frame:* split-only ROAM throws away a mesh that barely changes between frames. Merge
  queues and frame-to-frame coherence (Duchaineau et al., 1997) would reuse it.
- *Variance tree depth:* below 11 stored levels a triangle reuses its ancestor's error, which
  over-refines near the camera; storing one error per grid point, as GPU ROAM does, is exact.
- *GPU ROAM:* each pass waits for the previous pass's count. OpenGL 4's `glDrawTransformFeedback` or
  indirect draws would remove the waits, and tessellation shaders, concurrent binary trees (Dupuy,
  2020) or incremental compute-shader refinement (Cornel et al., 2023) would move the whole
  refinement onto the GPU.

**Culling**
- *Late answers:* a chunk that comes into view behind a ridge can be drawn a few frames late.
- *No front-to-back order:* drawing near chunks first would let the GPU reject more hidden pixels
  while drawing (the query answers do not change, as queries run after the whole terrain is drawn).
- *Coarse occludees:* a whole chunk is drawn if any part of its box is visible. Smaller boxes, a
  hierarchical Z-buffer, or precomputed visibility (Zhang et al., 2021) would hide more.

**Evaluation**
- One machine, one run per configuration and two scripted flights. Repeating each run and reporting
  the spread would make differences under about 10 % meaningful.

## 13. Conclusion

We built a terrain viewer that draws a 2049 × 2049 heightmap with 18× fewer triangles than brute
force and at 2.9× its frame rate, with two LOD methods and two culling methods that can each be
switched on and off live and shown with debug views. Culling removes most of the terrain before any
LOD work is done, and the two complement each other: frustum culling matters most on large maps,
occlusion culling when the camera is low among hills. Of the two LOD methods, ROAM draws far fewer
triangles but is limited by its per-frame work on the CPU; Chunked LOD, which does its work once at
load time, is the fastest and steadiest method on current GPUs. Moving ROAM's refinement onto the GPU
with geometry shaders and transform feedback, made crack-free by nested errors instead of neighbour
links, makes it 3 to 7× faster, which shows why recent terrain renderers refine on the GPU.

## 14. References

- Bittner, J., Wimmer, M., Piringer, H. and Purgathofer, W. (2004). Coherent hierarchical culling:
  hardware occlusion queries made useful. *Computer Graphics Forum (Eurographics 2004)*, 23(3),
  615–624.
- Cornel, D., Zechmeister, S., Gröller, E. and Waser, J. (2023). Watertight incremental heightfield
  tessellation. *IEEE Transactions on Visualization and Computer Graphics*, 29(9).
- Dalei, D. K., Venkataramanan, N. and Panigrahi, N. (2022). A review of LOD based techniques for
  real-time terrain rendering. *2022 IEEE 6th Conference on Information and Communication Technology
  (CICT)*. https://doi.org/10.1109/CICT56698.2022.9997973
- de Boer, W. H. (2000). *Fast terrain rendering using geometrical mipmapping.*
- Duchaineau, M., Wolinsky, M., Sigeti, D. E., Miller, M. C., Aldrich, C. and Mineev-Weinstein, M. B.
  (1997). ROAMing terrain: real-time optimally adapting meshes. *Proceedings of IEEE Visualization
  '97*, 81–88.
- Dupuy, J. (2020). Concurrent binary trees (with application to longest edge bisection).
  *Proceedings of the ACM on Computer Graphics and Interactive Techniques*, 3(2), Article 21.
  https://doi.org/10.1145/3406186
- Fu, H., Yang, H. and Chen, C. (2021). Large-scale terrain-adaptive LOD control based on GPU
  tessellation. *Alexandria Engineering Journal*, 60, 2865–2874.
  https://doi.org/10.1016/j.aej.2021.01.029
- Gribb, G. and Hartmann, K. (2001). *Fast extraction of viewing frustum planes from the
  world-view-projection matrix.*
- Li, R. (2023). Real-world large-scale terrain model reconstruction and real-time rendering.
  *Proceedings of the 28th International ACM Conference on 3D Web Technology (Web3D '23)*.
  https://doi.org/10.1145/3611314.3615901
- Lindstrom, P. and Pascucci, V. (2001). Visualization of large terrains made easy. *Proceedings of
  IEEE Visualization 2001*, 363–370.
- Ulrich, T. (2002). Rendering massive terrains using chunked level of detail control. *SIGGRAPH 2002
  course notes, Super-size it! Scaling up to massive virtual worlds.*
- Zhang, L., Wang, P., Huang, C., Ai, B. and Feng, W. (2021). A method of optimizing terrain rendering
  using digital terrain analysis. *ISPRS International Journal of Geo-Information*, 10(10), 666.
  https://doi.org/10.3390/ijgi10100666

---

## Appendix A: building and running the program

Build with CMake (Visual Studio on Windows), from the project folder:

```text
cmake -S . -B build
cmake --build build --config Release
```

Run, from the project folder:

```text
build/Release/LODTerrain.exe                                  1025 development map
build/Release/LODTerrain.exe assets/heightmaps/demo_2049.png  2049 demonstration map
```

Controls: WASD to move, E and Q to go up and down (Shift for 4× speed), the mouse to look around,
Esc to quit. To repeat the
benchmark, open the Benchmark header in the panel and press *Run benchmark*; the CSV files go to
`bench_results/`, and `python src/bench/plot_results.py` prints the tables and draws the charts.

The `cpp/` folder is a self-contained copy of the whole C++ project, with its own `CMakeLists.txt`,
`src/`, `shaders/`, `assets/` and `external/`, so it builds and runs without anything outside it:

```text
cd cpp
cmake -S . -B build
cmake --build build --config Release
build/Release/LODTerrain.exe
```

Its benchmark writes to `cpp/bench_results/`.

## Appendix B: figures and data files

| Figure | File |
|---|---|
| 1 Full system, start view | `screenshots/01_overview.png` |
| 2 The demonstration map | `screenshots/05_corner_overview.png` |
| 3 LOD colours | `screenshots/02_overview_lod_colours.png` |
| 4 ROAM in the canyon | `screenshots/07_valley_roam_wireframe.png` |
| 5 Frozen frustum | `screenshots/10_frustum_debug.png` |
| 6 Occlusion from the canyon | `screenshots/11_occlusion_debug.png` |
| 7 Brute force in wireframe | `screenshots/04_brute_force_wireframe.png` |
| 8 FPS per configuration | `figures/1025_fps_bar.png`, `figures/2049_fps_bar.png` |
| 9 Triangles along the flight | `figures/2049_triangles_line.png`, `figures/1025_triangles_line.png` |
| 10 Where the frame time goes | `figures/1025_cpu_vs_rest.png`, `figures/2049_cpu_vs_rest.png` |

Other screenshots in `screenshots/`: the start view in wireframe with LOD colours (03), the canyon in
normal shading (06), Chunked LOD in wireframe in the canyon (08), and ROAM's start view in wireframe
(09). Camera paths: `assets/bench/camera_path_test_1025.csv` and `camera_path_demo_2049.csv`.

Benchmark re-run from `cpp/` (same laptop, mains power): `cpp/bench_1025/` and `cpp/bench_2049/`,
one CSV per run; every frame rate is within 5 % of Table 5.
