#pragma once
// =============================================================================
//  Benchmark  -  records a camera path, replays it, and writes one CSV row per
//                frame so every configuration is measured on the SAME flight.
//                (plan Section 7)
//
//  Owner: Role C.   Charts are made afterwards by bench/plot_results.py.
//
//  How it works:
//    1. "Record path": every frame, the camera's position + angles are saved.
//       "Stop" writes them to assets/bench/camera_path_<map>.csv, one file per
//       heightmap (commit it, so the whole team measures on the same path).
//    2. "Run benchmark": replays that path 6 times, once per configuration in
//       the plan's table (brute force ... ROAM), with V-Sync off.  Each run
//       writes bench_results/<run name>.csv.  Your settings are restored after.
//
//  main.cpp calls update() right after moving the camera, and record() at the
//  end of the frame.
// =============================================================================
#include <string>
#include <vector>
#include "core/Settings.h"

class Camera;
struct Stats;

class Benchmark {
public:
    // Picks the path file for this heightmap: "assets/heightmaps/demo_2049.png"
    // uses "assets/bench/camera_path_demo_2049.csv".  Call once, before update().
    void setMap(const std::string& heightmapFile);

    // Every frame, after the camera moved: records the path, or (during a
    // benchmark) puts the camera on the path and applies the run's settings.
    void update(Camera& camera, Settings& settings);

    // Every frame, at the end.  Does nothing unless a benchmark is running.
    void record(const Stats& stats);

    // --- Called by the panel buttons ---
    void startRecordingPath();
    void stopRecordingPath();
    void startRuns();
    void stopRuns();

    // --- For the panel to show progress ---
    bool isRunning() const { return m_running; }
    bool isRecordingPath() const { return m_recordingPath; }
    int  pathLength() const { return (int)m_path.size(); }
    std::string status() const;

private:
    struct Pose { float x, y, z, yaw, pitch; };
    struct Row  { int frame; float frameMs, fps; int triangles, drawCalls, frustumCulled, occluded; float lodUpdateMs; };

    void loadPath();
    void savePath() const;
    void finishRun(Settings& settings);
    void writeCsv(const std::string& path) const;

    std::string m_pathFile = "assets/bench/camera_path_test_1025.csv";
    std::vector<Pose> m_path;
    bool m_pathLoaded = false;
    bool m_recordingPath = false;

    bool m_running = false;
    bool m_startRequested = false;
    bool m_stopRequested = false;
    int  m_run = 0;              // index into the RUNS table
    int  m_frame = 0;            // frame inside the run; negative = warm-up (not recorded)
    std::vector<Row> m_rows;     // the current run's CSV rows
    Settings m_savedSettings;    // the user's settings, restored when the benchmark ends
    std::string m_lastMessage;   // e.g. "Done: 6 CSV files in bench_results/"
};
