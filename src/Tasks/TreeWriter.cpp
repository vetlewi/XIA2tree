#include "TreeWriter.h"

using namespace Task;

EventTreeWriter::EventTreeWriter(MTEventQueue_t &input, noroot::Directory &directory, bool keep_traces)
    : input_queue( input )
    , tree( std::make_unique<ROOT::TTreeManager>(directory, keep_traces, "All events") )
{
}

void EventTreeWriter::Run()
{
    QueueWorker worker(output_queue);
    std::pair<std::vector<Entry_t>, int> entries;
    while ( input_queue.wait_and_pop(entries) ){
        ++entries_processed;
        if ( !entries.first.empty() )
            tree->Fill(BuildEvent(entries.first, entries.second));
        output_queue.push(std::move(entries));
    }
    is_done = true;
    tree.reset(); // the file writes the tree when it closes
}

FilteredTreeWriter::FilteredTreeWriter(TriggeredQueue_t &input, noroot::Directory &directory, bool keep_traces)
    : input_queue( input )
    , tree( std::make_unique<ROOT::TTreeManager>(directory, keep_traces, "Events passing the particle analysis") )
{
}

void FilteredTreeWriter::Run()
{
    Triggered_event event;
    while ( input_queue.wait_and_pop(event) ){
        ++entries_processed;
        tree->Fill(event);
    }
    is_done = true;
    tree.reset(); // the file writes the tree when it closes
}
