//
// Created by Vetle Wegner Ingeberg on 06/04/2022.
//

#ifndef QUEUE_H
#define QUEUE_H


#include <Format/entry.h>
#include <Format/event.h>
#include <Format/xiaformat.h>
#include <Format/tdrformat.h>

#include "SPSCQueue.h"
#include "BatchedQueue.h"
#include "SPMCQueue.h"

#define SIZE 16384

namespace Task {

    template<typename T>
    class QueueWorker {
    private:
        T& _queue;
    public:
        QueueWorker(T& queue) : _queue(queue) {}
        ~QueueWorker() { _queue.mark_as_finish(); }
    };

    // One item per raw entry on these hops, so they are batched (see BatchedQueue).
    using XIAQueue_t = BatchedQueue<const XIA_base_t *>;
    using TDRQueue_t = BatchedQueue<TDR::Hit_t>;
    using EntryQueue_t = BatchedQueue<Entry_t>;
    using EventQueue_t = SPSCBlockingQueue<std::vector<Entry_t>, SIZE>;
#ifdef BATCH_EVENTS // Prototype: hand over events in batches too
    using MCEventQueue_t = BatchedQueue<std::vector<Entry_t>, 128, 128>;
    using TEventQueue_t = BatchedQueue<std::pair<std::vector<Entry_t>, int>, 128, 128>;
    using MTEventQueue_t = TEventQueue_t;
#else
    using MCEventQueue_t = SPSCBlockingQueue<std::vector<Entry_t>, SIZE>;
    using TEventQueue_t = SPSCBlockingQueue<std::pair<std::vector<Entry_t>, int>, SIZE>;
    using MTEventQueue_t = SPSCBlockingQueue<std::pair<std::vector<Entry_t>, int>, SIZE>;
#endif
    using TriggeredQueue_t = BatchedQueue<Triggered_event, 64, 64>; // Coincidence -> ParticleAnalysis
    //using MTEventQueue_t = moodycamel::BlockingConcurrentQueue<std::pair<std::vector<Entry_t>, int>>;
}

#endif // QUEUE_H
