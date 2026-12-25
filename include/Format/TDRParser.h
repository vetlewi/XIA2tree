//
// Finds the hits in TDR data.
//

#ifndef TDRPARSER_H
#define TDRPARSER_H

#include <Format/tdrformat.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <functional>
#include <optional>

namespace TDR {

    //! What the parser saw. Everything that did not become a hit is counted here.
    struct Counters_t {
        uint64_t blocks = 0;
        uint64_t missing_blocks = 0;    //!< Numbers skipped in the blocks' sequence
        uint64_t bad_blocks = 0;        //!< Blocks skipped for not being little endian
        uint64_t hits = 0;
        uint64_t unpaired = 0;          //!< Energy or CFD items without the other one
        uint64_t no_time = 0;           //!< Energy and CFD items before the module's first SYNC
        uint64_t traces = 0;            //!< Traces, which are skipped
        uint64_t unknown = 0;           //!< Items that are not understood
    };

    //! Puts together hits from the energy, CFD and timestamp (SYNC) items.
    /*!
     * Hits are handed out in the order of their energy items, which is the time order.
     *
     * An item only has the low 28 bits of the timestamp. The high bits come from the module's SYNC
     * items, but after a rollover (every 2.7 s at 100 MHz) hits arrive before the next SYNC. The
     * timestamp is therefore the one closest to the last known time of the module.
     */
    class Parser {
    public:
        using Sink_t = std::function<void(const Hit_t &)>;

        explicit Parser(Sink_t sink);

        //! Start on a new file. Call before its first block.
        void StartFile() { new_file = true; }

        //! Parse the block at `pos`, which must point to MAGIC.
        //! \return the start of the next block, or `end` if there is none.
        const char *ParseBlock(const char *pos, const char *end);

        //! No more data: hand out what is left.
        void Finish() { ReleaseAll(); }

        [[nodiscard]] const Counters_t &GetCounters() const { return counters; }

        //! First block at or after `pos`, or `end`.
        static const char *FindBlock(const char *pos, const char *end);

    private:
        //! An energy item, waiting for its CFD item.
        struct Pending_t {
            Hit_t hit;
            uint64_t item_no;
            bool complete;
        };

        Sink_t sink;
        Counters_t counters;
        std::array<std::optional<int64_t>, NUM_MODULES> last_time; //!< Last known time of each module
        std::deque<Pending_t> pending; //!< Hits not yet handed out, in order
        uint64_t item_no = 0;
        std::optional<uint32_t> last_sequence;
        bool new_file = true;

        void AddInfo(const Item_t &item);
        void AddData(const Item_t &item);
        void Release();
        void ReleaseFront();
        void ReleaseAll();
    };

}

#endif // TDRPARSER_H
