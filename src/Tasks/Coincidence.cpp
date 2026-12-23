#include "Coincidence.h"
#include "ParticleAnalysis.h"

#include <histogram/Histogram1D.h>
#include <histogram/Histogram2D.h>

using namespace Task;

CoincidenceHistograms::Detector_Histograms_t::Detector_Histograms_t(Histograms &hm, const std::string &name, const size_t &num)
    : energy( hm.Create2D("energy_cal_"+name, "Energy spectra "+name+" in events (cal)", 16384, 0, 16384, "Energy [keV]", num, 0, num, name+" ID", "coincidence/"+name) )
    , time( hm.Create2D("time_"+name, "Time spectra "+name, 30000, -1500, 1500, "Time [ns]", num, 0, num, name+" ID", "coincidence/"+name) )
    , time_CFDfail( hm.Create2D("time_"+name+"_CFDfail", "Time spectra"+name+" CFD fail", 30000, -1500, 1500, "Time [ns]", num, 0, num, name+" ID", "coincidence/"+name) )
    , mult( hm.Create1D("mult_"+name, "Multiplicity "+name, 128, 0, 128, "Multiplicity", "coincidence/"+name) )
{}

void CoincidenceHistograms::Detector_Histograms_t::Fill(const subvector<Entry_t> &subvec,
                                                        const Entry_t *start)
{
    mult->Fill(subvec.size());
    for ( auto &entry : subvec ){
        energy->Fill(entry.energy, entry.detectorID);
        if ( start && !( (entry.type == start->type)&&(entry.detectorID == start->detectorID)&&(entry.timestamp==start->timestamp)) ){
            if ( entry.cfdfail ) {
                time_CFDfail->Fill(TimeDiff(entry, *start), entry.detectorID + 0.5);
            } else {
                time->Fill(TimeDiff(entry, *start), entry.detectorID + 0.5);
            }
        }
    }
}

CoincidenceHistograms::CoincidenceHistograms(Histograms &h, const OCL::UserConfiguration &c)
    : labr( h, "labr", c.GetNumDetectors(DetectorType::labr) )
    , si_de( h, "si_de", c.GetNumDetectors(DetectorType::deDet) )
    , si_e( h, "si_e", c.GetNumDetectors(DetectorType::eDet) )
    , oscar_F( h, "oscarF", c.GetNumDetectors(DetectorType::oscarF) )
    , oscar_B( h, "oscarB", c.GetNumDetectors(DetectorType::oscarB) )
    , ppacs( h, "ppac", c.GetNumDetectors(DetectorType::ppac) )
    , configuration( c )
{ }

bool CoincidenceHistograms::Process(const Triggered_event &event)
{
    const auto *trigger = event.GetTrigger();
    if ( trigger && trigger->cfdfail )
        return false;

    labr.Fill(event.GetDetector(DetectorType::labr), trigger);
    si_de.Fill(event.GetDetector(DetectorType::deDet), trigger);
    si_e.Fill(event.GetDetector(DetectorType::eDet), trigger);
    ppacs.Fill(event.GetDetector(DetectorType::ppac), trigger);
    oscar_F.Fill(event.GetDetector(DetectorType::oscarF), trigger);
    oscar_B.Fill(event.GetDetector(DetectorType::oscarB), trigger);

    return true;
}

Coincidence::Coincidence(TEventQueue_t &input, const OCL::UserConfiguration &config, ParticleHistograms *_chained)
    : input_queue( input )
    , hm( histograms, config )
    , chained( _chained )
{
}

void Coincidence::Run()
{
    QueueWorker worker(output_queue);
    std::pair<std::vector<Entry_t>, int> entries;
    while ( input_queue.wait_and_pop(entries) ){
        ++entries_processed;
        if ( entries.first.empty() )
            continue;
        Triggered_event event = BuildEvent(entries.first, entries.second);
        if ( !hm.Process(event) )
            continue;
        if ( chained && !chained->Process(event) )
            continue;
        if ( has_output )
            output_queue.push(std::move(event));
    }
    is_done = true;
}
