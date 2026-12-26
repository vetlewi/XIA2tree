// Tests for Task::Pipeline as it is used while data is recorded: entries must reach the histograms
// without waiting for a full batch, and the histograms can be read while the tasks run.

#include "doctest/doctest.h"

#include "PhysicalParam/ParticleRange.h"
#include "Tasks/Pipeline.h"

#include <histogram/Histogram1D.h>
#include <histogram/Histogram2D.h>

#include <atomic>
#include <chrono>
#include <map>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

namespace {

const char *setup = R"(
setup:
  detectors: {labr: 4, deDet: 0, eDet: 0, ppac: 0, oscarF: 0, oscarB: 0}
  crates: []
analysis:
  a0: [0]
  a1: [1]
  a2: [0]
  prompt: {lhs: -5, rhs: 5}
  background: {lhs: 50, rhs: 60}
  particle_gate: {lhs: 110, rhs: 160}
)";

// Pairs of hits in detectors 0 and 1, `i` microseconds after the start.
void PushPair(Task::EntryQueue_t &queue, int i)
{
    Entry_t e{};
    e.type = labr;
    e.timestamp = 10000LL * i;
    e.adcvalue = 100;
    e.energy = 1000;
    queue.push(e);
    e.detectorID = 1;
    e.timestamp += 20;
    queue.push(e);
}

struct RunningPipeline {
    ParticleRange range;
    OCL::ConfigManager calibration;
    OCL::UserConfiguration config;
    Task::EntryQueue_t input;
    Task::Pipeline pipeline;
    std::vector<std::thread> threads;
    bool finished = false;

    explicit RunningPipeline(const std::string &mode)
        : calibration( YAML::Load(setup) )
        , config( YAML::Load(setup), labr, CLI::sort_type::coincidence, range )
        , pipeline( input, calibration, config, Options(mode) )
    {
        for ( auto *task : pipeline.GetTasks() )
            threads.emplace_back([task]{ task->Run(); });
    }
    ~RunningPipeline() { Finish(); }

    static Task::PipelineOptions Options(const std::string &mode)
    {
        Task::PipelineOptions options;
        options.mode = mode;
        options.histograms_3d = ( mode == "sorter" ); // as in an online sort
        return options;
    }

    void Finish()
    {
        if ( finished )
            return;
        finished = true;
        input.mark_as_finish();
        for ( auto &thread : threads )
            thread.join();
    }

    //! Entries in all histograms, by name.
    std::map<std::string, long> Entries()
    {
        std::map<std::string, long> entries;
        pipeline.ReadHistograms([&entries](Histograms &histograms){
            for ( auto *h : histograms.GetAll1D() )
                entries[h->GetPath() + "/" + h->GetName()] = h->GetEntries();
            for ( auto *h : histograms.GetAll2D() )
                entries[h->GetPath() + "/" + h->GetName()] = h->GetEntries();
        });
        return entries;
    }

    bool WaitFor(const std::string &histogram, long entries)
    {
        const auto end = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while ( std::chrono::steady_clock::now() < end ){
            if ( Entries()[histogram] >= entries )
                return true;
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
        return false;
    }
};

} // namespace

TEST_CASE("Pipeline: a few entries reach the histograms after a flush")
{
    for ( const std::string mode : {"chain", "threads"} ){
        CAPTURE(mode);
        RunningPipeline p(mode);
        for ( int i = 0 ; i < 10 ; ++i )
            PushPair(p.input, i);
        p.input.flush();
        // The Buffer holds the last pair, and the Splitter the one before: something later could
        // still belong to them.
        CHECK(p.WaitFor("singles/labr/energy_labr", 18));
        CHECK(p.WaitFor("coincidence/labr/mult_labr", 8));

        // The next entries do the same, when all tasks have been waiting.
        for ( int i = 10 ; i < 20 ; ++i )
            PushPair(p.input, i);
        p.input.flush();
        CHECK(p.WaitFor("coincidence/labr/mult_labr", 18));

        p.Finish();
        CHECK(p.Entries()["singles/labr/energy_labr"] == 40);
        CHECK(p.Entries()["coincidence/labr/mult_labr"] == 20);
    }
}

TEST_CASE("Pipeline: histograms can be read and reset while they are filled")
{
    constexpr int pairs = 100'000;
    for ( const std::string mode : {"chain", "threads", "sorter"} ){
        CAPTURE(mode);
        RunningPipeline p(mode);
        std::atomic<bool> stop = false;
        long last = 0;
        bool decreased = false;
        std::thread reader([&]{
            while ( !stop ){
                const long now = p.Entries()["singles/labr/energy_labr"];
                decreased = decreased || now < last;
                last = now;
            }
        });
        for ( int i = 0 ; i < pairs ; ++i )
            PushPair(p.input, i);
        p.Finish();
        stop = true;
        reader.join();
        CHECK_FALSE(decreased);
        CHECK(p.Entries()["singles/labr/energy_labr"] == 2 * pairs);

        p.pipeline.ReadHistograms([](Histograms &h){ h.ResetAll(); });
        CHECK(p.Entries()["singles/labr/energy_labr"] == 0);
    }
}

TEST_CASE("Pipeline: 3D histograms can be left out")
{
    ParticleRange range;
    OCL::ConfigManager calibration(YAML::Load(setup));
    OCL::UserConfiguration config(YAML::Load(setup), deDet, CLI::sort_type::coincidence, range);
    Task::EntryQueue_t input;
    Task::PipelineOptions options;
    options.histograms_3d = false;
    Task::Pipeline pipeline(input, calibration, config, options);
    size_t n2d = 0, n3d = 0;
    pipeline.ReadHistograms([&](Histograms &h){ n2d += h.GetAll2D().size(); n3d += h.GetAll3D().size(); });
    CHECK(n2d > 0);
    CHECK(n3d == 0);

    options.mode = "sorter";
    CHECK_THROWS_AS(Task::Pipeline(input, calibration, config, options), std::invalid_argument);
}

TEST_CASE("Pipeline: an unknown mode is refused")
{
    CHECK_THROWS_AS(RunningPipeline("fast"), std::invalid_argument);
}
