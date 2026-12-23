// Prototype: the particle part of the Sorter as a separate stage.
#ifndef PARTICLEANALYSIS_H
#define PARTICLEANALYSIS_H

#include "Sort.h"

#include <vector>

namespace Task {

    //! dE-E, particle gate, excitation energy and particle-gamma spectra of dE triggered events.
    class ParticleHistograms {
        const OCL::UserConfiguration configuration;
        std::vector<Particle_telescope_t> telescopes;
        std::vector<Histogram2Dp> ede_spectra;
        std::vector<Histogram3Dp> prompt_per_ring, background_per_ring;
        Histogram2Dp ede_time, thickness, particle_energy, labr_energy_gated, labr_energy_cal_gated;
        Histogram2Dp alfna_prompt, alfna_background, ts_ex_above_Sn, mult_ex;
        Histogram3Dp alfna_prompt_per_labr, alfna_background_per_labr;
    public:
        ParticleHistograms(Histograms &histograms, const OCL::UserConfiguration &config);
        //! Returns true for useful particle-gamma events: a dE trigger with exactly one dE and one E
        //! hit in its telescope, inside the particle gate, and a LaBr hit in the prompt or the
        //! background time gate.
        bool Process(const Triggered_event &event);
    };

    //! Runs the particle part in its own thread, on the events a Coincidence task passes on.
    //! Events that pass the filter go to the next task, if GetQueue() was called.
    class ParticleAnalysis : public Base {
        TriggeredQueue_t &input_queue;
        TriggeredQueue_t output_queue;
        bool has_output = false;
        Histograms histograms;
        ParticleHistograms hm;
    public:
        CLASS_NAME(ParticleAnalysis)
        ParticleAnalysis(TriggeredQueue_t &input, const OCL::UserConfiguration &config);
        //! The queue of events that passed. Call before the task runs, and only to consume it.
        TriggeredQueue_t &GetQueue() { has_output = true; return output_queue; }
        Histograms &GetHistograms() { return histograms; }
        void Run() override;
    };
}

#endif // PARTICLEANALYSIS_H
