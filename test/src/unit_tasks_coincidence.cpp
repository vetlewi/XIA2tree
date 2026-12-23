// Tests for the stages after the trigger: Coincidence, the particle analysis as a filter, and
// the tree writer.

#include "doctest/doctest.h"

#include "Tasks/Coincidence.h"
#include "Tasks/ParticleAnalysis.h"
#include "Tasks/TreeWriter.h"
#include "PhysicalParam/ParticleRange.h"

#include <histogram/Histogram1D.h>
#include <histogram/Histogram2D.h>
#include <noroot/File.h>

#include <cstdio>
#include <memory>
#include <sstream>
#include <vector>

namespace {

Entry_t make_entry(DetectorType type, unsigned short id, double energy, long long timestamp, bool cfdfail = false)
{
    Entry_t e{};
    e.type = type;
    e.detectorID = id;
    e.energy = energy;
    e.timestamp = timestamp;
    e.cfdfail = cfdfail;
    return e;
}

// The range grows by 50 um per MeV, so a dE of 2700 keV is 135 um thick. Particle gate
// 110-160 um, prompt gate +-5 ns, background gate 50-60 ns.
OCL::UserConfiguration make_config()
{
    // The configuration keeps a reference to the range table
    static const ParticleRange table = []{
        std::vector<double> energy, range; // keV, um
        for (int i = 0; i <= 200; ++i) {
            energy.push_back(100 * i);
            range.push_back(5 * i);
        }
        return ParticleRange(energy.data(), range.data(), energy.size());
    }();
    std::istringstream yaml("setup: {detectors: {labr: 30, deDet: 64, eDet: 8}}\n"
                            "analysis: {a0: [15], a1: [-1], a2: [0], particle_gate: {lhs: 110, rhs: 160},"
                            " prompt: {lhs: -5, rhs: 5}, background: {lhs: 50, rhs: 60}}");
    return OCL::UserConfiguration::FromFile(yaml, deDet, CLI::sort_type::coincidence, table);
}

// dE in ring 3 of telescope 2, an E hit in the same telescope, and what is given.
std::vector<Entry_t> particle_event(double de_energy, std::vector<Entry_t> more)
{
    more.insert(more.begin(), {make_entry(deDet, 19, de_energy, 1000), make_entry(eDet, 2, 8000, 1010)});
    return more;
}

} // namespace

TEST_CASE("Coincidence: spectra are in coincidence/<detector>, filled for good events only") {
    const auto config = make_config();
    Histograms hist;
    Task::CoincidenceHistograms coincidence(hist, config);
    for (const char *name : {"energy_cal_labr", "time_labr", "time_labr_CFDfail"}) {
        CAPTURE(name);
        REQUIRE(hist.Find2D(name));
        CHECK(hist.Find2D(name)->GetPath() == "coincidence/labr");
    }
    REQUIRE(hist.Find1D("mult_labr"));
    CHECK(hist.Find1D("mult_labr")->GetPath() == "coincidence/labr");

    CHECK(coincidence.Process(BuildEvent(particle_event(2700, {make_entry(labr, 4, 1332, 1002),
                                                               make_entry(labr, 5, 1173, 1002, true)}), 0)));
    CHECK(hist.Find2D("energy_cal_labr")->GetEntries() == 2);
    CHECK(hist.Find2D("time_labr")->GetEntries() == 1);
    CHECK(hist.Find2D("time_labr_CFDfail")->GetEntries() == 1);
    CHECK(hist.Find2D("time_si_de")->GetEntries() == 0); // only the trigger itself

    auto bad_trigger = particle_event(2700, {make_entry(labr, 4, 1332, 1002)});
    bad_trigger[0].cfdfail = true;
    CHECK_FALSE(coincidence.Process(BuildEvent(bad_trigger, 0)));
    CHECK(hist.Find2D("energy_cal_labr")->GetEntries() == 2);
}

TEST_CASE("ParticleAnalysis: passes only gated particles with a gamma in a time gate") {
    const auto config = make_config();
    Histograms hist;
    Task::ParticleHistograms particle(hist, config);
    const auto prompt = make_entry(labr, 4, 1332, 1002);
    const auto background = make_entry(labr, 4, 1332, 1055);
    const auto outside = make_entry(labr, 4, 1332, 1030);

    CHECK(particle.Process(BuildEvent(particle_event(2700, {prompt}), 0)));
    CHECK(particle.Process(BuildEvent(particle_event(2700, {background}), 0)));
    CHECK(particle.Process(BuildEvent(particle_event(2700, {outside, prompt}), 0)));

    CHECK_FALSE(particle.Process(BuildEvent(particle_event(2700, {outside}), 0)));
    CHECK_FALSE(particle.Process(BuildEvent(particle_event(2700, {}), 0)));
    CHECK_FALSE(particle.Process(BuildEvent(particle_event(4000, {prompt}), 0))); // 200 um: not in the gate
    CHECK_FALSE(particle.Process(BuildEvent(particle_event(2700, {prompt, make_entry(eDet, 2, 100, 1010)}), 0)));
    CHECK_FALSE(particle.Process(BuildEvent(particle_event(2700, {prompt}), 2)));  // LaBr trigger
    CHECK_FALSE(particle.Process(BuildEvent(particle_event(2700, {prompt}), -1))); // no trigger
}

TEST_CASE("Pipeline: the tree writer passes all events on, the analysis only the useful ones") {
    const auto config = make_config();
    const auto useful = particle_event(2700, {make_entry(labr, 4, 1332, 1002)});
    const auto useless = particle_event(4000, {make_entry(labr, 4, 1332, 1002)});
    const char *filename = "unit_tasks_coincidence.root";

    auto input = std::make_unique<Task::MTEventQueue_t>();
    input->push({useful, 0});
    input->push({useless, 0});
    input->push({useful, -1}); // as with sort type gap
    input->push({useful, 0});
    input->mark_as_finish();

    noroot::File file(filename);
    auto writer = std::make_unique<Task::EventTreeWriter>(*input, file.Root(), false);
    Histograms hist;
    SUBCASE("particle part in the coincidence thread") {
        Task::ParticleHistograms particle(hist, config);
        auto coincidence = std::make_unique<Task::Coincidence>(writer->GetQueue(), config, &particle);
        auto &passed = coincidence->GetQueue();
        writer->Run();
        coincidence->Run();
        CHECK(writer->GetEntriesProcessed() == 4);
        CHECK(coincidence->GetEntriesProcessed() == 4);
        Triggered_event event;
        int n = 0;
        while (passed.wait_and_pop(event)) {
            ++n;
            CHECK(event.GetEntries().size() == useful.size());
            REQUIRE(event.GetTrigger());
            CHECK(event.GetTrigger()->energy == 2700);
        }
        CHECK(n == 2);
    }
    SUBCASE("particle part as its own task") {
        auto coincidence = std::make_unique<Task::Coincidence>(writer->GetQueue(), config);
        auto particle = std::make_unique<Task::ParticleAnalysis>(coincidence->GetQueue(), config);
        auto &passed = particle->GetQueue();
        writer->Run();
        coincidence->Run();
        particle->Run();
        CHECK(particle->GetEntriesProcessed() == 4);
        Triggered_event event;
        int n = 0;
        while (passed.wait_and_pop(event))
            ++n;
        CHECK(n == 2);
    }
    file.Close();
    std::remove(filename);
}
