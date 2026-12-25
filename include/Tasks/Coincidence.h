#ifndef COINCIDENCE_H
#define COINCIDENCE_H

#include "EventStep.h"
#include "ConfigManager.h"
#include "event.h"

#include <string>

namespace Task {

    //! Energy, time and multiplicity spectra of every triggered event.
    class Coincidence : public EventStep {

        struct Detector_Histograms_t {
            Histogram2Dp energy;
            Histogram2Dp time;
            Histogram2Dp time_CFDfail;
            Histogram1Dp mult;

            Detector_Histograms_t(Histograms &hist, const std::string &name, const size_t &num);

            //! Calibrated energy, time (relative to start) and multiplicity spectra. A hit that is
            //! in several events is counted in each; Task::Singles counts every hit once.
            void Fill(const subvector<Entry_t> &subvec, const Entry_t *start = nullptr);
        };


        Detector_Histograms_t labr;
        Detector_Histograms_t si_de;
        Detector_Histograms_t si_e;
        Detector_Histograms_t oscar_F;
        Detector_Histograms_t oscar_B;
        Detector_Histograms_t ppacs;

        const OCL::UserConfiguration configuration;

    public:
        explicit Coincidence(const OCL::UserConfiguration &config);
        const char *name() const override { return "Coincidence"; }
        //! Drops the event if the CFD of the trigger failed.
        bool Process(const Triggered_event &event) override;
    };
}

#endif // COINCIDENCE_H
