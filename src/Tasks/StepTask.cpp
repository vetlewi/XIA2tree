#include "StepTask.h"

#include <histogram/Histogram1D.h>
#include <histogram/Histogram2D.h>
#include <histogram/Histogram3D.h>

#include <map>
#include <stdexcept>

using namespace Task;

namespace {
    std::string JoinNames(const StepGroup &steps)
    {
        if ( steps.empty() )
            throw std::invalid_argument("A StepTask needs at least one step");
        std::string names;
        for ( const auto &step : steps )
            names += ( names.empty() ? "" : "+" ) + std::string(step->name());
        return names;
    }

    //! Every step has its own histograms, so nothing else notices if two of them use the same name.
    void CheckHistogramNames(const std::vector<StepGroup> &groups)
    {
        std::map<std::string, std::string> owners; // step by the full name of the histogram
        for ( const auto &group : groups ){
            for ( const auto &step : group ){
                auto check = [&](const auto &histograms){
                    for ( const auto &h : histograms ){
                        const auto name = ( h->GetPath().empty() ? "" : h->GetPath() + "/" ) + h->GetName();
                        const auto [it, is_new] = owners.emplace(name, step->name());
                        if ( !is_new )
                            throw std::invalid_argument("Histogram '" + name + "' is in both " + it->second + " and " + step->name());
                    }
                };
                check(step->GetHistograms().GetAll1D());
                check(step->GetHistograms().GetAll2D());
                check(step->GetHistograms().GetAll3D());
            }
        }
    }
}

StepTask::StepTask(TEventQueue_t &_input, StepGroup _steps)
    : raw_input( &_input )
    , steps( std::move(_steps) )
    , task_name( JoinNames(steps) )
{
}

StepTask::StepTask(StepTask &previous, StepGroup _steps)
    : input( &previous.output_queue )
    , steps( std::move(_steps) )
    , task_name( JoinNames(steps) )
{
    previous.next = steps.front().get();
}

void StepTask::Handle(Triggered_event &&event)
{
    for ( auto &step : steps ){
        if ( !step->Handle(event) )
            return;
    }
    if ( next && next->Accepts(event) )
        output_queue.push(std::move(event));
}

void StepTask::Run()
{
    QueueWorker worker(output_queue);
    if ( raw_input ){
        std::pair<std::vector<Entry_t>, int> entries;
        while ( raw_input->wait_and_pop(entries, [this]{ output_queue.flush(); }) ){
            ++entries_processed;
            if ( !entries.first.empty() )
                Handle(BuildEvent(entries.first, entries.second));
        }
    } else {
        Triggered_event event;
        while ( input->wait_and_pop(event, [this]{ output_queue.flush(); }) ){
            ++entries_processed;
            Handle(std::move(event));
        }
    }
    is_done = true;
}

std::vector<std::unique_ptr<StepTask>> Task::ConnectSteps(TEventQueue_t &input, std::vector<StepGroup> groups)
{
    CheckHistogramNames(groups);
    std::vector<std::unique_ptr<StepTask>> tasks;
    for ( auto &group : groups ){
        if ( group.empty() )
            continue;
        tasks.push_back(tasks.empty() ? std::make_unique<StepTask>(input, std::move(group))
                                      : std::make_unique<StepTask>(*tasks.back(), std::move(group)));
    }
    return tasks;
}
