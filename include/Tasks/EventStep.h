#ifndef EVENTSTEP_H
#define EVENTSTEP_H

#include <histogram/Histograms.h>

class Triggered_event;

namespace Task {

    //! One step of the analysis after the trigger. A step only knows what to do with an event; which
    //! thread it runs in, and what comes before and after it, is decided by how the steps are
    //! grouped into StepTasks (StepTask.h).
    class EventStep {
    protected:
        Histograms histograms;
    public:
        virtual ~EventStep() = default;
        [[nodiscard]] virtual const char *name() const = 0;

        //! Look at an event. Returns false to drop it: the steps after this one do not see it.
        virtual bool Process(const Triggered_event &event) = 0;

        //! False if Process would drop the event without using it. The thread before asks, to avoid
        //! queueing such events, so this is called while Process runs: only use what never changes.
        [[nodiscard]] virtual bool Accepts(const Triggered_event &) const { return true; }

        //! The histograms of the step, written to the output file at the end.
        Histograms &GetHistograms() { return histograms; }
    };
}

#endif // EVENTSTEP_H
