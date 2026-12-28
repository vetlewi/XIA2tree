// Tests for reading TDR files, with small blocks made here.

#include "doctest/doctest.h"

#include "Format/TDRParser.h"
#include "PhysicalParam/ConfigManager.h"
#include "Tasks/Calibrator.h"
#include "Tasks/TDRReader.h"

#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace {

    // Data of a block, item by item.
    struct Block {
        std::string data;

        Block &Add(uint32_t data_word, uint32_t time)
        {
            const uint32_t words[2] = {time, data_word};
            data.append(reinterpret_cast<const char *>(words), sizeof(words));
            return *this;
        }
        Block &Sync(unsigned module, uint32_t high, uint32_t low = 0, unsigned code = TDR::sync100)
        { return Add(2u << 30 | module << 24 | code << 20 | high, low); }
        Block &Energy(unsigned module, unsigned channel, uint32_t time, uint16_t value, bool fail = false)
        { return Add(3u << 30 | uint32_t(fail) << 29 | module << 21 | channel << 16 | value, time); }
        Block &CFD(unsigned module, unsigned channel, uint32_t time, uint16_t value)
        { return Add(3u << 30 | module << 21 | 1u << 20 | channel << 16 | value, time); }
        Block &Hit(unsigned module, unsigned channel, uint32_t time, uint16_t value = 1)
        { return Energy(module, channel, time, value).CFD(module, channel, time, 0); }
        Block &Trace(unsigned module, unsigned channel, uint32_t time, uint16_t samples)
        {
            Add(1u << 30 | module << 21 | channel << 16 | samples, time);
            data.append(samples * sizeof(uint16_t), '\xFF'); // would be hits if it were parsed
            return *this;
        }

        std::string Bytes(uint32_t sequence, uint16_t endian = 1) const
        {
            TDR::Header_t h{{}, sequence, 1, 1, endian, endian, uint32_t(data.size())};
            std::memcpy(h.id, TDR::MAGIC, sizeof(h.id));
            return std::string(reinterpret_cast<const char *>(&h), sizeof(h)) + data + std::string(16, '\x5E');
        }
    };

    struct Result {
        std::vector<TDR::Hit_t> hits;
        TDR::Counters_t counters;
    };

    Result Parse(const std::vector<std::string> &files)
    {
        Result r;
        TDR::Parser parser([&r](const TDR::Hit_t &hit){ r.hits.push_back(hit); });
        for ( const auto &file : files ){
            parser.StartFile();
            const char *end = file.data() + file.size();
            for ( auto *pos = TDR::Parser::FindBlock(file.data(), end) ; pos < end ; )
                pos = parser.ParseBlock(pos, end);
        }
        parser.Finish();
        r.counters = parser.GetCounters();
        return r;
    }
}

TEST_CASE("TDR: a hit has the values of its items") {
    // Crate 1, slot 2, channel 5
    auto r = Parse({Block().Sync(10, 3, 100).Energy(10, 5, 200, 0x9234, true).CFD(10, 5, 200, 0x5678).Bytes(0)});
    REQUIRE(r.hits.size() == 1);
    CHECK(r.hits[0].address == ((1 << 8) | (2 << 4) | 5));
    CHECK(r.hits[0].energy == 0x9234); // all 16 bits
    CHECK(r.hits[0].cfd == 0x5678);
    CHECK(r.hits[0].fail);
    CHECK(r.hits[0].timestamp == 3 * TDR::ROLLOVER + 200);
    CHECK(r.counters.unpaired == 0);
}

TEST_CASE("TDR: interleaved hits come in the order of their energies") {
    auto r = Parse({Block().Sync(1, 0).Sync(2, 0)
        .Energy(1, 0, 10, 1).Energy(2, 0, 11, 2).CFD(2, 0, 11, 0).CFD(1, 0, 10, 0).Bytes(0)});
    REQUIRE(r.hits.size() == 2);
    CHECK(r.hits[0].energy == 1);
    CHECK(r.hits[1].energy == 2);
}

