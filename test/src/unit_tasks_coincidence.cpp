// Tests for the steps after the trigger (Coincidence, the particle analysis as a filter, the tree
// writer) and for the tasks that run them.

#include "doctest/doctest.h"

#include "Tasks/Coincidence.h"
#include "Tasks/ParticleAnalysis.h"
#include "Tasks/StepTask.h"
#include "Tasks/TreeWriter.h"
#include "PhysicalParam/ParticleRange.h"

#include <histogram/Histogram1D.h>
#include <histogram/Histogram2D.h>
#include <norooto/File.h>

#include <cstdio>
#include <memory>
#include <sstream>
#include <string>
#include <utility>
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
    Task::Coincidence coincidence(config);
    Histograms &hist = coincidence.GetHistograms();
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
    Task::ParticleAnalysis particle(config);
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

    CHECK(particle.Accepts(BuildEvent(particle_event(4000, {}), 0))); // Process has to look at it
    CHECK_FALSE(particle.Accepts(BuildEvent(particle_event(2700, {prompt}), 2)));
    CHECK_FALSE(particle.Accepts(BuildEvent(particle_event(2700, {prompt}), -1)));
}

namespace {

// Writes down the trigger energy of the events it gets, and drops those above a limit.
class Recorder : public Task::EventStep {
    std::vector<double> &seen;
    double limit;
    bool accept_all;
public:
    Recorder(std::vector<double> &_seen, double _limit, bool _accept_all = true)
        : seen(_seen), limit(_limit), accept_all(_accept_all) {}
    const char *name() const override { return "Recorder"; }
    bool Process(const Triggered_event &event) override {
        seen.push_back(event.GetTrigger()->energy);
        return seen.back() <= limit;
    }
    bool Accepts(const Triggered_event &event) const override {
        return accept_all || event.GetTrigger()->energy <= limit;
    }
};

template<typename... Steps>
Task::StepGroup group(std::unique_ptr<Steps>... steps)
{
    Task::StepGroup g;
    (g.push_back(std::move(steps)), ...);
    return g;
}

std::unique_ptr<Task::TEventQueue_t> make_input(const std::vector<std::pair<std::vector<Entry_t>, int>> &events)
{
    auto input = std::make_unique<Task::TEventQueue_t>();
    for (const auto &event : events)
        input->push(event);
    input->mark_as_finish();
    return input;
}

} // namespace

TEST_CASE("StepTask: a step sees what the steps before it passed, in one thread or several") {
    std::vector<double> first, second, third;
    auto input = make_input({{particle_event(10, {}), 0}, {{}, 0}, {particle_event(30, {}), 0}, {particle_event(20, {}), 0}});
    auto a = std::make_unique<Recorder>(first, 25);
    auto b = std::make_unique<Recorder>(second, 15);
    auto c = std::make_unique<Recorder>(third, 100);

    std::vector<Task::StepGroup> groups;
    size_t expected_tasks = 0;
    SUBCASE("one task") {
        groups.push_back(group(std::move(a), std::move(b), std::move(c)));
        expected_tasks = 1;
    }
    SUBCASE("one task each, and empty groups are skipped") {
        groups.emplace_back();
        groups.push_back(group(std::move(a)));
        groups.push_back(group(std::move(b)));
        groups.emplace_back();
        groups.push_back(group(std::move(c)));
        expected_tasks = 3;
    }
    SUBCASE("mixed") {
        groups.push_back(group(std::move(a), std::move(b)));
        groups.push_back(group(std::move(c)));
        expected_tasks = 2;
    }
    auto tasks = Task::ConnectSteps(*input, std::move(groups));
    REQUIRE(tasks.size() == expected_tasks);
    for (auto &task : tasks)
        task->Run();
    CHECK(tasks.front()->GetEntriesProcessed() == 4); // the empty event is counted, but not analysed
    CHECK(first == std::vector<double>{10, 30, 20});
    CHECK(second == std::vector<double>{10, 20});
    CHECK(third == std::vector<double>{10});
}

