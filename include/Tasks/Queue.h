//
// Created by Vetle Wegner Ingeberg on 06/04/2022.
//

#ifndef QUEUE_H
#define QUEUE_H


#include <Format/entry.h>
#include <Format/event.h>
#include <Format/xiaformat.h>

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
    using EntryQueue_t = BatchedQueue<Entry_t>;
    using EventQueue_t = SPSCBlockingQueue<std::vector<Entry_t>, SIZE>;
    using MCEventQueue_t = SPSCBlockingQueue<std::vector<Entry_t>, SIZE>;
    using TEventQueue_t = SPSCBlockingQueue<std::pair<std::vector<Entry_t>, int>, SIZE>;
    using MTEventQueue_t = SPSCBlockingQueue<std::pair<std::vector<Entry_t>, int>, SIZE>;
    //using MTEventQueue_t = moodycamel::BlockingConcurrentQueue<std::pair<std::vector<Entry_t>, int>>;
}

#endif // QUEUE_H
