//
// Created by Vetle Wegner Ingeberg on 21/12/2026.
//

#include "Singles.h"

#include "ConfigManager.h"

#include <histogram/Histogram1D.h>
#include <histogram/Histogram2D.h>

#include <string>
#include <utility>

using namespace Task;

const char *Singles::SpectrumName(const DetectorType &type)
{
    switch ( type ) {
        case DetectorType::labr : return "labr";
        case DetectorType::deDet : return "si_de";
        case DetectorType::eDet : return "si_e";
        case DetectorType::ppac : return "ppac";
        case DetectorType::oscarF : return "oscarF";
        case DetectorType::oscarB : return "oscarB";
        default : return nullptr;
    }
}

Singles::Singles(EntryQueue_t &input, const DetectorCounts_t &num_detectors)
    : input_queue( input )
    , output_queue( )
    , histograms( )
    , spectra( )
    , chargeIntegrator( histograms.Create1D("chargeIntegrator", "Charge integrator", 86400, 0, 86400, "Time [ns]", "singles") )
{
    for ( const auto &[type, num] : num_detectors ){
        const char *name_c = SpectrumName(type);
        if ( !name_c )
            continue;
        const std::string name(name_c);
        const std::string path = "singles/"+name; // directory in the output file
        auto &s = spectra[type];
        s.energy = histograms.Create2D("energy_"+name, "Energy spectra "+name,
                                       65536, 0, 65536, "Energy [ch]", num, 0, num, name+" ID", path);
        s.energy_cfdfail = histograms.Create2D("energy_"+name+"_cfdfail", "Energy spectra "+name+" CFD fail",
                                       65536, 0, 65536, "Energy [ch]", num, 0, num, name+" ID", path);
        s.energy_cal = histograms.Create2D("energy_cal_"+name, "energy spectra "+name+" (cal)",
                                           16384, 0, 16384, "Energy [keV]", num, 0, num, name+" ID", path);
        s.energy_cfdfail_cal = histograms.Create2D("energy_cal_"+name+"_cfdfail", "energy spectra "+name+" CFD fail (cal)",
                                           16384, 0, 16384, "Energy [keV]", num, 0, num, name+" ID", path);
    }
}

namespace {
    Singles::DetectorCounts_t CountsFrom(const OCL::UserConfiguration &config)
    {
        Singles::DetectorCounts_t counts;
        for ( auto type : {DetectorType::labr, DetectorType::deDet, DetectorType::eDet, DetectorType::ppac,
                           DetectorType::oscarF, DetectorType::oscarB} )
            counts[type] = config.GetNumDetectors(type);
        return counts;
    }
}

Singles::Singles(EntryQueue_t &input, const OCL::UserConfiguration &config)
    : Singles(input, CountsFrom(config))
{
}

void Singles::Fill(const Entry_t &entry)
{
    if ( entry.type == DetectorType::qint )
        chargeIntegrator->Fill(double(entry.timestamp) / 1e9); // seconds
    if ( entry.type < DetectorType::invalid || entry.type > DetectorType::unused )
        return;
    const auto &s = spectra[entry.type];
    if ( !s.energy )
        return;
    if ( !entry.cfdfail ) {
        s.energy->Fill(entry.adcvalue, entry.detectorID);
        s.energy_cal->Fill(entry.energy, entry.detectorID);
    } else {
        s.energy_cfdfail->Fill(entry.adcvalue, entry.detectorID);
        s.energy_cfdfail_cal->Fill(entry.energy, entry.detectorID);
    }
}

void Singles::Run()
{
    QueueWorker worker(output_queue);
    Entry_t entry;
    while ( input_queue.wait_and_pop(entry, [this]{ output_queue.flush(); }) ){
        ++entries_processed;
        {
            std::lock_guard lock(histogram_mutex);
            Fill(entry);
        }
        // Entry filters go here, before the entry is passed on.
        output_queue.push(std::move(entry));
    }
    output_queue.mark_as_finish();
    is_done = true;
}
