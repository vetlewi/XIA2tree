// Prototype: the coincidence and particle parts of the Sorter as two separate stages.
#ifndef COINCIDENCE_H
#define COINCIDENCE_H

#include "Sort.h"
#include <cstdlib>

namespace Task {

    //! Time and multiplicity spectra of every triggered event, and the user sort.
    class CoincidenceHistograms {
        Detector_Histograms_t labr, si_de, si_e, oscar_F, oscar_B, ppacs;
        Histogram2Dp oscarF_oscarB_coincidence;
        Histogram2Dp oscar_ede[4];
        Histogram1Dp time_f05b15;
        Histogram3Dp time_fb;
        const OCL::UserConfiguration configuration;
        UserSortManager userSort;
    public:
        CoincidenceHistograms(Histograms &histograms, const OCL::UserConfiguration &config, const char *custom_sort);
        //! Returns false if later stages should not see the event (no trigger, or its CFD failed).
        bool Process(const Triggered_event &event);
    };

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
        void Process(const Triggered_event &event);
    };

    using TriggeredQueue_t = BatchedQueue<Triggered_event, 64, 64>;

    //! Builds the event, runs the coincidence part, and either runs the particle part in this
    //! thread (`chained`) or hands the event over to a ParticleAnalysis task through a queue.
    class Coincidence : public Base {
        TEventQueue_t &input_queue;
        TriggeredQueue_t output_queue;
        Histograms histograms;
        CoincidenceHistograms hm;
        const OCL::UserConfiguration &userConfig;
        std::unique_ptr<ROOT::TTreeManager> tree;
        ParticleHistograms *chained;
    public:
        CLASS_NAME(Sorter) // the metadata looks up the number of triggered events by this name
        Coincidence(TEventQueue_t &input, const OCL::UserConfiguration &config, noroot::Directory *tree_directory,
                    bool keep_traces, const char *user_sort, ParticleHistograms *chained = nullptr)
            : input_queue( input ), hm( histograms, config, user_sort ), userConfig( config )
            , tree( tree_directory ? new ROOT::TTreeManager(*tree_directory, keep_traces) : nullptr )
            , chained( chained ) {}
        TriggeredQueue_t &GetQueue() { return output_queue; }
        Histograms &GetHistograms() { return histograms; }

        void Run() override
        {
            QueueWorker worker(output_queue);
            std::pair<std::vector<Entry_t>, int> entries;
            const bool filter = std::getenv("XIA_FILTER");
            const bool gap = userConfig.GetSortType() == CLI::sort_type::gap;
            while ( input_queue.wait_and_pop(entries) ){
                ++entries_processed;
                if ( entries.first.empty() || ( gap && entries.second > 0 ) )
                    continue;
                // The constructors copy the entries, as in the Sorter
                Triggered_event event = gap ? Triggered_event(entries.first)
                                            : Triggered_event(entries.first, entries.first[entries.second]);
                const bool pass = hm.Process(event);
                if ( tree ) tree->Fill(event);
                // The particle part only uses events triggered by a dE detector
                if ( !pass || ( filter && event.GetTrigger()->type != DetectorType::deDet ) )
                    continue;
                if ( chained )
                    chained->Process(event);
                else
                    output_queue.push(std::move(event));
            }
            is_done = true;
            tree.reset(nullptr);
        }
    };

    class ParticleAnalysis : public Base {
        TriggeredQueue_t &input_queue;
        Histograms histograms;
        ParticleHistograms hm;
    public:
        CLASS_NAME(ParticleAnalysis)
        ParticleAnalysis(TriggeredQueue_t &input, const OCL::UserConfiguration &config)
            : input_queue( input ), hm( histograms, config ) {}
        Histograms &GetHistograms() { return histograms; }
        void Run() override
        {
            Triggered_event event;
            while ( input_queue.wait_and_pop(event) ){
                ++entries_processed;
                hm.Process(event);
            }
            is_done = true;
        }
    };
}

#endif // COINCIDENCE_H
