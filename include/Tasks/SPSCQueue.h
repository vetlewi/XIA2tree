//
// Created by Vetle Wegner Ingeberg on 06/03/2026.
//

#ifndef SPSCQUEUE_H
#define SPSCQUEUE_H

#include <atomic>
#include <array>
#include <bit>
#include <cassert>

template<typename T, size_t Capacity>
class SPSCBlockingQueue
{
    static_assert(std::has_single_bit(Capacity),
        "Capacity must be power of two");

public:
    void push(T value)
    {
        assert(!(tail_.load(std::memory_order_relaxed) & finish_bit) && "push() after mark_as_finish()");
        size_t tail = tail_local_;

        if (tail - head_cache_ == Capacity) {
            head_cache_ = head_.load(std::memory_order_acquire);

            while (tail - head_cache_ == Capacity) {
                head_.wait(head_cache_);
                head_cache_ = head_.load(std::memory_order_acquire);
            }
        }

        buffer_[tail & mask] = std::move(value);

        tail_local_ = tail + 1;
        tail_.store(tail_local_, std::memory_order_release);
        tail_.notify_one();
    }

    T pop()
    {
        size_t head = head_local_;

        if (head == tail_cache_) {
            size_t tail = tail_.load(std::memory_order_acquire);
            tail_cache_ = tail & ~finish_bit;

            while (head == tail_cache_) {
                tail_.wait(tail);
                tail = tail_.load(std::memory_order_acquire);
                tail_cache_ = tail & ~finish_bit;
            }
        }

        T value = std::move(buffer_[head & mask]);

        head_local_ = head + 1;
        head_.store(head_local_, std::memory_order_release);
        head_.notify_one();

        return value;
    }

    bool try_pop(T& out)
    {
        size_t head = head_local_;

        if (head == tail_cache_) {
            tail_cache_ = tail_.load(std::memory_order_acquire) & ~finish_bit;

            if (head == tail_cache_)
                return false;
        }

        out = std::move(buffer_[head & mask]);

        head_local_ = head + 1;
        head_.store(head_local_, std::memory_order_release);
        head_.notify_one();

        return true;
    }

    // Blocks until an entry is available or the producer has called mark_as_finish().
    // Returns false only when the queue is finished AND drained, so a consumer loop
    // `while (q.wait_and_pop(x)) {...}` processes every entry that was pushed.
    bool wait_and_pop(T& out) {
        const size_t head = head_local_;
        while ( true ) {
            const size_t tail = tail_.load(std::memory_order_acquire);
            tail_cache_ = tail & ~finish_bit;
            if (head != tail_cache_) {
                out = std::move(buffer_[head & mask]);
                head_local_ = head + 1;
                head_.store(head_local_, std::memory_order_release);
                head_.notify_one();
                return true;
            }
            if (tail & finish_bit)
                return false;
            // std::atomic::wait() only returns once the value differs from `tail`;
            // both push() and mark_as_finish() change it, so neither wake-up is lost.
            tail_.wait(tail);
        }
    }

    //! As wait_and_pop(), but calls `on_idle` before it starts to wait for the producer.
    template<typename F>
    bool wait_and_pop(T& out, F &&on_idle) {
        if (try_pop(out))
            return true;
        on_idle();
        return wait_and_pop(out);
    }

    //! Entries are always visible at once; this is only here to match BatchedQueue.
    void flush() {}

    // Called by the producer once it will push no more entries. The finish flag lives
    // in tail_ itself so that setting it changes the value and wakes a blocked consumer
    // (notify on an unchanged atomic does not release std::atomic::wait()).
    void mark_as_finish() {
        tail_.fetch_or(finish_bit, std::memory_order_release);
        tail_.notify_all();
    }
    bool is_not_finish() const { return !(tail_.load(std::memory_order_acquire) & finish_bit); }
    bool empty() {
        size_t head = head_local_;

        if (head != tail_cache_)
            return false;

        tail_cache_ = tail_.load(std::memory_order_acquire) & ~finish_bit;

        return head == tail_cache_;
    }

private:

    static constexpr size_t mask = Capacity - 1;
    // Top bit of tail_ marks the queue as finished; indices never get near it.
    static constexpr size_t finish_bit = size_t(1) << (sizeof(size_t) * 8 - 1);

    alignas(64) std::atomic<size_t> head_{0};
    alignas(64) std::atomic<size_t> tail_{0};

    alignas(64) std::array<T, Capacity> buffer_;

    // producer-local
    size_t tail_local_ = 0;
    size_t head_cache_ = 0;

    // consumer-local
    size_t head_local_ = 0;
    size_t tail_cache_ = 0;
};

#endif // SPSCQUEUE_H