#include <algorithm>
#include <iostream>
#include <fstream>
#include <thread>
#include <signal.h>

#include "PhysicalParam/ConfigManager.h"
#include "PhysicalParam/ParticleRange.h"
#include "histogram/RootWriter.h"

#include "RootInterface/MetadataWriter.h"

#include <norooto/File.h>

#include "Tasks/Tasks.h"
#include "Tasks/XIAReader.h"
#include "Tasks/TDRReader.h"
#include "Tasks/Calibrator.h"
#include "Tasks/Buffer.h"
#include "Tasks/Singles.h"
#include "Tasks/Splitter.h"
#include "Tasks/Trigger.h"
#include "Tasks/Sort.h"
#include "Tasks/Coincidence.h"
#include "Tasks/ParticleAnalysis.h"
#include "Tasks/StepTask.h"
#include "Tasks/TreeWriter.h"
#include "Tasks/UserSortStep.h"
#include <chrono>
#include <cstdlib>
//#include "Tasks/MTSort.h"

#include "Tools/CommandLineInterface.h"
#include "Tools/ProgressUI.h"
#include "ThreadPool.hpp"

#include <magic_enum.hpp>


std::vector<std::string> RunSort(const CLI::Options &options, ProgressUI &progress)
{
    std::ifstream cal_file;
    try {
        cal_file = std::ifstream(options.CalibrationFile.value());
    } catch ( std::exception &e ){
        // Pass, do nothing.
        std::cerr << "Configuration file is missing." << std::endl;
        return {};
    }
    cal_file.close();
    auto cal = OCL::ConfigManager::FromFile(options.CalibrationFile.value().c_str());
    ParticleRange particleRange( options.RangeFile.value_or("") );
    auto userConfig = OCL::UserConfiguration::FromFile(options.CalibrationFile.value().c_str(),
                                                                options.Trigger.value(),
                                                                options.sortType.value(), particleRange);

    // The tree (with -t), the metadata and the histograms all go into one file.
    const std::string output_file = options.output.value();

    // The input files are XIA list mode files or TDR files, but not both.
    auto input_files = options.input.value();
    bool is_tdr = false;
    try {
        const auto n_tdr = std::count_if(input_files.begin(), input_files.end(), Task::TDRReader::IsTDRFile);
        is_tdr = n_tdr > 0;
        if ( is_tdr && n_tdr != std::ssize(input_files) ){
            std::cerr << "The input has both TDR and XIA list mode files. Sort them separately." << std::endl;
            return {};
        }
    } catch ( const std::exception &ex ){
        std::cerr << ex.what() << std::endl;
        return {};
    }
    if ( is_tdr ){
        // The order from the command line suits the names of XIA files.
        if ( !Task::TDRReader::SortFiles(input_files) ){
            std::sort(input_files.begin(), input_files.end());
            if ( input_files.size() > 1 )
                std::cerr << "Warning: TDR files are not named <run>_<number>; reading them in alphabetical order." << std::endl;
        }
        std::cout << "Reading TDR files in this order:\n";
        for ( const auto &file : input_files )
            std::cout << "\t" << file << "\n";
        std::cout << std::flush;
    }

    std::vector<std::string> root_files;
    // zstd at level 5 (ROOT's default zstd setting) writes the mostly empty histograms faster
    // and far smaller than zlib. ROOT reads it since 6.20; uproot needs the `zstandard` package.
    // If NoROOTo was built without zstd, use its default (zlib, as ROOT's TFile).
    norooto::FileOptions output_options;
    output_options.compression = norooto::Compression::Available(norooto::Compression::Algorithm::kZSTD)
                                     ? norooto::Compression::ZSTD(5)
                                     : norooto::Compression::Default();
    norooto::File output(output_file, output_options);

    std::unique_ptr<Task::Base> reader, calibrator;
    Task::EntryQueue_t *calibrated = nullptr;
    const Task::TDRReader *tdr_reader = nullptr; // set for TDR files
    if ( is_tdr ){
        auto r = std::make_unique<Task::TDRReader>(input_files, &progress);
        auto c = std::make_unique<Task::TDRCalibrator>(cal, r->GetQueue());
        calibrated = &c->GetQueue();
        tdr_reader = r.get();
        reader = std::move(r);
        calibrator = std::move(c);
    } else {
        auto r = std::make_unique<Task::XIAReader>(input_files, &progress, options.len_header.value());
        auto c = std::make_unique<Task::Calibrator>(cal, r->GetQueue());
        calibrated = &c->GetQueue();
        reader = std::move(r);
        calibrator = std::move(c);
    }
    // The raw stream is time-ordered; only the per-channel time_shift reorders entries, by
    // at most its spread. The margin covers the CFD fraction (measured excess <= 24 ns).
    constexpr double buffer_margin_ns = 100;
    Task::Buffer buffer(*calibrated, cal.GetTimeShiftSpread() + buffer_margin_ns);
    // Singles see every time-ordered entry once, before grouping and triggering.
    Task::Singles singles(buffer.GetQueue(), userConfig);
    Task::Splitter splitter(singles.GetQueue(), options.SplitTime.value());
    Task::Trigger trigger(splitter.GetQueue(), options.coincidenceTime.value(),
                            options.Trigger.value(), options.sortType.value());


    const char *user_sort = nullptr;
    if ( options.userSort.has_value() )
        user_sort = options.userSort->c_str();

    // Prototype switches, for timing the split of the sorter:
    //   XIA_MODE    = chain (default: the analysis steps in one thread, the tree in another)
    //               | threads (every step in its own thread)
    //               | sorter (as before the split)
    //   XIA_NOWRITE : set to skip writing the histograms
    // Build with -DBATCH_EVENTS to hand over events in batches (Queue.h).
    const char *mode_c = std::getenv("XIA_MODE");
    const std::string mode = mode_c ? mode_c : "chain";
    if ( mode != "chain" && mode != "threads" && mode != "sorter" ){
        std::cerr << "Unknown XIA_MODE " << mode << std::endl;
        return {};
    }

    // What follows the trigger.
    std::vector<std::unique_ptr<Task::Base>> analysis;
    std::vector<Histograms *> analysis_histograms;
    const bool write_tree = options.tree.value(), traces = options.keep_traces.value();
    if ( mode == "sorter" ){
        auto s = std::make_unique<Task::Sorter>(trigger.GetQueue(), userConfig,
                                                write_tree ? &output.Root() : nullptr, traces, user_sort);
        analysis_histograms.push_back(&s->GetHistograms());
        analysis.push_back(std::move(s));
    } else {
        // The steps in the order they see the events. Each group runs in its own thread, so
        // moving a step to another thread or changing the order is done here only.
        std::vector<Task::StepGroup> groups(1);
        auto add = [&groups](std::unique_ptr<Task::EventStep> step, bool new_thread){
            if ( new_thread )
                groups.emplace_back();
            groups.back().push_back(std::move(step));
        };
        const bool threads = mode == "threads";
        if ( write_tree ){ // every event, and always in its own thread
            add(std::make_unique<Task::TreeWriter>(output.Root(), traces), true);
            groups.emplace_back();
        }
        if ( user_sort ) // before the filters: a plugin gets every event, whatever the trigger
            add(std::make_unique<Task::UserSortStep>(userConfig, user_sort), threads);
        add(std::make_unique<Task::Coincidence>(userConfig), threads);
        add(std::make_unique<Task::ParticleAnalysis>(userConfig), threads);

        std::vector<std::unique_ptr<Task::StepTask>> tasks;
        try {
            tasks = Task::ConnectSteps(trigger.GetQueue(), std::move(groups));
        } catch ( const std::invalid_argument &ex ){
            std::cerr << ex.what() << std::endl;
            return {};
        }
        for ( auto &task : tasks ){
            for ( const auto &step : task->GetSteps() )
                analysis_histograms.push_back(&step->GetHistograms());
            analysis.push_back(std::move(task));
        }
    }

    const auto t_start = std::chrono::steady_clock::now();
    ThreadPool<std::thread> pool;
    pool.AddTask(reader.get());
    pool.AddTask(calibrator.get());
    pool.AddTask(&buffer);
    pool.AddTask(&singles);
    pool.AddTask(&splitter);
    pool.AddTask(&trigger);
    for ( auto &t : analysis ) pool.AddTask(t.get());


    try {
        pool.Wait();
    } catch ( const std::exception &ex ){
        std::cerr << "Got exception: " << ex.what() << std::endl;
    }
    const auto t_sorted = std::chrono::steady_clock::now();
    MetadataWriter mdwriter(output.Root());
    auto processed = pool.GetProcessedData();
    processed["Reader"] = reader->GetEntriesProcessed();
    processed["Sorter"] = analysis.front()->GetEntriesProcessed(); // the metadata's name for what follows the trigger
    mdwriter.AddProcessedMetadata(processed);
    if ( tdr_reader ){
        const auto &c = tdr_reader->GetCounters();
        mdwriter.AddInput("TDR", {{"TDR.Blocks", c.blocks}, {"TDR.MissingBlocks", c.missing_blocks},
                                  {"TDR.BadBlocks", c.bad_blocks}, {"TDR.UnpairedItems", c.unpaired},
                                  {"TDR.ItemsBeforeSync", c.no_time}, {"TDR.TracesSkipped", c.traces},
                                  {"TDR.UnknownItems", c.unknown}});
        if ( c.bad_blocks > 0 )
            std::cerr << "Warning: skipped " << c.bad_blocks << " of " << c.blocks << " TDR blocks that are not little endian." << std::endl;
    } else {
        mdwriter.AddInput("XIA");
    }
    std::vector<DroppedEntriesMetadata::Channel_t> dropped_channels;
    for ( const auto &[address, d] : buffer.GetDroppedEntries() ){
        // Address layout as XIA_base_t::index(): (crate << 8) | (slot << 4) | channel
        dropped_channels.push_back({address >> 8, (address >> 4) & 0xF, address & 0xF,
                                    std::string(magic_enum::enum_name(d.type)), d.detectorID,
                                    static_cast<int64_t>(d.count)});
    }
    mdwriter.AddDroppedEntries(dropped_channels);
    mdwriter.Write();

    if ( !std::getenv("XIA_NOWRITE") ){
        RootWriter::Write(singles.GetHistograms(), output.Root());
        for ( auto *h : analysis_histograms ) RootWriter::Write(*h, output.Root());
    }
    output.Close();
    {
        const std::chrono::duration<double> sort = t_sorted - t_start, write = std::chrono::steady_clock::now() - t_sorted;
        std::cerr << "BENCH mode=" << mode << " sort=" << sort.count() << " write=" << write.count();
        std::vector<Task::Base *> tasks = {reader.get(), calibrator.get(), &buffer, &singles, &splitter, &trigger};
        for ( auto &t : analysis ) tasks.push_back(t.get());
        for ( auto *t : tasks ) std::cerr << ' ' << t->name() << '=' << t->cpu_seconds << '/' << t->GetEntriesProcessed();
        std::cerr << std::endl;
    }
    root_files.push_back(output_file);
    return root_files;
}

int main(int argc, char *argv[])
{
    CLI::Options options;
    try {
        options = CLI::ParseCLA(argc, argv);
    } catch ( std::exception &e ){
        return 1; // Error
    }
    ProgressUI progress;
    // RunSort writes everything into one file; there is nothing to merge.
    auto files = RunSort(options, progress);
    return ( files.empty() ) ? 1 : 0;
}
