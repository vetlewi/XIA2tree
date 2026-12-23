// Prototype: the coincidence part of the Sorter as a separate stage.
#ifndef COINCIDENCE_H
#define COINCIDENCE_H

#include "Task.h"
#include "Queue.h"
#include "ConfigManager.h"
#include "event.h"

#include <histogram/Histograms.h>

#include <string>

namespace Task {

    class ParticleHistograms;

    //! Energy, time and multiplicity spectra of every triggered event.
    class CoincidenceHistograms {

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
        CoincidenceHistograms(Histograms &histograms, const OCL::UserConfiguration &config);
        //! Returns false if later stages should not see the event (the CFD of the trigger failed).
        bool Process(const Triggered_event &event);
    };

    //! Builds the event and runs the coincidence part, then the particle part if it is to run in
    //! this thread (`chained`). Events that pass go to the next task, if GetQueue() was called.
    class Coincidence : public Base {
        TEventQueue_t &input_queue;
        TriggeredQueue_t output_queue;
        bool has_output = false;
        Histograms histograms;
        CoincidenceHistograms hm;
        ParticleHistograms *chained;
    public:
        CLASS_NAME(Sorter) // the metadata looks up the number of triggered events by this name
        Coincidence(TEventQueue_t &input, const OCL::UserConfiguration &config, ParticleHistograms *chained = nullptr);
        ~Coincidence() override = default;
        //! The queue of events that passed. Call before the task runs, and only to consume it.
        TriggeredQueue_t &GetQueue() { has_output = true; return output_queue; }
        Histograms &GetHistograms() { return histograms; }
        void Run() override;
    };
}

#endif // COINCIDENCE_H