TEST_CASE("TDR: pairs across blocks, but not where blocks are missing") {
    const auto first = Block().Sync(1, 0).Energy(1, 0, 10, 1);
    const auto second = Block().CFD(1, 0, 10, 0).Hit(1, 0, 20);

    auto r = Parse({first.Bytes(4) + second.Bytes(5)});
    CHECK(r.hits.size() == 2);
    CHECK(r.counters.missing_blocks == 0);

    r = Parse({first.Bytes(4) + second.Bytes(8)});
    CHECK(r.hits.size() == 1);
    CHECK(r.counters.unpaired == 2);
    CHECK(r.counters.missing_blocks == 3);

    // A pair split over two files of a run
    r = Parse({first.Bytes(4), second.Bytes(5)});
    CHECK(r.hits.size() == 2);
}

TEST_CASE("TDR: the last items of a block and the last block are read") {
    Block block;
    block.Sync(1, 0);
    for ( uint32_t i = 0 ; i < 10 ; ++i )
        block.Hit(1, 0, i);
    CHECK(Parse({block.Bytes(0)}).hits.size() == 10);
}

TEST_CASE("TDR: rollover of the timestamp before the next SYNC") {
    const uint32_t top = TDR::ROLLOVER - 1;
    auto r = Parse({Block().Sync(1, 7, top - 10).Hit(1, 0, top)
        .Hit(1, 1, 5)                      // rolled over, SYNC still to come
        .Sync(1, 8, 6).Hit(1, 0, 7)
        .Hit(1, 0, top)                    // from just before the rollover, arriving late
        .Bytes(0)});
    REQUIRE(r.hits.size() == 4);
    CHECK(r.hits[0].timestamp == 7 * TDR::ROLLOVER + top);
    CHECK(r.hits[1].timestamp == 8 * TDR::ROLLOVER + 5);
    CHECK(r.hits[2].timestamp == 8 * TDR::ROLLOVER + 7);
    CHECK(r.hits[3].timestamp == 7 * TDR::ROLLOVER + top);
}

TEST_CASE("TDR: items before the first SYNC of their module are dropped") {
    auto r = Parse({Block().Sync(2, 0).Hit(1, 0, 5).Hit(2, 0, 6).Sync(1, 0, 7).Hit(1, 0, 8).Bytes(0)});
    CHECK(r.hits.size() == 2);
    CHECK(r.counters.no_time == 2);

    // Another run does not use the time of the previous one
    r = Parse({Block().Sync(1, 100).Hit(1, 0, 5).Bytes(9), Block().Hit(1, 0, 5).Sync(1, 0, 6).Hit(1, 0, 8).Bytes(0)});
    REQUIRE(r.hits.size() == 2);
    CHECK(r.hits[1].timestamp == 8);
    CHECK(r.counters.no_time == 2);
    CHECK(r.counters.missing_blocks == 0);
}

TEST_CASE("TDR: an energy without CFD does not hold back later hits") {
    Block block;
    block.Sync(1, 0).Energy(1, 0, 1, 1);
    for ( uint32_t i = 0 ; i < 100 ; ++i )
        block.Hit(1, 1, 10 + i);
    auto r = Parse({block.Bytes(0)});
    CHECK(r.hits.size() == 100);
    CHECK(r.counters.unpaired == 1);
}

TEST_CASE("TDR: traces, other information and unknown items are skipped") {
    auto r = Parse({Block().Sync(1, 0).Hit(1, 0, 1).Trace(1, 0, 1, 8).Sync(1, 99, 2, 13).Add(0, 0).Hit(1, 0, 3).Bytes(0)});
    REQUIRE(r.hits.size() == 2);
    CHECK(r.hits[1].timestamp == 3);
    CHECK(r.counters.traces == 1);
    CHECK(r.counters.unknown == 1);

    // Longer than what is left of the block
    auto cut = Block().Sync(1, 0).Hit(1, 0, 1).Trace(1, 0, 1, 8);
    cut.data.resize(cut.data.size() - 8);
    CHECK(Parse({cut.Bytes(0) + Block().Hit(1, 0, 9).Bytes(1)}).hits.size() == 2);
}

