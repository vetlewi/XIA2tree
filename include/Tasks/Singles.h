//
// Created by Vetle Wegner Ingeberg on 21/12/2026.
//

#ifndef XIA2TREE_SINGLES_H
#define XIA2TREE_SINGLES_H

#include <Task.h>
#include <Queue.h>

#include <histogram/Histograms.h>

#include <array>
#include <cstddef>
#include <functional>
#include <map>
#include <mutex>

namespace OCL {
    class UserConfiguration;
}

namespace Task {

    //! Fills the singles spectra and passes every entry on unchanged.
    /*!
     * Sits between the Buffer and the Splitter, so it sees every time-ordered entry exactly
     * once, before any grouping or triggering. For each detector type it fills the raw
     * (energy_<det>) and calibrated (energy_cal_<det>) energy spectra against detector ID,
     * and it counts the charge integrator (qint) entries over time (chargeIntegrator).
     * Entries with a CFD fail fill energy_<det>_cfdfail and energy_cal_<det>_cfdfail instead.
     *
     * Entry filters (pileup, CFD failures, bad channels) belong right after the spectra are
     * filled, before the entry is passed on, so the Splitter groups only what is kept.
     */
    class Singles : public Base
    {
    public:
        //! Number of detectors of each type with spectra; types left out get none.
        using DetectorCounts_t = std::map<DetectorType, size_t>;

    private:
        struct Spectra_t {
            Histogram2Dp energy = nullptr;     //!< Raw ADC value vs detector ID
            Histogram2Dp energy_cfdfail = nullptr; //!< Raw ADC value vs detector ID - when there is CFD fail
            Histogram2Dp energy_cal = nullptr; //!< Calibrated energy vs detector ID
            Histogram2Dp energy_cfdfail_cal = nullptr; //!< Calibrated energy vs detector ID - when there is CFD fail
        };

        EntryQueue_t &input_queue;
        EntryQueue_t output_queue;
        Histograms histograms;
        std::mutex histogram_mutex;
        std::array<Spectra_t, DetectorType::unused + 1> spectra; //!< Indexed by DetectorType
        Histogram1Dp chargeIntegrator; //!< qint entries per second of timestamp

        void Fill(const Entry_t &entry);

    public:
        CLASS_NAME(Singles)
        Singles(EntryQueue_t &input, const DetectorCounts_t &num_detectors);
        //! Spectra for LaBr, dE, E, PPAC, OSCAR front and back, sized from the configuration.
        Singles(EntryQueue_t &input, const OCL::UserConfiguration &config);

        EntryQueue_t &GetQueue(){ return output_queue; }
        void Run() override;

        //! The singles spectra. Read them only after Run() has finished.
        Histograms &GetHistograms() { return histograms; }

        //! Call `reader` with the spectra. Safe while Run() is running, which waits meanwhile.
        void ReadHistograms(const std::function<void(Histograms &)> &reader){
            std::lock_guard lock(histogram_mutex);
            reader(histograms);
        }

        //! Name used in the spectra of a detector type ("labr", "si_de", ...), or nullptr
        //! for types that have no spectra.
        static const char *SpectrumName(const DetectorType &type);
    };

}

#endif //XIA2TREE_SINGLES_H
