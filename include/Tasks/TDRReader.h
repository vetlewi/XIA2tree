//
// Reads TDR files, as XIAReader reads XIA list mode files.
//

#ifndef TDRREADER_H
#define TDRREADER_H

#include <Task.h>
#include <Queue.h>

#include <Format/TDRParser.h>
#include <Tools/MemoryMap.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

class ProgressUI;

namespace Task {

    class TDRReader : public Base {
    private:
        std::vector<std::pair<std::string, std::unique_ptr<IO::MemoryMap>>> mapped_files;
        TDRQueue_t output_queue;
        TDR::Parser parser;
        ProgressUI *ui;

    public:
        CLASS_NAME(TDRReader)
        //! \param files read in the order given, see SortFiles().
        explicit TDRReader(const std::vector<std::string> &files, ProgressUI *ui = nullptr);

        auto &GetQueue(){ return output_queue; }
        void Run() override;

        //! What was read and what was skipped. Read it only after Run() has finished.
        [[nodiscard]] const TDR::Counters_t &GetCounters() const { return parser.GetCounters(); }

        //! Is this a TDR file? Throws std::runtime_error if it can't be opened.
        static bool IsTDRFile(const std::string &file);

        //! Order files named <run>_<number> (R74_0, R74_1, ..., R74_10) by run and number.
        //! \return false, with the files left as they are, if one is not named like that.
        static bool SortFiles(std::vector<std::string> &files);
    };

}

#endif // TDRREADER_H
