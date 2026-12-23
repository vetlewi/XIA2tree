#include <iostream>
#include <fstream>
#include <thread>
#include <signal.h>

#include "PhysicalParam/ConfigManager.h"
#include "PhysicalParam/ParticleRange.h"
#include "histogram/RootWriter.h"

#include "RootInterface/MetadataWriter.h"

#include <noroot/File.h>

#include "Tasks/Tasks.h"
#include "Tasks/XIAReader.h"
#include "Tasks/Calibrator.h"
#include "Tasks/Buffer.h"
#include "Tasks/Singles.h"
#include "Tasks/Splitter.h"
#include "Tasks/Trigger.h"
#include "Tasks/Sort.h"
#include "Tasks/Coincidence.h"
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
    std::vector<std::string> root_files;
    // zstd at level 5 (ROOT's default zstd setting) writes the mostly empty histograms faster
    // and far smaller than zlib. ROOT reads it since 6.20; uproot needs the `zstandard` package.
    // If NoROOTo was built without zstd, use its default (zlib, as ROOT's TFile).
    noroot::FileOptions output_options;
    output_options.compression = noroot::Compression::Available(noroot::Compression::Algorithm::kZSTD)
                                     ? noroot::Compression::ZSTD(5)
                                     : noroot::Compression::Default();
    noroot::File output(output_file, output_options);

    Task::XIAReader reader(options.input.value(), &progress, options.len_header.value());
    Task::Calibrator calibrator(cal, reader.GetQueue());
    // The raw stream is time-ordered; only the per-channel time_shift reorders entries, by
    // at most its spread. The margin covers the CFD fraction (measured excess <= 24 ns).
    constexpr double buffer_margin_ns = 100;
    Task::Buffer buffer(calibrator.GetQueue(), cal.GetTimeShiftSpread() + buffer_margin_ns);
    // Singles see every time-ordered entry once, before grouping and triggering.
    Task::Singles singles(buffer.GetQueue(), userConfig);
    Task::Splitter splitter(singles.GetQueue(), options.SplitTime.value());
    Task::Trigger trigger(splitter.GetQueue(), options.coincidenceTime.value(),
                            options.Trigger.value(), options.sortType.value());


    const char *user_sort = nullptr;
    if ( options.userSort.has_value() )
        user_sort = options.userSort->c_str();

    // Prototype switches, for timing the split of the sorter:
    //   XIA_MODE    = sorter (default, as before) | chain (split, one thread) | threads (split, two threads)
    //   XIA_FILTER  : set to pass only dE triggered events on to the particle part
    //   XIA_NOWRITE : set to skip writing the histograms
    // Build with -DBATCH_EVENTS to hand over events in batches (Queue.h).
    const char *mode_c = std::getenv("XIA_MODE");
    const std::string mode = mode_c ? mode_c : "sorter";
    auto *tree_dir = ( options.tree.value() ) ? &output.Root() : nullptr;
    const bool traces = options.keep_traces.value();
    std::vector<std::unique_ptr<Task::Base>> analysis;
    std::vector<Histograms *> analysis_histograms;
    Histograms chained_histograms;
    std::unique_ptr<Task::ParticleHistograms> chained;
    if ( mode == "sorter" ){
        auto s = std::make_unique<Task::Sorter>(trigger.GetQueue(), userConfig, tree_dir, traces, user_sort);
        analysis_histograms = {&s->GetHistograms()};
        analysis.push_back(std::move(s));
    } else if ( mode == "chain" ){
        chained = std::make_unique<Task::ParticleHistograms>(chained_histograms, userConfig);
        auto c = std::make_unique<Task::Coincidence>(trigger.GetQueue(), userConfig, tree_dir, traces, user_sort, chained.get());
        analysis_histograms = {&c->GetHistograms(), &chained_histograms};
        analysis.push_back(std::move(c));
    } else if ( mode == "threads" ){
        auto c = std::make_unique<Task::Coincidence>(trigger.GetQueue(), userConfig, tree_dir, traces, user_sort);
        auto p = std::make_unique<Task::ParticleAnalysis>(c->GetQueue(), userConfig);
        analysis_histograms = {&c->GetHistograms(), &p->GetHistograms()};
        analysis.push_back(std::move(c));
        analysis.push_back(std::move(p));
    } else {
        std::cerr << "Unknown XIA_MODE " << mode << std::endl;
        return {};
    }

    const auto t_start = std::chrono::steady_clock::now();
    ThreadPool<std::thread> pool;
    pool.AddTask(&reader);
    pool.AddTask(&calibrator);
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
    mdwriter.AddProcessedMetadata(pool.GetProcessedData());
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
        std::vector<Task::Base *> tasks = {&reader, &calibrator, &buffer, &singles, &splitter, &trigger};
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
