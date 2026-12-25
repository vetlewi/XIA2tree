#ifndef STEPTASK_H
#define STEPTASK_H

#include "Task.h"
#include "Queue.h"
#include "EventStep.h"

#include <memory>
#include <string>
#include <vector>

namespace Task {

    //! Steps that run after each other in the same thread.
    using StepGroup = std::vector<std::unique_ptr<EventStep>>;

    //! Runs a group of steps in one thread. Events that no step dropped go to the next group, if any.
    class StepTask : public Base {
        TEventQueue_t *raw_input = nullptr;   // from the Trigger: the event has to be built first, or
        TriggeredQueue_t *input = nullptr;    // from the group before
        TriggeredQueue_t output_queue;
        const EventStep *next = nullptr;      // first step of the next group
        StepGroup steps;
        std::string task_name;                // the names of the steps, joined by +

        void Handle(Triggered_event &&event);
    public:
        StepTask(TEventQueue_t &input, StepGroup steps);
        //! Takes the events that `previous` passes on.
        StepTask(StepTask &previous, StepGroup steps);

        const char *name() override { return task_name.c_str(); }
        const StepGroup &GetSteps() const { return steps; }
        void Run() override;
    };

    //! The tasks for the groups of steps, connected in the order given. Empty groups are left out.
    //! Throws std::invalid_argument if two steps have a histogram with the same place in the output file.
    std::vector<std::unique_ptr<StepTask>> ConnectSteps(TEventQueue_t &input, std::vector<StepGroup> groups);
}

#endif // STEPTASK_H
