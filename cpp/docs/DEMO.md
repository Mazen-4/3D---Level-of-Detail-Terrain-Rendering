# Running the app for the demonstration

## Before you start

- Plug the laptop into power. On battery the frame rate drops a lot, and the FPS
  numbers on screen won't match the report.
- Close other heavy apps.

## Start it

In a terminal:

```powershell
cd D:\3D-Level-of-Detail-Terrain-Rendering\cpp
.\build\Release\LODTerrain.exe assets\heightmaps\demo_2049.png
```

This opens the large 2049 map with the canyon, which is the demo map. To show the
small map, run `.\build\Release\LODTerrain.exe` with nothing after it.

If the program isn't built yet, build it first from the `cpp` folder:

```powershell
cmake -S . -B build
cmake --build build --config Release
```

## Controls

| Key | Action |
|---|---|
| W A S D | move |
| E / Q | up and down |
| Shift | move 4× faster |
| Mouse | look around |
| Esc | quit |

The panel in the corner shows FPS and the triangle count, and every option has a
tooltip when you hover over it.

## Demo order (about 5 minutes, one presenter per role)

1. **Brute force (Role A/B).** In *Level of Detail*, untick **Enable LOD**. In
   *Culling*, untick both culling boxes. Point out the triangle count, about 8.4
   million, and the low FPS.

2. **Chunked LOD (Role A).**
   - Click **Chunked LOD** and tick **Enable LOD**.
   - In *Debug Views*, tick **LOD colours**: red is the finest level, then green,
     blue and purple further away.
   - Fly forward so the coloured rings move with you.
   - Drag **LOD Distance** to show the rings growing and shrinking.

3. **ROAM (Role B).**
   - Click **ROAM** and tick **Wireframe**.
   - Fly into the canyon: small triangles on the steep walls, big ones on the
     flat river.
   - Compare its triangle count with Chunked LOD.
   - Click **ROAM (GPU)** to show the same algorithm running much faster on the GPU.

4. **Frustum culling (Role C).**
   - Switch back to Chunked LOD and tick **Frustum Culling**.
   - Tick **Freeze Culling**, then turn around or fly up and back: only the chunks
     that were in view stay drawn, inside the frozen view shape.
   - Untick Freeze Culling afterwards.

5. **Occlusion culling (Role C).** Tick **Occlusion Culling**, fly down to the
   canyon floor, then freeze culling and fly up. Only the canyon itself is drawn;
   the chunks hidden behind the hills are gone.

6. **Benchmark (Role C).**
   - Open *Benchmark* and press **Run benchmark**. The camera flies the recorded
     path through all 7 setups by itself, which takes about a minute.
   - Afterwards, run this from inside `cpp` to print the tables and draw the charts:

     ```powershell
     python src\bench\plot_results.py
     ```

   - You can also skip this live and show the results slide instead.

## Tips

- Rehearse once on the projector laptop. If the panel overlaps the view, you can
  drag it.
- If you get lost while flying, restart the app to reset the camera.
- Leave **V-Sync** off, or the FPS stays at 60 and the differences disappear.
