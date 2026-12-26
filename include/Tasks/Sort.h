//
// Created by Vetle Wegner Ingeberg on 06/03/2026.
//

#ifndef SORT_H
#define SORT_H

#include <functional>
#include <mutex>

#include <histogram/ThreadSafeHistograms.h>
#include <UserSort/UserSortManager.h>

#include "RootInterface/TTreeManager.h"

#include "ConfigManager.h"

#include "Task.h"
#include "Queue.h"
#include "event.h"

class ParticleRange;

namespace Task {
    namespace ROOT {
        class TTreeManager;
    }

    struct Detector_Histograms_t
    {
        Histogram2Dp time;
        Histogram2Dp time_CFDfail;
        Histogram1Dp mult;

        Detector_Histograms_t(Histograms &hist, const std::string &name, const size_t &num);

        //! Time (relative to start) and multiplicity spectra; the energy spectra are singles,
        //! filled by Task::Singles.
        void Fill(const subvector<Entry_t> &subvec,
                  const Entry_t *start = nullptr);

    };

    struct Particle_telescope_t
    {
        Histogram2Dp ede_spectra[NUM_SI_DE_TEL];
        Histogram2Dp ede_spectra_raw[NUM_SI_DE_TEL];

        Particle_telescope_t(Histograms &hist, const size_t &num);
        void Fill(const subvector<Entry_t> &deltaE, const subvector<Entry_t> &E);
        void Fill(const std::vector<Entry_t> &deltaE, const std::vector<Entry_t> &E);
    };

    class HistManager {
    private:
        const OCL::UserConfiguration configuration;

        Detector_Histograms_t labr;
        Detector_Histograms_t si_de;
        Detector_Histograms_t si_e;
        Detector_Histograms_t oscar_F;
        Detector_Histograms_t oscar_B;
        Detector_Histograms_t ppacs;

        //! Time energy spectra for particles.
        Particle_telescope_t particle_coincidence[NUM_SI_E_DET]; // Sorted by back number

        Histogram2Dp oscarF_oscarB_coincidence;
        Histogram2Dp oscar_ede[4];
        Histogram1Dp time_f05b15;
        Histogram3Dp time_fb;

        Histogram2Dp ede_spectra[NUM_SI_DE_TEL];
        Histogram2Dp ede_time;
        Histogram2Dp thickness;
        Histogram2Dp particle_energy;
        Histogram2Dp labr_energy_gated, labr_energy_cal_gated;
        Histogram2Dp alfna_prompt, alfna_background;
        Histogram3Dp alfna_prompt_per_labr, alfna_background_per_labr;
        Histogram3Dp alfna_prompt_per_labr_per_ring[NUM_SI_DE_DET], alfna_background_per_labr_per_ring[NUM_SI_DE_DET];
        Histogram2Dp ts_ex_above_Sn;
        Histogram2Dp mult_ex;
        UserSortManager userSort;

        Detector_Histograms_t *GetSpec(const DetectorType &type);
        inline Particle_telescope_t *GetPart(const size_t &num){ return ( num < NUM_SI_DE_TEL ) ? particle_coincidence+num : nullptr; }

    public:
        HistManager(Histograms &histograms, const OCL::UserConfiguration &configuration,
                    const char *custom_sort = nullptr);
        ~HistManager() = default;

        //! Fill spectra with an event
        void AddEntry(Triggered_event &buffer);

        //! Fill a single word
        //void AddEntry(const Entry_t &word);

        //! Fill spectra directly from iterators
        template<class It>
        inline void AddEntries(It start, It stop){
            using std::placeholders::_1;
            std::for_each(start, stop, [this](const auto &p){ this->AddEntry(p); });
        }

    };

    class Sorter  : public Base
    {
    private:
        Histograms histograms;
        std::mutex histogram_mutex;
        TEventQueue_t &input_queue;
        HistManager hm;
        const OCL::UserConfiguration& userConfig;
        std::unique_ptr<ROOT::TTreeManager> tree;

    public:
        CLASS_NAME(Sorter)
        //! tree_directory: where to write the tree of events, or nullptr for no tree.
        Sorter(TEventQueue_t &input, const OCL::UserConfiguration &config,
             norooto::Directory *tree_directory = nullptr, const bool& keep_traces = false, const char *user_sort = nullptr);
        ~Sorter() override = default;
        void Run() override;
        Histograms &GetHistograms() { return histograms; }

        //! Call `reader` with the histograms. Safe while Run() is running, which waits meanwhile.
        void ReadHistograms(const std::function<void(Histograms &)> &reader){
            std::lock_guard lock(histogram_mutex);
            reader(histograms);
        }
    };
};

#endif // SORT_H