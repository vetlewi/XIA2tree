#ifndef COMMAND_LINE_INTERFACE_H
#define COMMAND_LINE_INTERFACE_H

#include <vector>
#include <string>
#include <optional>

#include <PhysicalParam/DetectorTypes.h>

namespace CLI {

    enum veto_action {
        ignore,
        keep,
        remove
    };

    enum sort_type {
        coincidence,
        gap,
        time
    };

    //! Which events to write to the tree.
    enum tree_type {
        none,     // no tree
        all,      // every event from the trigger step
        filtered  // events that pass the particle analysis
    };

    struct Options
    {
        // Required arguments
        std::optional<std::vector<std::string>> input;
        std::optional<std::string> output;

        // Optional arguments
        std::optional<std::string> CalibrationFile;
        std::optional<std::string> RangeFile;
        std::optional<std::string> userSort;
        std::optional<double> coincidenceTime = 1500;
        std::optional<double> SplitTime = 1500;
        std::optional<tree_type> tree = tree_type::none;
        std::optional<bool> keep_traces = false;
        std::optional<sort_type> sortType = sort_type::coincidence;
        std::optional<DetectorType> Trigger = DetectorType::eDet;
        std::optional<bool> len_header = false;

    };

    Options ParseCLA(const int &argc, char *argv[]);

}

std::ostream &operator<<(std::ostream &os, const CLI::Options &opt);

#endif // COMMAND_LINE_INTERFACE_H