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
#include "Tasks/Pipeline.h"
#include <chrono>
#include <cstdlib>
#include <iterator>
#include <memory>
#include <stdexcept>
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

    Task::PipelineOptions pipeline_options;
    pipeline_options.coincidence_time = options.coincidenceTime.value();
    pipeline_options.split_time = options.SplitTime.value();
    pipeline_options.user_sort = options.userSort.value_or("");
    pipeline_options.tree = options.tree.value() ? &output.Root() : nullptr;
    pipeline_options.keep_traces = options.keep_traces.value();
    // Prototype switches, for timing the split of the sorter:
    //   XIA_MODE    = chain, threads or sorter; see Task::PipelineOptions
    //   XIA_NOWRITE : set to skip writing the histograms
    // Build with -DBATCH_EVENTS to hand over events in batches (Queue.h).
    if ( const char *mode = std::getenv("XIA_MODE") )
        pipeline_options.mode = mode;

    // Everything after the calibration.
    std::unique_ptr<Task::Pipeline> pipeline;
    try {
        pipeline = std::make_unique<Task::Pipeline>(*calibrated, cal, userConfig, pipeline_options);
    } catch ( const std::invalid_argument &ex ){
        std::cerr << ex.what() << std::endl;
        return {};
    }
    const auto pipeline_tasks = pipeline->GetTasks();

    const auto t_start = std::chrono::steady_clock::now();
    ThreadPool<std::thread> pool;
    pool.AddTask(reader.get());
    pool.AddTask(calibrator.get());
    for ( auto *t : pipeline_tasks ) pool.AddTask(t);

    try {
        pool.Wait();
    } catch ( const std::exception &ex ){
        std::cerr << "Got exception: " << ex.what() << std::endl;
    }
    const auto t_sorted = std::chrono::steady_clock::now();
    MetadataWriter mdwriter(output.Root());
    auto processed = pool.GetProcessedData();
    processed["Reader"] = reader->GetEntriesProcessed();
    // "Sorter" is the metadata's name for what follows the trigger.
    const auto trigger = std::find_if(pipeline_tasks.begin(), pipeline_tasks.end(),
                                      [](auto *t){ return std::string(t->name()) == "Trigger"; });
    processed["Sorter"] = (*std::next(trigger))->GetEntriesProcessed();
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
    for ( const auto &[address, d] : pipeline->GetDroppedEntries() ){
        // Address layout as XIA_base_t::index(): (crate << 8) | (slot << 4) | channel
        dropped_channels.push_back({address >> 8, (address >> 4) & 0xF, address & 0xF,
                                    std::string(magic_enum::enum_name(d.type)), d.detectorID,
                                    static_cast<int64_t>(d.count)});
    }
    mdwriter.AddDroppedEntries(dropped_channels);
    mdwriter.Write();

    if ( !std::getenv("XIA_NOWRITE") ){
        pipeline->ReadHistograms([&output](Histograms &h){ RootWriter::Write(h, output.Root()); });
    }
    output.Close();
    {
        const std::chrono::duration<double> sort = t_sorted - t_start, write = std::chrono::steady_clock::now() - t_sorted;
        std::cerr << "BENCH mode=" << pipeline_options.mode << " sort=" << sort.count() << " write=" << write.count();
        std::vector<Task::Base *> tasks = {reader.get(), calibrator.get()};
        tasks.insert(tasks.end(), pipeline_tasks.begin(), pipeline_tasks.end());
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
