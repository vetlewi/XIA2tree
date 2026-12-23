// Tests for Task::Singles: every entry passes through unchanged, each fills the energy
// spectra of its detector type once (separate ones if the CFD failed), and charge integrator entries are counted over time.

#include "doctest/doctest.h"

#include "Tasks/Singles.h"
#include "Tasks/Queue.h"

#include <histogram/Histogram1D.h>
#include <histogram/Histogram2D.h>

#include <cstdlib>
#include <memory>
#include <string>
#include <vector>

namespace {

Entry_t make_entry(DetectorType type, unsigned short id, unsigned short adc, double energy, long long timestamp, bool cfdfail = false)
{
    Entry_t e{};
    e.type = type;
    e.detectorID = id;
    e.adcvalue = adc;
    e.energy = energy;
    e.timestamp = timestamp;
    e.cfdcorr = drand48() * 2 - 1;
    e.cfdfail = cfdfail;
    return e;
}

double Content(Histogram2Dp h, double x, double y)
{
    return h->GetBinContent(h->GetAxisX().FindBin(x), h->GetAxisY().FindBin(y));
}

// Feeds `entries` through a Singles task and keeps what it passes on. The whole input fits
// in one queue, so the task can run on this thread.
struct SinglesRun {
    std::unique_ptr<Task::EntryQueue_t> input = std::make_unique<Task::EntryQueue_t>();
    std::unique_ptr<Task::Singles> singles;
    std::vector<Entry_t> passed;

    SinglesRun(const std::vector<Entry_t> &entries, const Task::Singles::DetectorCounts_t &counts)
    {
        singles = std::make_unique<Task::Singles>(*input, counts);
        for (const auto &e : entries)
            input->push(e);
        input->mark_as_finish();
        singles->Run();
        Entry_t out;
        while (singles->GetQueue().wait_and_pop(out))
            passed.push_back(out);
    }
};

const Task::Singles::DetectorCounts_t all_detectors = {
    {labr, 30}, {deDet, 64}, {eDet, 8}, {ppac, 4}, {oscarF, 32}, {oscarB, 32}};

} // namespace

TEST_CASE("Singles: passes every entry on unchanged and in order") {
    const std::vector<Entry_t> entries = {
        make_entry(labr, 3, 1000, 661.7, 10), make_entry(qint, 0, 5, 0, 20), // qint has no spectra
        make_entry(eDet, 2, 2000, 8000, 30),  make_entry(unused, 0, 1, 0, 40),
        make_entry(labr, 3, 1001, 662.0, 50, true)};
    SinglesRun run(entries, all_detectors);

    REQUIRE(run.passed.size() == entries.size());
    for (size_t i = 0; i < entries.size(); ++i) {
        CAPTURE(i);
        CHECK(run.passed[i].type == entries[i].type);
        CHECK(run.passed[i].detectorID == entries[i].detectorID);
        CHECK(run.passed[i].adcvalue == entries[i].adcvalue);
        CHECK(run.passed[i].energy == entries[i].energy);
        CHECK(run.passed[i].timestamp == entries[i].timestamp);
        CHECK(run.passed[i].cfdcorr == entries[i].cfdcorr);
        CHECK(run.passed[i].cfdfail == entries[i].cfdfail);
    }
    CHECK(run.singles->GetEntriesProcessed() == entries.size());
}

TEST_CASE("Singles: fills the raw and calibrated energy of each entry once, by detector ID") {
    SinglesRun run({make_entry(labr, 3, 1000, 661.7, 10), make_entry(labr, 3, 1000, 661.7, 20),
                    make_entry(labr, 29, 4000, 2614.5, 30), make_entry(deDet, 63, 300, 1500, 40),
                    make_entry(oscarB, 31, 9000, 4400, 50), make_entry(rfchan, 1, 7, 0, 60)},
                   all_detectors);
    auto &hist = run.singles->GetHistograms();

    auto *energy_labr = hist.Find2D("energy_labr");
    auto *energy_cal_labr = hist.Find2D("energy_cal_labr");
    REQUIRE(energy_labr);
    REQUIRE(energy_cal_labr);
    CHECK(Content(energy_labr, 1000, 3) == 2);
    CHECK(Content(energy_labr, 4000, 29) == 1);
    CHECK(Content(energy_cal_labr, 661.7, 3) == 2);
    CHECK(Content(energy_cal_labr, 2614.5, 29) == 1);
    CHECK(energy_labr->GetEntries() == 3);
    CHECK(energy_cal_labr->GetEntries() == 3);

    CHECK(Content(hist.Find2D("energy_si_de"), 300, 63) == 1);
    CHECK(Content(hist.Find2D("energy_cal_si_de"), 1500, 63) == 1);
    CHECK(Content(hist.Find2D("energy_oscarB"), 9000, 31) == 1);
    CHECK(hist.Find2D("energy_si_e")->GetEntries() == 0);

    // No entry had a CFD fail
    for (const auto &[type, num] : all_detectors) {
        const std::string name = Task::Singles::SpectrumName(type);
        CAPTURE(name);
        CHECK(hist.Find2D("energy_" + name + "_cfdfail")->GetEntries() == 0);
        CHECK(hist.Find2D("energy_cal_" + name + "_cfdfail")->GetEntries() == 0);
    }
}

