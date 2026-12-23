// Tasks that write events to the tree "ocl_events" of the output file. A pipeline has at most one:
//   all events:       Trigger -> EventTreeWriter -> Coincidence -> ParticleAnalysis
//   filtered events:  Trigger -> Coincidence -> ParticleAnalysis -> FilteredTreeWriter
#ifndef TREEWRITER_H
#define TREEWRITER_H

#include "Task.h"
#include "Queue.h"
#include "TTreeManager.h"

#include <memory>

namespace Task {

    //! Writes every event from the Trigger and passes it on unchanged. With sort type gap these
    //! are the groups of the Splitter.
    class EventTreeWriter : public Base {
        MTEventQueue_t &input_queue;
        TEventQueue_t output_queue;
        std::unique_ptr<ROOT::TTreeManager> tree;
    public:
        CLASS_NAME(EventTreeWriter)
        EventTreeWriter(MTEventQueue_t &input, noroot::Directory &directory, bool keep_traces);
        TEventQueue_t &GetQueue() { return output_queue; }
        void Run() override;
    };

    //! Writes the events that passed all filters. The last task of the pipeline.
    class FilteredTreeWriter : public Base {
        TriggeredQueue_t &input_queue;
        std::unique_ptr<ROOT::TTreeManager> tree;
    public:
        CLASS_NAME(FilteredTreeWriter)
        FilteredTreeWriter(TriggeredQueue_t &input, noroot::Directory &directory, bool keep_traces);
        void Run() override;
    };
}

#endif // TREEWRITER_H
