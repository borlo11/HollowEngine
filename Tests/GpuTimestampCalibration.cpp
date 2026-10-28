// Manual timing calibration, deliberately excluded from CTest: real hardware timings have no
// portable duration threshold. There is no window, swap chain, renderer, draw or shader workload.
#include "Engine/Renderer/GpuProfiler.h"

#include <algorithm>
#include <array>
#include <charconv>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

namespace hollow {
struct GpuProfilerTestAccess {
    // Test-only observation of an already-issued boundary, not another timestamp/query.
    // Knowing this stamp has executed guarantees the subsequent CPU sleep is inside the
    // GPU timeline interval even if a Flush returned before the device began this batch.
    static HRESULT StartBoundaryReady(GpuProfiler& profiler, ID3D11DeviceContext* context) {
        if (profiler.active_ < 0) throw std::runtime_error("Calibration could not acquire a query slot.");
        std::uint64_t timestamp = 0;
        return context->GetData(profiler.slots_[static_cast<std::size_t>(profiler.active_)].timestamp[1].Get(),
            &timestamp, sizeof(timestamp), D3D11_ASYNC_GETDATA_DONOTFLUSH);
    }
};
} // namespace hollow

namespace {
using Clock = std::chrono::steady_clock;
using hollow::GpuProfiler;
using hollow::GpuTimings;

double Ms(Clock::time_point start, Clock::time_point end) {
    return std::chrono::duration<double, std::milli>(end - start).count();
}

struct Options {
    std::filesystem::path output = "build/gpu-timestamp-calibration";
    int frames = 120;
    int gapMs = 4;
};

int Integer(std::string_view input, const char* option, int minimum, int maximum) {
    int result = 0;
    const auto parsed = std::from_chars(input.data(), input.data() + input.size(), result);
    if (parsed.ec != std::errc{} || parsed.ptr != input.data() + input.size()
            || result < minimum || result > maximum) {
        throw std::invalid_argument(std::string(option) + " requires an integer in ["
            + std::to_string(minimum) + "," + std::to_string(maximum) + "].");
    }
    return result;
}

Options Parse(int argc, char** argv) {
    Options result;
    for (int index = 1; index < argc; ++index) {
        const std::string_view arg(argv[index]);
        const auto next = [&]() -> std::string_view {
            if (++index >= argc) throw std::invalid_argument("Missing value for " + std::string(arg));
            return argv[index];
        };
        if (arg == "--output") result.output = std::filesystem::path(next());
        else if (arg == "--frames") result.frames = Integer(next(), "--frames", 1, 100000);
        else if (arg == "--gap-ms") result.gapMs = Integer(next(), "--gap-ms", 0, 1000);
        else throw std::invalid_argument("Unknown calibration option: " + std::string(arg));
    }
    result.output = std::filesystem::absolute(result.output);
    return result;
}

struct Distribution {
    std::vector<double> values;
    void Add(double value) { values.push_back(value); }
    double Quantile(double fraction) const {
        auto sorted = values;
        std::sort(sorted.begin(), sorted.end());
        const double at = fraction * static_cast<double>(sorted.size() - 1);
        const auto low = static_cast<std::size_t>(std::floor(at));
        const auto high = static_cast<std::size_t>(std::ceil(at));
        return sorted[low] + (sorted[high] - sorted[low]) * (at - static_cast<double>(low));
    }
};

void WriteDistribution(std::ostream& output, const Distribution& values) {
    if (values.values.empty()) output << ",,";
    else output << ',' << values.Quantile(.5) << ',' << values.Quantile(.95);
}

void Check(HRESULT status, const char* operation) {
    if (FAILED(status)) throw std::runtime_error(std::string(operation) + " failed, HRESULT="
        + std::to_string(static_cast<long>(status)));
}

struct CpuRecord {
    std::uint64_t id = 0;
    double gapMs = 0;
    double startReadyWaitMs = 0;
    double completionWaitMs = 0;
    double cpuFrameMs = 0;
    std::optional<GpuTimings> gpu;
};

void Calibrate(const Options& options, std::ostream& log) {
    Microsoft::WRL::ComPtr<ID3D11Device> device;
    Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
    D3D_FEATURE_LEVEL feature{};
    Check(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr, 0, nullptr, 0,
        D3D11_SDK_VERSION, device.GetAddressOf(), &feature, context.GetAddressOf()), "Create hardware device");
    log << "D3D hardware feature level=" << static_cast<unsigned>(feature)
        << "; no window, swap chain, renderer, draw calls, post-processing or shader workload.\n"
        << "Each iteration uses the production profiler's four timestamp boundaries and one disjoint query.\n"
        << "After Begin/Mark(1), Flush submits the first boundaries; DONOTFLUSH polling confirms boundary 1 executed.\n"
        << "No added GPU timestamp or event query is used for this readiness observation.\n"
        << "All modes perform this same readiness observation; its CPU wait is separately recorded.\n"
        << "inside_gap sleeps after confirmed GPU start; outside_gap sleeps before Begin.\n"
        << "CPU sleeps, readiness waits and completion waits are measured, never subtracted from GPU samples.\n"
        << "A final Flush submits each interval; nonblocking Poll/Consume uses a 5 s completion deadline.\n"
        << "No duration threshold, expected 4 ms filter, trimming or physical GPU-busy assertion is applied.\n";

