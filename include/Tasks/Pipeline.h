#ifndef PIPELINE_H
#define PIPELINE_H

#include "Buffer.h"
#include "Queue.h"
#include "Singles.h"
#include "Splitter.h"
#include "Task.h"
#include "Trigger.h"

#include "ConfigManager.h"

#include <histogram/Histograms.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace norooto { class Directory; }

namespace Task {

    struct PipelineOptions {
        double coincidence_time = 1500;     //!< ns
        double split_time = 1500;           //!< ns
        std::string user_sort;              //!< library with a user sort plugin; empty for none
        norooto::Directory *tree = nullptr; //!< where to write the tree of events; nullptr for no tree
        bool keep_traces = false;           //!< write traces to the tree
        bool histograms_3d = true;          //!< 12 GB of memory; not possible to leave out with mode sorter
        //! chain: the analysis steps in one thread, the tree in another. threads: every step in its
        //! own thread. sorter: one class for everything, as before the steps.
        std::string mode = "chain";
    };

    //! Everything from calibrated entries to histograms: the part of the sort that is the same for
    //! files (XIA2tree) and for data that is still being recorded.
    /*!
     * The trigger and the sort type come from the user configuration.
     *
     * To use it: run all of GetTasks(), each in its own thread. Push entries to the input queue,
     * roughly in time order, and call flush() on it when there is nothing more for now. When the
     * input is marked as finished, the tasks finish one after the other.
     *
     * The Buffer drops entries that are older than what it has passed on, and the clocks start at 0
     * in a new run. Make a new Pipeline for every run.
     */
    class Pipeline {
        Buffer buffer;
        Singles singles;
        Splitter splitter;
        Trigger trigger;
        std::vector<std::unique_ptr<Base>> analysis; // what follows the trigger
        std::vector<std::function<void(const std::function<void(Histograms &)> &)>> histogram_readers;

    public:
        //! The input, calibration and configuration must exist as long as the Pipeline.
        //! Throws std::invalid_argument if the options cannot be used.
        Pipeline(EntryQueue_t &input, const OCL::ConfigManager &calibration,
                 const OCL::UserConfiguration &config, const PipelineOptions &options = {});

        //! All tasks, in the order that data passes them.
        [[nodiscard]] std::vector<Base *> GetTasks();

        //! Calls `reader` for each set of histograms (one per step). This is safe while the tasks run:
        //! filling waits until `reader` returns. So copy what is needed, and do slow work afterwards.
        //! Histograms may also be changed, for example with ResetAll().
        void ReadHistograms(const std::function<void(Histograms &)> &reader);

        //! Late entries dropped, per channel. Read it only when the tasks have finished.
        [[nodiscard]] const auto &GetDroppedEntries() const { return buffer.GetDroppedEntries(); }
    };
}

#endif // PIPELINE_H