TEST_CASE("StepTask: events the next step does not accept are not queued") {
    std::vector<double> first, second;
    auto input = make_input({{particle_event(10, {}), 0}, {particle_event(30, {}), 0}});
    std::vector<Task::StepGroup> groups;
    groups.push_back(group(std::make_unique<Recorder>(first, 100)));
    groups.push_back(group(std::make_unique<Recorder>(second, 25, false)));
    auto tasks = Task::ConnectSteps(*input, std::move(groups));
    for (auto &task : tasks)
        task->Run();
    CHECK(first == std::vector<double>{10, 30});
    CHECK(second == std::vector<double>{10});
    CHECK(tasks[1]->GetEntriesProcessed() == 1);
}

TEST_CASE("StepTask: two steps cannot have the same histogram") {
    std::vector<double> seen;
    auto input = make_input({});
    auto a = std::make_unique<Recorder>(seen, 0), b = std::make_unique<Recorder>(seen, 0);
    a->GetHistograms().Create1D("energy", "", 10, 0, 10, "", "a");
    b->GetHistograms().Create1D("energy", "", 10, 0, 10, "", "b");
    bool same = false;
    SUBCASE("same name in different directories") {}
    SUBCASE("same name and directory, in different threads") {
        a->GetHistograms().Create1D("time", "", 10, 0, 10, "", "x");
        b->GetHistograms().Create2D("time", "", 10, 0, 10, "", 10, 0, 10, "", "x");
        same = true;
    }
    std::vector<Task::StepGroup> groups;
    groups.push_back(group(std::move(a)));
    groups.push_back(group(std::move(b)));
    if (same)
        CHECK_THROWS_AS(Task::ConnectSteps(*input, std::move(groups)), std::invalid_argument);
    else
        CHECK(Task::ConnectSteps(*input, std::move(groups)).size() == 2);
}

TEST_CASE("StepTask: needs a step, and is named after its steps") {
    auto input = make_input({});
    CHECK_THROWS(Task::StepTask(*input, {}));
    std::vector<double> seen;
    Task::StepTask task(*input, group(std::make_unique<Recorder>(seen, 0), std::make_unique<Recorder>(seen, 0)));
    CHECK(std::string(task.name()) == "Recorder+Recorder");
}

TEST_CASE("StepTask: only useful events pass the analysis, and the tree writer drops none") {
    const auto config = make_config();
    const auto useful = particle_event(2700, {make_entry(labr, 4, 1332, 1002)});
    const auto useless = particle_event(4000, {make_entry(labr, 4, 1332, 1002)});
    // -1: as with sort type gap
    auto input = make_input({{useful, 0}, {useless, 0}, {useful, -1}, {useful, 0}});
    const char *filename = "unit_tasks_coincidence.root";

    norooto::File file(filename);
    std::vector<double> passed;
    std::vector<Task::StepGroup> groups;
    groups.push_back(group(std::make_unique<Task::TreeWriter>(file.Root(), false)));
    SUBCASE("analysis in one task") {
        groups.push_back(group(std::make_unique<Task::Coincidence>(config), std::make_unique<Task::ParticleAnalysis>(config),
                               std::make_unique<Recorder>(passed, 1e6)));
    }
    SUBCASE("analysis in one task per step") {
        groups.push_back(group(std::make_unique<Task::Coincidence>(config)));
        groups.push_back(group(std::make_unique<Task::ParticleAnalysis>(config)));
        groups.push_back(group(std::make_unique<Recorder>(passed, 1e6)));
    }
    auto tasks = Task::ConnectSteps(*input, std::move(groups));
    for (auto &task : tasks)
        task->Run();
    CHECK(tasks[1]->GetEntriesProcessed() == 4);
    CHECK(passed == std::vector<double>{2700, 2700});
    file.Close();
    std::remove(filename);
}