    std::ofstream frames(options.output / "calibration-frames.csv");
    std::ofstream summary(options.output / "calibration-summary.csv");
    if (!frames || !summary) throw std::runtime_error("Cannot create calibration CSV files.");
    frames << std::fixed << std::setprecision(9);
    summary << std::fixed << std::setprecision(9);
    frames << "mode,iteration,source_frame_id,requested_gap_ms,cpu_gap_ms,start_ready_wait_ms,completion_wait_ms,cpu_frame_ms,valid,frequency,tick_start,tick_shadow_end,tick_scene_end,tick_post_end,gpu_ms,shadow_ms,scene_ms,post_ms\n";
    summary << "mode,iterations,valid_samples,missing_samples,cpu_gap_median_ms,cpu_gap_p95_ms,start_ready_wait_median_ms,start_ready_wait_p95_ms,completion_wait_median_ms,completion_wait_p95_ms,cpu_frame_median_ms,cpu_frame_p95_ms,gpu_median_ms,gpu_p95_ms,shadow_median_ms,shadow_p95_ms,scene_median_ms,scene_p95_ms,post_median_ms,post_p95_ms,attempted,submitted,completed,consumed,no_slot,disjoint,invalid,query_errors,overflow,pending,queued,unassociated,duplicates,last_query_hresult\n";