TEST_CASE("TDR: damaged files") {
    const auto good = Block().Sync(1, 0).Hit(1, 0, 1).Hit(1, 0, 2).Bytes(0);
    CHECK(Parse({good.substr(0, good.size() - 16 - 4)}).hits.size() == 1); // cut in the last item
    CHECK(Parse({good + good.substr(0, 12)}).hits.size() == 2); // cut in a header

    auto r = Parse({Block().Sync(1, 0).Hit(1, 0, 1).Bytes(0, 0x0100) + good});
    CHECK(r.hits.size() == 2);
    CHECK(r.counters.bad_blocks == 1);
}

TEST_CASE("TDR: order of the files") {
    std::vector<std::string> files = {"/d/R74_10", "/d/R74_2", "/e/R8_1", "/d/R74_0"};
    CHECK(Task::TDRReader::SortFiles(files));
    CHECK(files == std::vector<std::string>{"/e/R8_1", "/d/R74_0", "/d/R74_2", "/d/R74_10"});

    std::vector<std::string> other = {"b_1", "a.data"};
    CHECK_FALSE(Task::TDRReader::SortFiles(other));
    CHECK(other == std::vector<std::string>{"b_1", "a.data"});
}

TEST_CASE("TDR: from file to calibrated entries, the same as from XIA data") {
    std::istringstream yaml(R"(
setup:
  crates:
    - crate: 1
      slots:
        - {slot: 2, speed: 500, detectors: [{channel: 5, type: labr, detectorID: 0}]}
        - {slot: 3, speed: 250, detectors: [{channel: 0, type: eDet, detectorID: 0}]}
calibration:
  labr: {quad: [0], gain: [2], shift: [10], time_shift: [-3.5]}
  eDet: {quad: [0], gain: [1], shift: [0], time_shift: [0]}
)");
    auto config = OCL::ConfigManager::FromFile(yaml);

    const auto path = std::filesystem::temp_directory_path() / "xia2tree_unit_tdr_1";
    std::ofstream(path, std::ios::binary) << Block().Sync(10, 1).Sync(11, 1).Sync(16, 1).Sync(63, 1)
        .Energy(10, 5, 100, 40000, true).CFD(10, 5, 100, 0x3000)
        .Hit(11, 0, 200)                      // 250 MHz module
        .Hit(10, 6, 300)                      // not in the setup
        .Hit(16, 0, 300).Hit(63, 15, 300)     // crates the setup can't have
        .Bytes(0);
    REQUIRE(Task::TDRReader::IsTDRFile(path.string()));

    Task::TDRReader reader({path.string()});
    Task::TDRCalibrator calibrator(config, reader.GetQueue());
    std::thread t1([&]{ reader.Run(); }), t2([&]{ calibrator.Run(); });
    std::vector<Entry_t> entries;
    Entry_t entry;
    while ( calibrator.GetQueue().wait_and_pop(entry) )
        entries.push_back(entry);
    t1.join(); t2.join();
    std::filesystem::remove(path);

    CHECK(reader.GetEntriesProcessed() == 5);
    REQUIRE(entries.size() == 2);
    const auto &tdr = entries[0];
    CHECK(tdr.type == DetectorType::labr);
    CHECK(tdr.adcvalue == 40000);
    CHECK(tdr.energy == doctest::Approx(80010).epsilon(1e-4));
    CHECK(tdr.trace.empty());
    CHECK(entries[1].timestamp == (TDR::ROLLOVER + 200) * 8);

    XIA_base_t raw{};
    raw.chanID = 5; raw.slotID = 2; raw.crateID = 1;
    raw.headerLen = 4; raw.eventLen = 4; raw.finishCode = true;
    raw.event_time_low = uint32_t(TDR::ROLLOVER + 100);
    raw.cfd_result = 0x3000; raw.eventEnergy = 40000;
    const auto xia = config(&raw);
    CHECK(xia.type == tdr.type);
    CHECK(xia.address == tdr.address);
    CHECK(xia.timestamp == tdr.timestamp);
    CHECK(xia.cfdcorr == tdr.cfdcorr);
    CHECK(xia.cfdfail == tdr.cfdfail);
    CHECK(xia.finishflag == tdr.finishflag);
    CHECK(xia.adcvalue == tdr.adcvalue);
}
