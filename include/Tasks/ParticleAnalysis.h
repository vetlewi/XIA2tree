#ifndef PARTICLEANALYSIS_H
#define PARTICLEANALYSIS_H

#include "EventStep.h"
#include "Sort.h"

#include <vector>

namespace Task {

    //! dE-E, particle gate, excitation energy and particle-gamma spectra of dE triggered events.
    class ParticleAnalysis : public EventStep {
        const OCL::UserConfiguration configuration;
        std::vector<Particle_telescope_t> telescopes;
        std::vector<Histogram2Dp> ede_spectra;
        std::vector<Histogram3Dp> prompt_per_ring, background_per_ring;
        Histogram2Dp ede_time, thickness, particle_energy, labr_energy_gated, labr_energy_cal_gated;
        Histogram2Dp alfna_prompt, alfna_background, ts_ex_above_Sn, mult_ex;
        Histogram3Dp alfna_prompt_per_labr, alfna_background_per_labr;
    public:
        explicit ParticleAnalysis(const OCL::UserConfiguration &config);
        const char *name() const override { return "ParticleAnalysis"; }
        //! Keeps only useful particle-gamma events: a dE trigger with exactly one dE and one E
        //! hit in its telescope, inside the particle gate, and a LaBr hit in the prompt or the
        //! background time gate.
        bool Process(const Triggered_event &event) override;
        //! Only events with a dE trigger.
        bool Accepts(const Triggered_event &event) const override;
    };
}

#endif // PARTICLEANALYSIS_H
