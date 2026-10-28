#include "GpuProfilingBenchmark.h"
#include "AshValleyVisualAccess.h"
#include "RendererTestAccess.h"

#include <SDL3/SDL.h>
#include <algorithm>
#include <array>
#include <chrono>
#include <cctype>
#include <cmath>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <optional>
#include <stdexcept>
#include <vector>

namespace hollow::test {
namespace {
using Clock=std::chrono::steady_clock;
double Ms(Clock::time_point a,Clock::time_point b) {return std::chrono::duration<double,std::milli>(b-a).count();}
struct Distribution {
    std::vector<double> values;
    void Add(double v){values.push_back(v);}
    double Mean() const {return std::accumulate(values.begin(),values.end(),0.0)/static_cast<double>(values.size());}
    double Q(double f) const {
        auto copy=values;std::sort(copy.begin(),copy.end());const double p=f*static_cast<double>(copy.size()-1);
        const auto lo=static_cast<std::size_t>(std::floor(p)),hi=static_cast<std::size_t>(std::ceil(p));
        return copy[lo]+(copy[hi]-copy[lo])*(p-static_cast<double>(lo));
    }
};
void Write(std::ostream& out,const Distribution& d) {
    if(d.values.empty())out<<",,,";else out<<','<<d.Mean()<<','<<d.Q(.5)<<','<<d.Q(.95);
}
void Poll(Application& app) {
    SDL_Event event{};
    while(SDL_PollEvent(&event)) {
        if(event.type==SDL_EVENT_QUIT || event.type==SDL_EVENT_WINDOW_CLOSE_REQUESTED)throw std::runtime_error("Benchmark interrupted.");
        app.InputState().HandleEvent(event);
    }
    app.InputState().Update();static_cast<void>(app.Assets().PollHotReload());
}
struct CpuRecord {
    std::uint64_t id=0;
    double work=0,update=0,prepare=0,draw=0,present=0,flush=0,wait=0,pace=0,frame=0,interval=0;
    RendererStats stats;
    std::optional<GpuTimings> gpu;
    std::uint64_t completedAt=0;
};
struct Completion {GpuTimings gpu;std::uint64_t availableAt;};
}

void RunGpuBenchmark(game::AshValleyGame& game,Application& app,const RuntimeConfig& config,
        const GpuBenchmarkOptions& options,std::span<const GpuBenchmarkView> views,std::ostream& log) {
    auto& renderer=app.Renderer();
    std::ofstream frames(options.output/"benchmark-frames.csv"),summary(options.output/"benchmark-summary.csv"),
        raw(options.output/"gpu-samples.csv");
    if(!frames||!summary||!raw)throw std::runtime_error("Cannot write profiling evidence.");
    for(auto* out:{&frames,&summary,&raw})*out<<std::fixed<<std::setprecision(6);
    frames<<"view,quality,mode,empty,vsync,cap_hz,frame,source_frame_id,cpu_ms,update_ms,prepare_ms,cpu_draw_ms,present_ms,flush_ms,gpu_wait_ms,pace_wait_ms,cpu_frame_ms,cpu_interval_ms,gpu_frame_id,gpu_ms,gpu_shadow_ms,gpu_scene_ms,gpu_post_ms,gpu_completed_at,query_latency_frames,submitted,visible,culled,shadow_items,color_calls,shadow_calls,color_triangles,shadow_triangles\n";
    raw<<"view,quality,mode,phase,source_frame_id,completed_at_cpu_frame,frequency,tick_start,tick_shadow_end,tick_scene_end,tick_post_end,gpu_ms,shadow_ms,scene_ms,post_ms\n";
    summary<<"view,quality,mode,empty,vsync,cap_hz,width,height,warmup_frames,cpu_samples,gpu_samples,cpu_mean_ms,cpu_median_ms,cpu_p95_ms,gpu_mean_ms,gpu_median_ms,gpu_p95_ms,gpu_shadow_mean_ms,gpu_shadow_median_ms,gpu_shadow_p95_ms,gpu_scene_mean_ms,gpu_scene_median_ms,gpu_scene_p95_ms,gpu_post_mean_ms,gpu_post_median_ms,gpu_post_p95_ms,draw_mean_ms,draw_median_ms,draw_p95_ms,present_mean_ms,present_median_ms,present_p95_ms,cpu_frame_mean_ms,cpu_frame_median_ms,cpu_frame_p95_ms,cpu_interval_mean_ms,cpu_interval_median_ms,cpu_interval_p95_ms,wait_mean_ms,wait_median_ms,wait_p95_ms,pace_mean_ms,pace_median_ms,pace_p95_ms,color_calls_mean,shadow_calls_mean,color_triangles_mean,shadow_triangles_mean,attempted,query_submitted,query_completed,query_consumed,skipped_no_slot,disjoint,invalid,query_errors,queue_overflow,pending_after_drain,queued_after_drain,measured_missing,unassociated,duplicate_samples,invalid_phases,drain_ms\n";
    const auto target=RendererTestAccess::CreateBenchmarkTarget(renderer);
    game.SetLightingPreset(game::LightingPreset::GoldenHour);
    for(const auto quality:{game::VisualQuality::Low,game::VisualQuality::Medium,game::VisualQuality::High}) {
        std::string qualityText(game::QualityName(quality));
        auto lower=qualityText;std::transform(lower.begin(),lower.end(),lower.begin(),[](char c){return static_cast<char>(std::tolower(static_cast<unsigned char>(c)));});
        if(options.quality!="all"&&options.quality!=lower)continue;
        game.SetVisualQuality(quality);
        for(const auto& view:views) {
            if(options.view!="all"&&options.view!=view.name)continue;
            game::AshValleyVisualAccess::ResetLodHistory(game);
            renderer.SetGpuTimingEnabled(false);renderer.SetGpuTimingEnabled(true);
            std::vector<CpuRecord> records;records.reserve(static_cast<std::size_t>(options.frames));
            std::vector<Completion> completed;completed.reserve(static_cast<std::size_t>(options.frames+options.warmup));
            std::array<GpuTimings,256> batch{};
            const auto collect=[&] {
                renderer.PollGpuTimings();
                for(;;) {
                    const auto count=renderer.ConsumeGpuTimings(batch);
                    if(count==0)break;
                    for(std::size_t i=0;i<count;++i)completed.push_back({batch[i],renderer.CurrentGpuFrameId()});
                }
            };
            const auto drain=[&] {
                // Explicit submission only at a diagnostic boundary. Poll never flushes or
                // stalls the context; the bounded CPU wait is outside GPU timestamp scopes.
                RendererTestAccess::FlushBenchmark(renderer);
                const auto deadline=Clock::now()+std::chrono::seconds(5);
                do {collect();if(renderer.GpuTimingStatistics().pendingQueries==0)break;SDL_DelayPrecise(100'000);}while(Clock::now()<deadline);
            };
            std::optional<Clock::time_point> previousStart;
            for(int frame=-options.warmup;frame<options.frames;++frame) {
                const auto start=Clock::now();
                Poll(app);game.Tick(1.0/60.0,{});game::AshValleyVisualAccess::SetTime(game,5);
                game::AshValleyVisualAccess::SetView(game,view.eye,view.yaw,view.pitch);
                const auto updated=Clock::now();const auto prepared=game.PrepareFrame();const auto ready=Clock::now();
                const auto items=options.empty?std::span<const RenderItem>{}:prepared.items;
                if(options.mode=="presented") {
                    if(!renderer.RenderFrame(config.clearColor,items,*prepared.frame,*prepared.lighting))throw std::runtime_error("Benchmark frame not presented; window hidden/occluded.");
                } else RendererTestAccess::DrawBenchmarkOffscreen(renderer,target,config.clearColor,items,*prepared.frame,*prepared.lighting);
                const auto beforeFlush=Clock::now();
                if(options.mode!="presented")RendererTestAccess::FlushBenchmark(renderer);
                const auto end=Clock::now();
                if(frame==-options.warmup) {
                    const auto viewport=RendererTestAccess::Snapshot(renderer);
                    if(viewport.viewportWidth!=1920||viewport.viewportHeight!=1080)throw std::runtime_error("Actual benchmark viewport differs from 1920x1080.");
                }
                CpuRecord row;row.id=renderer.CurrentGpuFrameId();row.work=Ms(start,end);row.update=Ms(start,updated);row.prepare=Ms(updated,ready);
                row.stats=renderer.Stats();row.draw=row.stats.cpuDrawMs;row.present=row.stats.cpuPresentMs;row.flush=options.mode=="presented"?0:Ms(beforeFlush,end);
                const auto waitStart=Clock::now();
                if(options.mode=="serialized")drain();else collect();
                const auto waitEnd=Clock::now();row.wait=options.mode=="serialized"?Ms(waitStart,waitEnd):0;
                if(options.capHz>0) {
                    const auto targetTime=start+std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0/options.capHz));
                    const auto remaining=targetTime-Clock::now();
                    if(remaining>Clock::duration::zero())SDL_DelayPrecise(static_cast<Uint64>(std::chrono::duration_cast<std::chrono::nanoseconds>(remaining).count()));
                }
                row.pace=options.capHz>0?Ms(waitEnd,Clock::now()):0;row.frame=Ms(start,Clock::now());row.interval=previousStart?Ms(*previousStart,start):row.frame;
                previousStart=start;
                if(frame>=0)records.push_back(row);
            }
            const auto drainStart=Clock::now();drain();const double drainMs=Ms(drainStart,Clock::now());
            const auto telemetry=renderer.GpuTimingStatistics();
            std::uint64_t duplicates=0,unassociated=0;
            const auto first=records.front().id,last=records.back().id;
            for(const auto& done:completed) {
                const auto& g=done.gpu;
                raw<<view.name<<','<<qualityText<<','<<options.mode<<','<<(g.frameId<first?"warmup":"measured")<<','<<g.frameId<<','<<done.availableAt<<','<<g.frequency;
                for(const auto tick:g.timestamps)raw<<','<<tick;
                raw<<','<<g.totalMs<<','<<g.shadowMs<<','<<g.sceneMs<<','<<g.postMs<<'\n';
                if(g.frameId<first)continue;
                if(g.frameId>last){++unassociated;continue;}
                auto& row=records[static_cast<std::size_t>(g.frameId-first)];
                if(row.id!=g.frameId){++unassociated;continue;}
                if(row.gpu){++duplicates;continue;}
                row.gpu=g;row.completedAt=done.availableAt;
            }
            Distribution cpu,gpu,shadow,scene,post,draw,present,fullFrame,interval,wait,pace;
            std::array<Distribution,4> counters;
            for(std::size_t i=0;i<records.size();++i) {
                const auto& r=records[i];const auto& s=r.stats;
                cpu.Add(r.work);draw.Add(r.draw);present.Add(r.present);fullFrame.Add(r.frame);interval.Add(r.interval);wait.Add(r.wait);pace.Add(r.pace);
                frames<<view.name<<','<<qualityText<<','<<options.mode<<','<<options.empty<<','<<options.vsync<<','<<options.capHz<<','<<i<<','<<r.id<<','<<r.work<<','<<r.update<<','<<r.prepare<<','<<r.draw<<','<<r.present<<','<<r.flush<<','<<r.wait<<','<<r.pace<<','<<r.frame<<','<<r.interval;
                if(r.gpu) {
                    const auto& g=*r.gpu;gpu.Add(g.totalMs);shadow.Add(g.shadowMs);scene.Add(g.sceneMs);post.Add(g.postMs);
                    frames<<','<<g.frameId<<','<<g.totalMs<<','<<g.shadowMs<<','<<g.sceneMs<<','<<g.postMs<<','<<r.completedAt<<','<<(r.completedAt-g.frameId);
                }else frames<<",,,,,,,";
                frames<<','<<s.submittedItems<<','<<s.visibleItems<<','<<s.culledItems<<','<<s.shadowItems<<','<<s.colorDrawCalls<<','<<s.shadowDrawCalls<<','<<s.colorTriangles<<','<<s.shadowTriangles<<'\n';
                const std::array<double,4> c{static_cast<double>(s.colorDrawCalls),static_cast<double>(s.shadowDrawCalls),static_cast<double>(s.colorTriangles),static_cast<double>(s.shadowTriangles)};
                for(std::size_t j=0;j<c.size();++j)counters[j].Add(c[j]);
            }
            summary<<view.name<<','<<qualityText<<','<<options.mode<<','<<options.empty<<','<<options.vsync<<','<<options.capHz<<",1920,1080,"<<options.warmup<<','<<records.size()<<','<<gpu.values.size();
            for(const auto* d:{&cpu,&gpu,&shadow,&scene,&post,&draw,&present,&fullFrame,&interval,&wait,&pace})Write(summary,*d);
            for(const auto& c:counters)summary<<','<<c.Mean();
            summary<<','<<telemetry.attemptedFrames<<','<<telemetry.submittedFrames<<','<<telemetry.completedSamples<<','<<telemetry.consumedSamples<<','<<telemetry.skippedNoSlot<<','<<telemetry.disjointSamples<<','<<telemetry.invalidSamples<<','<<telemetry.queryErrors<<','<<telemetry.queueOverflowSamples<<','<<telemetry.pendingQueries<<','<<telemetry.queuedSamples<<','<<(records.size()-gpu.values.size())<<','<<unassociated<<','<<duplicates<<','<<telemetry.invalidPhaseCalls<<','<<drainMs<<'\n';
            bool layer=false;const auto messages=RendererTestAccess::TakeDebugMessages(renderer,layer);
            log<<view.name<<'/'<<qualityText<<" debug_layer="<<layer<<" D3D11_warnings_errors="<<messages.size()<<" attempts="<<telemetry.attemptedFrames<<" valid="<<telemetry.completedSamples<<" measured_valid="<<gpu.values.size()<<" missing="<<(records.size()-gpu.values.size())<<" pending="<<telemetry.pendingQueries<<" no_slot="<<telemetry.skippedNoSlot<<" query_errors="<<telemetry.queryErrors<<" invalid="<<telemetry.invalidSamples<<" disjoint="<<telemetry.disjointSamples<<" overflow="<<telemetry.queueOverflowSamples<<'\n';
            for(const auto& message:messages)log<<message<<'\n';
            if(!messages.empty()||telemetry.queryErrors||telemetry.invalidSamples||telemetry.queueOverflowSamples||telemetry.pendingQueries||duplicates||unassociated||telemetry.invalidPhaseCalls)throw std::runtime_error("Profiling diagnostic failure; evidence retained.");
            std::cout<<view.name<<" / "<<qualityText<<" / "<<options.mode<<": CPU median/p95 "<<cpu.Q(.5)<<'/'<<cpu.Q(.95)<<" ms; GPU ";
            if(gpu.values.empty())std::cout<<"unavailable";else std::cout<<gpu.Q(.5)<<'/'<<gpu.Q(.95)<<" ms, "<<gpu.values.size()<<'/'<<records.size()<<" valid";
            std::cout<<"; Present median "<<present.Q(.5)<<" ms; pending "<<telemetry.pendingQueries<<std::endl;
            renderer.SetGpuTimingEnabled(false);
            if(!frames||!summary||!raw)throw std::runtime_error("Profiling evidence write failed.");
        }
    }
}
} // namespace hollow::test
