#ifndef TREEWRITER_H
#define TREEWRITER_H

#include "EventStep.h"
#include "TTreeManager.h"

namespace Task {

    //! Writes the events to the tree "ocl_events" of the output file. Never drops an event. It is the
    //! first step, so the tree has every event from the Trigger, for analysis outside XIA2tree.
    class TreeWriter : public EventStep {
        ROOT::TTreeManager tree; // the file owns the tree and writes it when it closes
    public:
        TreeWriter(norooto::Directory &directory, bool keep_traces)
            : tree( directory, keep_traces ) {}
        const char *name() const override { return "TreeWriter"; }
        bool Process(const Triggered_event &event) override { tree.Fill(event); return true; }
    };
}

#endif // TREEWRITER_H
