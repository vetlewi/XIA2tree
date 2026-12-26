//
// Created by Vetle Wegner Ingeberg on 16/04/2021.
//

#include "Buffer.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <utility>

using namespace Task;

Buffer::Buffer(EntryQueue_t &input, const double &window_ns)
    : input_queue( input )
    , output_queue( )
    , window( std::llround(window_ns * 1000) )
    , newest_key( std::numeric_limits<int64_t>::min() )
    , last_released_key( std::numeric_limits<int64_t>::min() )
{
}

int64_t Buffer::SortKey(const Entry_t &entry)
{
    // Picoseconds keep the CFD fraction, and int64 covers about 100 days of timestamps.
    return entry.timestamp * 1000 + std::llround(entry.cfdcorr * 1000);
}

void Buffer::Release()
{
    std::pop_heap(heap.begin(), heap.end(), Later{});
    last_released_key = heap.back().key;
    output_queue.push(std::move(heap.back().entry));
    heap.pop_back();
}

void Buffer::Drop(const Entry_t &entry)
{
    auto [it, inserted] = dropped.try_emplace(entry.address,
                                              DroppedEntries_t{entry.address, entry.type, entry.detectorID, 0});
    ++it->second.count;
}

void Buffer::Run()
{
    QueueWorker worker(output_queue);
    Entry_t entry;
    while ( input_queue.wait_and_pop(entry, [this]{ output_queue.flush(); }) ){
        ++entries_processed;
        const int64_t key = SortKey(entry);

        // Older than what has already been released: it can no longer be put in order.
        if ( key < last_released_key ){
            Drop(entry);
            continue;
        }

        newest_key = std::max(newest_key, key);
        heap.push_back({key, std::move(entry)});
        std::push_heap(heap.begin(), heap.end(), Later{});

        // Anything more than `window` older than the newest entry is final: every entry
        // still to come is at most `window` behind the newest, so none can precede it.
        while ( !heap.empty() && heap.front().key < newest_key - window )
            Release();
    }

    while ( !heap.empty() )
        Release();

    is_done = true;
    output_queue.mark_as_finish();
}
