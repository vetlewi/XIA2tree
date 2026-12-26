#include "Pipeline.h"

#include "Coincidence.h"
#include "ParticleAnalysis.h"
#include "Sort.h"
#include "StepTask.h"
#include "TreeWriter.h"
#include "UserSortStep.h"

#include <stdexcept>
#include <utility>

using namespace Task;

// The raw stream is time-ordered; only the per-channel time_shift reorders entries, by
// at most its spread. The margin covers the CFD fraction (measured excess <= 24 ns).
constexpr double buffer_margin_ns = 100;

Pipeline::Pipeline(EntryQueue_t &input, const OCL::ConfigManager &calibration,
                   const OCL::UserConfiguration &config, const PipelineOptions &options)
    : buffer( input, calibration.GetTimeShiftSpread() + buffer_margin_ns )
    // Singles see every time-ordered entry once, before grouping and triggering.
    , singles( buffer.GetQueue(), config )
    , splitter( singles.GetQueue(), options.split_time )
    , trigger( splitter.GetQueue(), options.coincidence_time, config.GetTrigger(), config.GetSortType() )
{
    if ( options.mode != "chain" && options.mode != "threads" && options.mode != "sorter" )
        throw std::invalid_argument("Unknown mode " + options.mode);
    if ( options.mode == "sorter" && !options.histograms_3d )
        throw std::invalid_argument("The mode sorter always has 3D histograms");

    histogram_readers.emplace_back([this](const auto &reader){ singles.ReadHistograms(reader); });
    const char *user_sort = options.user_sort.empty() ? nullptr : options.user_sort.c_str();

    if ( options.mode == "sorter" ){
        auto s = std::make_unique<Sorter>(trigger.GetQueue(), config, options.tree, options.keep_traces, user_sort);
        histogram_readers.emplace_back([s = s.get()](const auto &reader){ s->ReadHistograms(reader); });
        analysis.push_back(std::move(s));
        return;
    }

    // The steps in the order they see the events. Each group runs in its own thread, so
    // moving a step to another thread or changing the order is done here only.
    std::vector<StepGroup> groups(1);
    auto add = [&groups](std::unique_ptr<EventStep> step, bool new_thread){
        if ( new_thread )
            groups.emplace_back();
        groups.back().push_back(std::move(step));
    };
    const bool threads = options.mode == "threads";
    if ( options.tree ){ // every event, and always in its own thread
        add(std::make_unique<TreeWriter>(*options.tree, options.keep_traces), true);
        groups.emplace_back();
    }
    if ( user_sort ) // before the filters: a plugin gets every event, whatever the trigger
        add(std::make_unique<UserSortStep>(config, user_sort), threads);
    add(std::make_unique<Coincidence>(config), threads);
    add(std::make_unique<ParticleAnalysis>(config, options.histograms_3d), threads);

    for ( auto &task : ConnectSteps(trigger.GetQueue(), std::move(groups)) ){
        for ( const auto &step : task->GetSteps() )
            histogram_readers.emplace_back([s = step.get()](const auto &reader){ s->ReadHistograms(reader); });
        analysis.push_back(std::move(task));
    }
}

std::vector<Base *> Pipeline::GetTasks()
{
    std::vector<Base *> tasks = {&buffer, &singles, &splitter, &trigger};
    for ( auto &task : analysis )
        tasks.push_back(task.get());
    return tasks;
}

void Pipeline::ReadHistograms(const std::function<void(Histograms &)> &reader)
{
    for ( const auto &read : histogram_readers )
        read(reader);
}