TEST_CASE("Singles: entries with a CFD fail fill only the _cfdfail spectra") {
    SinglesRun run({make_entry(labr, 3, 1000, 661.7, 10), make_entry(labr, 3, 1000, 661.7, 20, true),
                    make_entry(labr, 3, 1000, 661.7, 30, true), make_entry(labr, 29, 4000, 2614.5, 40, true),
                    make_entry(deDet, 63, 300, 1500, 50, true)},
                   all_detectors);
    auto &hist = run.singles->GetHistograms();

    auto *energy = hist.Find2D("energy_labr");
    auto *energy_cal = hist.Find2D("energy_cal_labr");
    auto *energy_fail = hist.Find2D("energy_labr_cfdfail");
    auto *energy_cal_fail = hist.Find2D("energy_cal_labr_cfdfail");
    REQUIRE(energy);
    REQUIRE(energy_cal);
    REQUIRE(energy_fail);
    REQUIRE(energy_cal_fail);

    CHECK(Content(energy, 1000, 3) == 1);
    CHECK(Content(energy_cal, 661.7, 3) == 1);
    CHECK(energy->GetEntries() == 1);
    CHECK(energy_cal->GetEntries() == 1);

    CHECK(Content(energy_fail, 1000, 3) == 2);
    CHECK(Content(energy_fail, 4000, 29) == 1);
    CHECK(Content(energy_cal_fail, 661.7, 3) == 2);
    CHECK(Content(energy_cal_fail, 2614.5, 29) == 1);
    CHECK(energy_fail->GetEntries() == 3);
    CHECK(energy_cal_fail->GetEntries() == 3);

    // Each detector type has its own
    CHECK(Content(hist.Find2D("energy_si_de_cfdfail"), 300, 63) == 1);
    CHECK(Content(hist.Find2D("energy_cal_si_de_cfdfail"), 1500, 63) == 1);
    CHECK(hist.Find2D("energy_si_de")->GetEntries() == 0);
    CHECK(hist.Find2D("energy_cal_si_de")->GetEntries() == 0);

    CHECK(run.passed.size() == 5); // still passed on to the next task
}

TEST_CASE("Singles: spectra have the expected names, binning, detector axes and directories") {
    SinglesRun run({}, all_detectors);
    auto &hist = run.singles->GetHistograms();
    for (const auto &[type, num] : all_detectors) {
        const std::string name = Task::Singles::SpectrumName(type);
        CAPTURE(name);
        for (const std::string suffix : {"", "_cfdfail"}) {
            CAPTURE(suffix);
            auto *energy = hist.Find2D("energy_" + name + suffix);
            auto *energy_cal = hist.Find2D("energy_cal_" + name + suffix);
            REQUIRE(energy);
            REQUIRE(energy_cal);
            CHECK(energy->GetAxisX().GetBinCount() == 65536);
            CHECK(energy_cal->GetAxisX().GetBinCount() == 16384);
            CHECK(energy->GetAxisY().GetBinCount() == num);
            CHECK(energy_cal->GetAxisY().GetBinCount() == num);
            CHECK(energy->GetPath() == "singles/" + name);
            CHECK(energy_cal->GetPath() == "singles/" + name);
        }
    }
    CHECK(hist.GetAll2D().size() == 4 * all_detectors.size());
    CHECK(hist.Find1D("chargeIntegrator")->GetPath() == "singles");
}

TEST_CASE("Singles: detector types left out of the counts get no spectra but still pass") {
    SinglesRun run({make_entry(labr, 3, 1000, 661.7, 10), make_entry(eDet, 2, 2000, 8000, 20)},
                   {{eDet, 8}});
    auto &hist = run.singles->GetHistograms();
    CHECK(hist.GetAll2D().size() == 4);
    CHECK(Content(hist.Find2D("energy_si_e"), 2000, 2) == 1);
    CHECK(run.passed.size() == 2);
}

TEST_CASE("Singles: counts charge integrator entries per second of timestamp") {
    // Timestamps are in ns; the charge integrator has one bin per second.
    SinglesRun run({make_entry(qint, 0, 0, 0, 1'500'000'000LL), make_entry(qint, 0, 0, 0, 1'900'000'000LL),
                    make_entry(labr, 3, 1000, 661.7, 2'500'000'000LL),   // not a qint: not counted
                    make_entry(qint, 1, 0, 0, 3'600'000'000'000LL)},     // one hour in
                   {{labr, 30}});
    auto *ci = run.singles->GetHistograms().Find1D("chargeIntegrator");
    REQUIRE(ci);
    CHECK(ci->GetAxisX().GetBinCount() == 86400);
    CHECK(ci->GetBinContent(ci->GetAxisX().FindBin(1.5)) == 2);
    CHECK(ci->GetBinContent(ci->GetAxisX().FindBin(2.5)) == 0);
    CHECK(ci->GetBinContent(ci->GetAxisX().FindBin(3600.5)) == 1);
    CHECK(ci->GetEntries() == 3);
    CHECK(run.passed.size() == 4);
}
