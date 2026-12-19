//
// Created by Vetle Wegner Ingeberg on 16/04/2021.
//

#ifndef BUFFERSE_H
#define BUFFERSE_H

#include <Task.h>
#include <Queue.h>

#include <cstdint>
#include <map>
#include <vector>


namespace Task {

    //! Time-orders the calibrated entries from the Calibrator.
    /*!
     * The raw data stream is already time-ordered; only the per-channel time calibration
     * (time_shift) moves entries relative to each other, by at most the spread of the shifts.
     * The Buffer therefore holds entries in a small heap and releases an entry once it is
     * more than `window` older than the newest entry seen, so nothing that can still arrive
     * may come before it.
     *
     * An entry that arrives older than the last released entry can no longer be put in
     * order. It is dropped and counted per channel (see GetDroppedEntries()).
     */
    class Buffer : public Base
    {
    public:
        //! Late entries dropped from one channel.
        struct DroppedEntries_t {
            unsigned short address; //!< Raw channel address, (crate << 8) | (slot << 4) | channel
            DetectorType type;
            unsigned short detectorID;
            uint64_t count;
        };

    private:
        //! Heap element: the entry with its sort key cached.
        struct Item_t {
            int64_t key; //!< Time in ps, see SortKey()
            Entry_t entry;
        };

        //! Orders the heap so that the earliest entry is on top.
        struct Later {
            bool operator()(const Item_t &a, const Item_t &b) const { return a.key > b.key; }
        };

        EntryQueue_t &input_queue;
        EntryQueue_t output_queue;

        const int64_t window; //!< Release window in ps
        std::vector<Item_t> heap;
        int64_t newest_key;
        int64_t last_released_key;

        std::map<unsigned short, DroppedEntries_t> dropped; //!< Keyed by channel address

        void Release();
        void Drop(const Entry_t &entry);

    public:
        CLASS_NAME(Buffer)
        //! \param window_ns how far (ns) behind the newest entry an entry may still arrive
        //!        and be put in order; use the time_shift spread plus a margin.
        Buffer(EntryQueue_t &input, const double &window_ns);
        EntryQueue_t &GetQueue(){ return output_queue; }
        void Run() override;

        //! Time of an entry in ps (timestamp and CFD correction); the sort key.
        static int64_t SortKey(const Entry_t &entry);

        //! Late entries dropped, per channel. Read it only after Run() has finished.
        [[nodiscard]] const std::map<unsigned short, DroppedEntries_t> &GetDroppedEntries() const { return dropped; }
    };

}

#endif //BUFFERSE_H