    for (const std::string_view mode : {"no_gap", "inside_gap", "outside_gap"}) {
        GpuProfiler profiler;
        profiler.Enable(device.Get(), true);
        std::vector<CpuRecord> records;
        records.reserve(static_cast<std::size_t>(options.frames));
        std::vector<GpuTimings> completions;
        completions.reserve(static_cast<std::size_t>(options.frames));
        std::array<GpuTimings, 256> batch{};
        const auto collect = [&]() {
            profiler.Poll(context.Get());
            for (;;) {
                const auto count = profiler.ConsumeCompleted(batch);
                if (count == 0) break;
                completions.insert(completions.end(), batch.begin(), batch.begin() + static_cast<std::ptrdiff_t>(count));
            }
        };
        for (int iteration = 0; iteration < options.frames; ++iteration) {
            CpuRecord row;
            const auto frameStart = Clock::now();
            if (mode == "outside_gap") {
                const auto gapStart = Clock::now();
                std::this_thread::sleep_for(std::chrono::milliseconds(options.gapMs));
                row.gapMs = Ms(gapStart, Clock::now());
            }
            profiler.BeginFrame(context.Get());
            row.id = profiler.CurrentFrameId();
            profiler.Mark(context.Get(), 1);
            context->Flush();
            const auto readyStart = Clock::now();
            const auto readyDeadline = readyStart + std::chrono::seconds(5);
            for (;;) {
                const HRESULT ready = hollow::GpuProfilerTestAccess::StartBoundaryReady(profiler, context.Get());
                Check(ready, "Read first timestamp readiness");
                if (ready == S_OK) break;
                if (ready != S_FALSE) throw std::runtime_error("Unexpected timestamp readiness status.");
                if (Clock::now() >= readyDeadline) throw std::runtime_error("Start timestamp readiness deadline exceeded.");
                std::this_thread::yield();
            }
            row.startReadyWaitMs = Ms(readyStart, Clock::now());
            if (mode == "inside_gap") {
                const auto gapStart = Clock::now();
                std::this_thread::sleep_for(std::chrono::milliseconds(options.gapMs));
                row.gapMs = Ms(gapStart, Clock::now());
            }
            profiler.Mark(context.Get(), 2);
            profiler.Mark(context.Get(), 3);
            profiler.EndFrame(context.Get());
            context->Flush();
            const auto completionStart = Clock::now();
            const auto completionDeadline = completionStart + std::chrono::seconds(5);
            do {
                collect();
                if (profiler.Statistics().pendingQueries == 0) break;
                if (Clock::now() >= completionDeadline) throw std::runtime_error("Calibration completion deadline exceeded.");
                std::this_thread::yield();
            } while (true);
            row.completionWaitMs = Ms(completionStart, Clock::now());
            row.cpuFrameMs = Ms(frameStart, Clock::now());
            records.push_back(row);
        }
        // A separate tail drain also documents that no later frame is needed to publish samples.
        context->Flush();
        collect();
        const auto statistics = profiler.Statistics();
        std::uint64_t unassociated = 0, duplicates = 0;
        for (const auto& gpu : completions) {
            if (gpu.frameId == 0 || gpu.frameId > records.size()) { ++unassociated; continue; }
            auto& row = records[static_cast<std::size_t>(gpu.frameId - 1)];
            if (row.id != gpu.frameId) { ++unassociated; continue; }
            if (row.gpu) { ++duplicates; continue; }
            row.gpu = gpu;
        }
        Distribution gap, startReady, completionWait, cpuFrame, gpuTotal, shadow, scene, post;
        for (std::size_t index = 0; index < records.size(); ++index) {
            const auto& row = records[index];
            gap.Add(row.gapMs); startReady.Add(row.startReadyWaitMs);
            completionWait.Add(row.completionWaitMs); cpuFrame.Add(row.cpuFrameMs);
            frames << mode << ',' << index << ',' << row.id << ',' << (mode == "no_gap" ? 0 : options.gapMs)
                << ',' << row.gapMs << ',' << row.startReadyWaitMs << ',' << row.completionWaitMs << ',' << row.cpuFrameMs;
            if (row.gpu) {
                const auto& gpu = *row.gpu;
                frames << ",1," << gpu.frequency;
                for (const auto tick : gpu.timestamps) frames << ',' << tick;
                frames << ',' << gpu.totalMs << ',' << gpu.shadowMs << ',' << gpu.sceneMs << ',' << gpu.postMs;
                gpuTotal.Add(gpu.totalMs); shadow.Add(gpu.shadowMs); scene.Add(gpu.sceneMs); post.Add(gpu.postMs);
            } else frames << ",0,,,,,,,,,";
            frames << '\n';
        }
        summary << mode << ',' << records.size() << ',' << gpuTotal.values.size() << ',' << (records.size() - gpuTotal.values.size());
        for (const auto* values : {&gap, &startReady, &completionWait, &cpuFrame, &gpuTotal, &shadow, &scene, &post}) WriteDistribution(summary, *values);
        summary << ',' << statistics.attemptedFrames << ',' << statistics.submittedFrames << ',' << statistics.completedSamples
            << ',' << statistics.consumedSamples << ',' << statistics.skippedNoSlot << ',' << statistics.disjointSamples
            << ',' << statistics.invalidSamples << ',' << statistics.queryErrors << ',' << statistics.queueOverflowSamples
            << ',' << statistics.pendingQueries << ',' << statistics.queuedSamples << ',' << unassociated << ',' << duplicates
            << ',' << static_cast<long>(statistics.lastQueryError) << '\n';
        log << mode << ": valid=" << gpuTotal.values.size() << '/' << records.size() << "; CPU gap median/P95="
            << gap.Quantile(.5) << '/' << gap.Quantile(.95) << " ms; GPU elapsed median/P95=";
        if (gpuTotal.values.empty()) log << "unavailable";
        else log << gpuTotal.Quantile(.5) << '/' << gpuTotal.Quantile(.95) << " ms";
        log << "; query errors=" << statistics.queryErrors << "; disjoint=" << statistics.disjointSamples
            << "; invalid=" << statistics.invalidSamples << "; pending=" << statistics.pendingQueries << '\n';
        std::cout << mode << ": " << gpuTotal.values.size() << '/' << records.size() << " valid samples\n";
        frames.flush(); summary.flush(); log.flush();
        if (!frames || !summary || !log) throw std::runtime_error("Calibration evidence write failed.");
        if (statistics.queryErrors || statistics.invalidSamples || statistics.queueOverflowSamples || statistics.pendingQueries
                || statistics.queuedSamples || unassociated || duplicates) {
            throw std::runtime_error("Calibration query validation failed; CSV evidence retained.");
        }
        profiler.Enable(device.Get(), false);
    }
}
} // namespace

int main(int argc, char** argv) {
    std::ofstream log;
    try {
        if (argc == 2 && std::string_view(argv[1]) == "--help") {
            std::cout << "GpuTimestampCalibration [--output DIR] [--frames N] [--gap-ms N]\n"
                << "Defaults: 120 iterations per mode, 4 ms requested CPU sleep; no rendering or swap chain.\n";
            return EXIT_SUCCESS;
        }
        const auto options = Parse(argc, argv);
        std::filesystem::create_directories(options.output);
        log.open(options.output / "calibration.log");
        if (!log) throw std::runtime_error("Cannot create calibration log.");
        log << std::fixed << std::setprecision(9);
        Calibrate(options, log);
        log << "Calibration completed. Inspect raw distributions; successful collection is not a timing threshold assertion.\n";
        return EXIT_SUCCESS;
    } catch (const std::exception& error) {
        if (log) log << "FAIL: " << error.what() << '\n';
        std::cerr << "FAIL: GPU timestamp calibration: " << error.what() << '\n';
        return EXIT_FAILURE;
    }
}
