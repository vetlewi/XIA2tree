#include "ParticleAnalysis.h"
#include "ParticleRange.h"

using namespace Task;

namespace {
    constexpr size_t NRINGS = NUM_SI_DE_TEL;
}

ParticleHistograms::ParticleHistograms(Histograms &h, const OCL::UserConfiguration &c)
    : configuration( c )
    , ede_time( h.Create2D("ede_time", "E time spectrum", 2500, 0, 25000, "E energy [keV]", 1000, -500, 500, "Time [ns]") )
    , thickness( h.Create2D("thickness", "dE thickness", 1000, 0, 1000, "dE thickness [keV]", 8, 0, 8, "Ring #") )
    , particle_energy( h.Create2D("particle_energy", "Total particle energy", 16384, 0, 16384, "Etot(Ede+Ee) [keV]", 8, 0, 8, "Ring #") )
    , labr_energy_gated( h.Create2D("labr_energy_gated", "Uncalibrated LaBr3 - particle gated", 65536, 0, 65536, "Energy [ch]",
                                    NUM_LABR_DETECTORS, 0, NUM_LABR_DETECTORS, "Detector ID") )
    , labr_energy_cal_gated( h.Create2D("labr_energy_cal_gated", "Calibrated LaBr3 - particle gated", 32768, 0, 32768, "Energy [keV]",
                                        NUM_LABR_DETECTORS, 0, NUM_LABR_DETECTORS, "Detector ID") )
    , alfna_prompt( h.Create2D("alfna_prompt", "Particle - gamma coincidence", 1500, 0, 15000, "E gamma [keV]", 1700, -2000, 15000, "Excitation [keV]") )
    , alfna_background( h.Create2D("alfna_background", "Particle - gamma coincidence", 1500, 0, 15000, "E gamma [keV]", 1700, -2000, 15000, "Excitation [keV]") )
    , ts_ex_above_Sn( h.Create2D("ts_ex_above_Sn", "Time spectra (LaBr) above Sn", 30000, -1500, 1500, "Time [ns]",
                                 NUM_LABR_DETECTORS, 0, NUM_LABR_DETECTORS, "Detector ID") )
    , mult_ex( h.Create2D("mult_ex", "Multiplicity as function of Ex (± 10 ns)", 15000, 0, 15000, "Excitation energy [keV]", 20, 0, 20, "Multiplicity") )
    , alfna_prompt_per_labr( h.Create3D("alfna_prompt_per_labr", "Particle - gamma coincidence", 1500, 0, 15000, "E gamma [keV]",
                                        1700, -2000, 15000, "Excitation [keV]", NUM_LABR_DETECTORS, 0, NUM_LABR_DETECTORS, "Detector ID") )
    , alfna_background_per_labr( h.Create3D("alfna_background_per_labr", "Particle - gamma coincidence", 1500, 0, 15000, "E gamma [keV]",
                                            1700, -2000, 15000, "Excitation [keV]", NUM_LABR_DETECTORS, 0, NUM_LABR_DETECTORS, "Detector ID") )
{
    for ( size_t i = 0 ; i < NUM_SI_E_DET ; ++i )
        telescopes.emplace_back(h, i);
    for ( size_t i = 0 ; i < NRINGS ; ++i ){
        const auto n = std::to_string(i);
        ede_spectra.push_back(h.Create2D("ede_spectra_f"+n, "Particle identification, ring "+n, 2500, 0, 25000, "E energy [keV]",
                                         1500, 0, 15000, "#Delta E energy [keV]"));
        prompt_per_ring.push_back(h.Create3D("alfna_prompt_per_labr_f"+n, "Particle - gamma coincidence", 1500, 0, 15000, "E gamma [keV]",
                                             1700, 0, 17000, "Excitation [keV]", NUM_LABR_DETECTORS, 0, NUM_LABR_DETECTORS, "Detector ID"));
        background_per_ring.push_back(h.Create3D("alfna_background_per_labr_f"+n, "Particle - gamma coincidence", 1500, 0, 15000, "E gamma [keV]",
                                                 1700, 0, 17000, "Excitation [keV]", NUM_LABR_DETECTORS, 0, NUM_LABR_DETECTORS, "Detector ID"));
    }
}

bool ParticleHistograms::Process(const Triggered_event &event)
{
    const auto *trigger = event.GetTrigger();
    if ( !trigger || trigger->type != DetectorType::deDet )
        return false;

    const auto trapID = trigger->detectorID / 8;
    const auto ringID = trigger->detectorID % 8;
    auto [de_evts, e_evts] = event.GetTrap(trapID);
    if ( trapID < NUM_SI_E_DET )
        telescopes[trapID].Fill(de_evts, e_evts);
    if ( de_evts.size() != 1 || e_evts.size() != 1 )
        return false;

    const auto &e = e_evts[0];
    const double etot = e.energy + trigger->energy;
    const double thick = configuration.GetRange().GetRange(etot) - configuration.GetRange().GetRange(e.energy);
    thickness->Fill(thick, ringID);
    const auto &par = configuration.GetAnalysisParameters();
    if ( !par.ParticleGatePass(thick) )
        return false;

    ede_time->Fill(e.energy, TimeDiff(e, *trigger));
    ede_spectra[ringID]->Fill(e.energy, trigger->energy);
    particle_energy->Fill(etot, ringID);
    const auto Ex = par.CalculateExcitation(ringID, etot/1e3)*1e3;
    bool has_gamma = false; // in the prompt or the background gate
    for ( const auto &g : event.GetDetector(DetectorType::labr) ){
        const double time = TimeDiff(g, *trigger);
        if ( Ex > 7000 )
            ts_ex_above_Sn->Fill(time, g.detectorID);
        if ( par.IsPrompt(time) ){
            has_gamma = true;
            alfna_prompt->Fill(g.energy, Ex);
            alfna_prompt_per_labr->Fill(g.energy, Ex, g.detectorID);
            prompt_per_ring[ringID]->Fill(g.energy, etot, g.detectorID);
            labr_energy_gated->Fill(g.adcvalue, g.detectorID);
            labr_energy_cal_gated->Fill(g.energy, g.detectorID);
        } else if ( par.IsBackground(time) ){
            has_gamma = true;
            alfna_background->Fill(g.energy, Ex);
            alfna_background_per_labr->Fill(g.energy, Ex, g.detectorID);
            background_per_ring[ringID]->Fill(g.energy, etot, g.detectorID);
        }
    }
    mult_ex->Fill(Ex, 0); // as today: the multiplicity is never counted
    return has_gamma;
}

ParticleAnalysis::ParticleAnalysis(TriggeredQueue_t &input, const OCL::UserConfiguration &config)
    : input_queue( input )
    , hm( histograms, config )
{
}

void ParticleAnalysis::Run()
{
    QueueWorker worker(output_queue);
    Triggered_event event;
    while ( input_queue.wait_and_pop(event) ){
        ++entries_processed;
        if ( hm.Process(event) && has_output )
            output_queue.push(std::move(event));
    }
    is_done = true;
}
