// Tests for Task::Buffer: time-ordering within the window, and dropping late entries.

#include "doctest/doctest.h"

#include "Tasks/Buffer.h"
#include "Tasks/Queue.h"

#include <memory>
#include <vector>

namespace {

Entry_t make_entry(long long timestamp_ns, double cfdcorr_ns = 0,
                   unsigned short address = 0x123, DetectorType type = labr, unsigned short id = 7)
{
    Entry_t e{};
    e.type = type;
    e.detectorID = id;
    e.address = address;
    e.timestamp = timestamp_ns;
    e.cfdcorr = cfdcorr_ns;
    return e;
}

// Feeds `input` through a Buffer with the given window and returns the released timestamps.
// The queues are large, so they live on the heap; the whole input fits in one queue, so the
// Buffer can run on this thread.
struct BufferRun {
    std::unique_ptr<Task::EntryQueue_t> input = std::make_unique<Task::EntryQueue_t>();
    std::unique_ptr<Task::Buffer> buffer;
    std::vector<long long> released;  // timestamps, in release order
    std::vector<int64_t> released_keys; // sort keys, in release order

    BufferRun(const std::vector<Entry_t> &entries, double window_ns)
    {
        buffer = std::make_unique<Task::Buffer>(*input, window_ns);
        for (const auto &e : entries)
            input->push(e);
        input->mark_as_finish();
        buffer->Run();
        Entry_t out;
        while (buffer->GetQueue().wait_and_pop(out)) {
            released.push_back(out.timestamp);
            released_keys.push_back(Task::Buffer::SortKey(out));
        }
    }
};

} // namespace

TEST_CASE("Buffer: reorders entries that arrive within the window") {
    BufferRun run({make_entry(100), make_entry(40), make_entry(250), make_entry(180), make_entry(300)}, 100);

    CHECK(run.released == std::vector<long long>{40, 100, 180, 250, 300});
    CHECK(run.buffer->GetDroppedEntries().empty());
}

TEST_CASE("Buffer: uses the CFD correction to order entries with the same timestamp") {
    BufferRun run({make_entry(100, 0.75), make_entry(100, 0.25)}, 10);

    CHECK(run.released_keys == std::vector<int64_t>{Task::Buffer::SortKey(make_entry(100, 0.25)),
                                                    Task::Buffer::SortKey(make_entry(100, 0.75))});
    CHECK(run.buffer->GetDroppedEntries().empty());
}

TEST_CASE("Buffer: an entry exactly one window late is still put in order") {
    // The second 1000 arrives exactly 100 ns (one window) behind the newest entry, 1100,
    // and must still be kept and put before 1100.
    BufferRun run({make_entry(1000), make_entry(1100), make_entry(1000), make_entry(1101)}, 100);

    CHECK(run.released == std::vector<long long>{1000, 1000, 1100, 1101});
    CHECK(run.buffer->GetDroppedEntries().empty());
}

TEST_CASE("Buffer: drops entries older than what has been released and counts them per channel") {
    BufferRun run({make_entry(0), make_entry(1000), make_entry(2000),       // releases 0 and 1000
                   make_entry(500, 0, 0x1ac, oscarB, 28),                     // too late: dropped
                   make_entry(600, 0, 0x1ac, oscarB, 28),                     // too late: dropped
                   make_entry(700, 0, 0x0b2, oscarF, 18),                     // too late: dropped
                   make_entry(1950)},                                         // within window: kept
                  100);

    CHECK(run.released == std::vector<long long>{0, 1000, 1950, 2000});

    const auto &dropped = run.buffer->GetDroppedEntries();
    REQUIRE(dropped.size() == 2);

    const auto &b = dropped.at(0x1ac);
    CHECK(b.address == 0x1ac);
    CHECK(b.type == oscarB);
    CHECK(b.detectorID == 28);
    CHECK(b.count == 2);

    const auto &f = dropped.at(0x0b2);
    CHECK(f.type == oscarF);
    CHECK(f.detectorID == 18);
    CHECK(f.count == 1);
}

TEST_CASE("Buffer: releases everything in order when the input ends") {
    BufferRun run({make_entry(30), make_entry(10), make_entry(20)}, 1e6);

    CHECK(run.released == std::vector<long long>{10, 20, 30});
}
