//
// Batched single-producer/single-consumer queue.
//

#ifndef BATCHEDQUEUE_H
#define BATCHEDQUEUE_H

#include "SPSCQueue.h"

#include <cstddef>
#include <utility>
#include <vector>

//! Passes items between two threads in batches, with the same interface as SPSCBlockingQueue.
/*!
 * Handing over one item at a time costs atomic updates, cross-core cache traffic and often a
 * wake-up system call per item, which dominated the per-entry stages. Here the producer fills a
 * local batch and hands over a whole batch at a time; the consumer takes a batch and serves its
 * items one by one. Per-item cost becomes a vector push/read; the hand-off happens once per
 * BatchSize items.
 *
 * push() and mark_as_finish() must be called from the producer thread, wait_and_pop() from the
 * consumer thread. Items are only visible to the consumer once their batch is full or the queue
 * is finished, so this suits offline sorting, not low-latency streaming.
 */
template<typename T, size_t BatchSize = 1024, size_t Depth = 64>
class BatchedQueue
{
public:
    BatchedQueue() { batch_out.reserve(BatchSize); }

    // Producer side
    void push(T value)
    {
        batch_out.push_back(std::move(value));
        if (batch_out.size() == BatchSize)
            flush();
    }

    //! Finish the queue; the last, partial batch is handed over first.
    void mark_as_finish()
    {
        flush();
        queue.mark_as_finish();
    }

    // Consumer side
    //! Blocks until an item is available; returns false once the queue is finished and drained.
    bool wait_and_pop(T& out)
    {
        while (pos_in == batch_in.size()) {
            if (!queue.wait_and_pop(batch_in))
                return false;
            pos_in = 0;
        }
        out = std::move(batch_in[pos_in++]);
        return true;
    }

private:
    void flush()
    {
        if (batch_out.empty())
            return;
        queue.push(std::move(batch_out));
        batch_out = std::vector<T>();
        batch_out.reserve(BatchSize);
    }

    SPSCBlockingQueue<std::vector<T>, Depth> queue;

    alignas(64) std::vector<T> batch_out; // producer-local
    alignas(64) std::vector<T> batch_in;  // consumer-local
    size_t pos_in = 0;
};

#endif // BATCHEDQUEUE_H
