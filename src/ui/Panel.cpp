// =============================================================================
//  Panel.cpp   -  Owner: Role C
//
//  The "LOD Control" panel: live stats, LOD method + sliders, culling toggles,
//  and debug views.  Every widget writes straight into Settings.
//  Hovering any option shows a tooltip explaining what it does.
// =============================================================================
#include "ui/Panel.h"
#include "core/Settings.h"
#include "core/Stats.h"
#include "bench/Benchmark.h"

#include <imgui.h>

// Shows 'text' as a tooltip when the mouse is over the widget drawn just before.
static void tip(const char* text) { ImGui::SetItemTooltip("%s", text); }

void Panel::draw(Settings& settings, const Stats& stats, Benchmark& benchmark) {
    ImGui::Begin("LOD Control", nullptr, ImGuiWindowFlags_AlwaysAutoResize);   // grows to fit its widgets

    // --- Stats ---------------------------------------------------------------
    ImGui::Text("FPS: %.0f   (%.2f ms)", stats.fps, stats.frameMs);
    tip("Frames per second (averaged) and the time the last frame took.");
    ImGui::Text("Triangles: %d   Draw calls: %d", stats.triangles, stats.drawCalls);
    tip("Triangles sent to the GPU this frame, and how many draw calls were used.");
    ImGui::Text("LOD update: %.2f ms", stats.lodUpdateMs);
    tip("CPU time spent choosing the detail level this frame.\nROAM is usually much higher than Chunked LOD.");
    ImGui::Text("Chunks culled: %d frustum, %d occluded", stats.chunksFrustumCulled, stats.chunksOccluded);
    tip("Chunks skipped this frame: outside the camera's view (frustum)\nor hidden behind mountains (occluded).");

    // --- LOD -----------------------------------------------------------------
    if (ImGui::CollapsingHeader("Level of Detail", ImGuiTreeNodeFlags_DefaultOpen)) {
        int mode = (int)settings.mode;   // 0 Chunked, 1 ROAM, 2 ROAM (GPU)
        ImGui::RadioButton("Chunked LOD", &mode, 0);
        tip("Each chunk uses one of 4 precomputed detail levels, picked by distance.\nCheap on the CPU, GPU friendly.");
        ImGui::SameLine();
        ImGui::RadioButton("ROAM", &mode, 1);
        tip("Builds an adaptive triangle mesh on the CPU every frame,\nsplitting triangles where the terrain needs more detail.");
        ImGui::SameLine();
        ImGui::RadioButton("ROAM (GPU)", &mode, 2);
        tip("Experiment: the same ROAM idea, but the GPU does the splitting\n(geometry shader + transform feedback) and the mesh never leaves the GPU.");
        settings.mode = (Mode)mode;

        ImGui::Checkbox("Enable LOD", &settings.lodEnabled);
        tip("Off = draw every chunk at full detail (brute-force baseline for comparison).");
        ImGui::SliderFloat("LOD Distance", &settings.lodDistance, 0.5f, 8.0f);
        tip("How far full detail reaches. Bigger = more detail further away (more triangles).");
        ImGui::SliderInt("Max Triangles", &settings.maxTrianglesPerChunk, 512, 50000);
        tip("Triangle budget per chunk. Lower it to force coarser terrain.");
        ImGui::SliderFloat("Height Scale", &settings.heightScale, 20.0f, 600.0f);   // main.cpp rebuilds the terrain
        tip("How tall the mountains are, in world units. Changing it rebuilds the terrain.");
    }

    // --- Culling -------------------------------------------------------------
    if (ImGui::CollapsingHeader("Culling", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Frustum Culling", &settings.frustumCulling);
        tip("Skip chunks that are outside the camera's view.");
        ImGui::Checkbox("Occlusion Culling", &settings.occlusionCulling);
        tip("Skip chunks hidden behind mountains, using GPU occlusion queries.");
        ImGui::Checkbox("Freeze Culling", &settings.freezeCulling);
        tip("Stop moving the culling camera, then fly away to see what was culled.");
    }

    // --- Debug views ---------------------------------------------------------
    if (ImGui::CollapsingHeader("Debug Views", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::Checkbox("Wireframe", &settings.wireframe);
        tip("Draw only the triangle edges, to see how dense the mesh is.");
        ImGui::Checkbox("LOD colours", &settings.lodColours);
        tip("Colour each chunk by its detail level (red / green / blue / purple).");
        ImGui::Checkbox("V-Sync", &settings.vsync);
        tip("Cap FPS to the monitor's refresh rate. Turn off to measure real performance.");
    }

    // --- Benchmark -------------------------------------------------------------
    if (ImGui::CollapsingHeader("Benchmark", ImGuiTreeNodeFlags_DefaultOpen)) {
        ImGui::TextUnformatted(benchmark.status().c_str());

        if (benchmark.isRecordingPath()) {
            if (ImGui::Button("Stop recording"))
                benchmark.stopRecordingPath();
            tip("Save the recorded flight to assets/bench/camera_path.csv.");
        } else if (benchmark.isRunning()) {
            if (ImGui::Button("Stop benchmark"))
                benchmark.stopRuns();
            tip("Cancel the benchmark and restore your settings.");
        } else {
            if (ImGui::Button("Record path"))
                benchmark.startRecordingPath();
            tip("Start recording the camera's flight. Fly the route you want to measure,\n"
                "then press Stop. Replaces the saved path.");
            ImGui::SameLine();
            ImGui::BeginDisabled(benchmark.pathLength() == 0);
            if (ImGui::Button("Run benchmark"))
                benchmark.startRuns();
            ImGui::EndDisabled();
            tip("Replay the path 6 times (brute force, frustum, + occlusion, LOD,\n"
                                  "full Chunked, full ROAM) with V-Sync off. Writes one CSV per run\n"
                                  "to bench_results/. Your settings are restored afterwards.");
        }
    }

    ImGui::End();
}
