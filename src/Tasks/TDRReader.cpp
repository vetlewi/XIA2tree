#include "TDRReader.h"

#include "Tools/ProgressUI.h"

#include <algorithm>
#include <filesystem>
#include <fstream>
#include <optional>
#include <regex>
#include <stdexcept>
#include <tuple>

using namespace Task;

TDRReader::TDRReader(const std::vector<std::string> &files, ProgressUI *_ui)
    : output_queue( )
    , parser( [this](const TDR::Hit_t &hit){ output_queue.push(hit); ++entries_processed; } )
    , ui( _ui )
{
    for ( auto &file : files )
        mapped_files.emplace_back(file, std::make_unique<IO::MemoryMap>(file.c_str()));
}

void TDRReader::Run()
{
    constexpr size_t update_count = 128; // Blocks between updates of the UI (8 MB)

    QueueWorker worker(output_queue);
    for ( const auto &[name, file] : mapped_files ){
        const auto *begin = file->GetPtr();
        const auto *end = begin + file->GetSize();
        std::optional<ProgressBar> bar;
        if ( ui )
            bar.emplace(name, file->GetSize());

        size_t read = 0;
        parser.StartFile();
        const auto *pos = TDR::Parser::FindBlock(begin, end);
        while ( pos < end && !done ){
            pos = parser.ParseBlock(pos, end);
            if ( bar && read++ % update_count == 0 )
                bar->UpdateProgress(pos - begin);
        }
        if ( bar )
            bar->FinishProgress();
    }
    parser.Finish();
    is_done = true;
    done = true;
}

bool TDRReader::IsTDRFile(const std::string &file)
{
    std::ifstream input(file, std::ios::binary);
    if ( !input )
        throw std::runtime_error("Unable to open file '" + file + "'");
    char start[sizeof(TDR::MAGIC)] = {};
    input.read(start, sizeof(start));
    return TDR::IsTDR(start, size_t(input.gcount()));
}

bool TDRReader::SortFiles(std::vector<std::string> &files)
{
    static const std::regex pattern(R"((\D*)(\d{1,9})_(\d{1,9}))");
    std::vector<std::tuple<std::string, int, int, std::string>> keyed;
    for ( const auto &file : files ){
        std::smatch match;
        const auto name = std::filesystem::path(file).filename().string();
        if ( !std::regex_match(name, match, pattern) )
            return false;
        keyed.emplace_back(match[1], std::stoi(match[2]), std::stoi(match[3]), file);
    }
    std::sort(keyed.begin(), keyed.end());
    std::transform(keyed.begin(), keyed.end(), files.begin(), [](const auto &k){ return std::get<3>(k); });
    return true;
}
