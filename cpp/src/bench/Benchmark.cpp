// =============================================================================
//  Benchmark.cpp   -  Owner: Role C
//
//  Camera path record/replay + one CSV row per frame (plan Section 7).
// =============================================================================
#include "bench/Benchmark.h"
#include "core/Camera.h"
#include "core/Paths.h"
#include "core/Stats.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

static const char* RESULTS_DIR = "bench_results";
static const int   WARMUP_FRAMES = 30;   // frames at the path's start before measuring (lets FPS settle)

// The 6 runs from the plan's Section 7 table.
struct RunConfig { const char* name; Mode mode; bool lod, frustum, occlusion; };
static const RunConfig RUNS[] = {
    { "1_brute_force",       Mode::Chunked, false, false, false },   // baseline: ~2.1 M triangles
    { "2_frustum",           Mode::Chunked, false, true,  false },   // frustum culling alone
    { "3_frustum_occlusion", Mode::Chunked, false, true,  true  },   // + occlusion culling
    { "4_chunked_lod",       Mode::Chunked, true,  false, false },   // LOD alone
    { "5_chunked_full",      Mode::Chunked, true,  true,  true  },   // full system (Chunked)
    { "6_roam_full",         Mode::Roam,    true,  true,  true  },   // full system (ROAM)
    { "7_roam_gpu_full",     Mode::RoamGpu, true,  true,  true  },   // full system (ROAM on the GPU, experiment)
};
static const int RUN_COUNT = sizeof(RUNS) / sizeof(RUNS[0]);

void Benchmark::setMap(const std::string& heightmapFile) {
    m_pathFile = "assets/bench/camera_path_" + std::filesystem::path(heightmapFile).stem().string() + ".csv";
}

// ---------------------------------------------------------------- panel buttons

void Benchmark::startRecordingPath() {
    if (m_running) return;
    m_path.clear();
    m_recordingPath = true;
    m_lastMessage = "";
}

void Benchmark::stopRecordingPath() {
    m_recordingPath = false;
    savePath();
}

void Benchmark::startRuns() {
    if (!m_path.empty() && !m_recordingPath && !m_running)
        m_startRequested = true;   // started in update(), which has the settings
}

void Benchmark::stopRuns() {
    if (m_running)
        m_stopRequested = true;
}

std::string Benchmark::status() const {
    char text[160];
    if (m_recordingPath)
        std::snprintf(text, sizeof(text), "Recording path: %d frames", pathLength());
    else if (m_running && m_frame < 0)
        std::snprintf(text, sizeof(text), "Run %d/%d %s: warming up", m_run + 1, RUN_COUNT, RUNS[m_run].name);
    else if (m_running)
        std::snprintf(text, sizeof(text), "Run %d/%d %s: frame %d/%d",
                      m_run + 1, RUN_COUNT, RUNS[m_run].name, m_frame, pathLength());
    else if (!m_lastMessage.empty())
        return m_lastMessage;
    else
        std::snprintf(text, sizeof(text), "Path: %d frames", pathLength());
    return text;
}

// ---------------------------------------------------------------- every frame

void Benchmark::update(Camera& camera, Settings& settings) {
    if (!m_pathLoaded) {
        loadPath();
        m_pathLoaded = true;
    }

    if (m_recordingPath) {
        m_path.push_back({ camera.position.x, camera.position.y, camera.position.z,
                           camera.yawDegrees, camera.pitchDegrees });
        return;
    }

    if (m_startRequested) {
        m_startRequested = false;
        m_savedSettings = settings;
        m_running = true;
        m_run = 0;
        m_frame = -WARMUP_FRAMES;
        m_rows.clear();
    }
    if (!m_running)
        return;

    if (m_stopRequested) {
        m_stopRequested = false;
        m_running = false;
        settings = m_savedSettings;
        m_lastMessage = "Benchmark stopped";
        return;
    }
    if (m_frame >= pathLength()) {
        finishRun(settings);
        if (!m_running)
            return;
    }

    // Apply this run's configuration (every frame, so the panel can't change it mid-run).
    const RunConfig& run = RUNS[m_run];
    settings.mode             = run.mode;
    settings.lodEnabled       = run.lod;
    settings.frustumCulling   = run.frustum;
    settings.occlusionCulling = run.occlusion;
    settings.freezeCulling    = false;
    settings.vsync            = false;   // so FPS is not capped at the monitor rate

    // Put the camera on the path (warm-up frames stay on the first pose).
    const Pose& p = m_path[m_frame < 0 ? 0 : m_frame];
    camera.position     = glm::vec3(p.x, p.y, p.z);
    camera.yawDegrees   = p.yaw;
    camera.pitchDegrees = p.pitch;
}

void Benchmark::record(const Stats& stats) {
    if (!m_running)
        return;
    if (m_frame >= 0)
        m_rows.push_back({ m_frame, stats.frameMs, stats.fps, stats.triangles, stats.drawCalls,
                           stats.chunksFrustumCulled, stats.chunksOccluded, stats.lodUpdateMs });
    ++m_frame;
}

// Writes the finished run's CSV, then moves on to the next run (or ends).
void Benchmark::finishRun(Settings& settings) {
    std::filesystem::create_directories(projectPath(RESULTS_DIR));
    writeCsv(projectPath(std::string(RESULTS_DIR) + "/" + RUNS[m_run].name + ".csv"));

    m_rows.clear();
    m_frame = -WARMUP_FRAMES;
    if (++m_run < RUN_COUNT)
        return;

    m_running = false;
    settings = m_savedSettings;
    m_lastMessage = "Done: " + std::to_string(RUN_COUNT) + " CSV files in " + RESULTS_DIR + "/";
    std::printf("[Benchmark] %s\n", m_lastMessage.c_str());
}

// ---------------------------------------------------------------- files

void Benchmark::writeCsv(const std::string& path) const {
    std::ofstream out(path);
    out << "frame,frameMs,fps,triangles,drawCalls,chunksFrustumCulled,chunksOccluded,lodUpdateMs\n";
    for (const Row& r : m_rows)
        out << r.frame << ',' << r.frameMs << ',' << r.fps << ',' << r.triangles << ',' << r.drawCalls << ','
            << r.frustumCulled << ',' << r.occluded << ',' << r.lodUpdateMs << '\n';
    std::printf("[Benchmark] wrote %s (%zu frames)\n", path.c_str(), m_rows.size());
}

// One line per frame: x,y,z,yaw,pitch
void Benchmark::savePath() const {
    const std::string path = projectPath(m_pathFile);
    std::filesystem::create_directories(std::filesystem::path(path).parent_path());
    std::ofstream out(path);
    out << "x,y,z,yaw,pitch\n";
    for (const Pose& p : m_path)
        out << p.x << ',' << p.y << ',' << p.z << ',' << p.yaw << ',' << p.pitch << '\n';
    std::printf("[Benchmark] saved camera path (%zu frames) to %s\n", m_path.size(), path.c_str());
}

void Benchmark::loadPath() {
    std::ifstream in(projectPath(m_pathFile));
    if (!in)
        return;   // no path recorded yet
    std::string line;
    std::getline(in, line);   // header
    while (std::getline(in, line)) {
        Pose p{};
        char comma;
        std::istringstream row(line);
        if (row >> p.x >> comma >> p.y >> comma >> p.z >> comma >> p.yaw >> comma >> p.pitch)
            m_path.push_back(p);
    }
    std::printf("[Benchmark] loaded camera path (%zu frames)\n", m_path.size());
}
