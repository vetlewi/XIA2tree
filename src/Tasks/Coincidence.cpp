#include "Coincidence.h"
#include "ParticleRange.h"

using namespace Task;

namespace {
    constexpr size_t NRINGS = NUM_SI_DE_TEL;
    double TimeDiff(const Entry_t &a, const Entry_t &b)
    { return double(a.timestamp - b.timestamp) + (a.cfdcorr - b.cfdcorr); }
}

CoincidenceHistograms::CoincidenceHistograms(Histograms &h, const OCL::UserConfiguration &c, const char *custom_sort)
    : labr( h, "labr", c.GetNumDetectors(DetectorType::labr) )
    , si_de( h, "si_de", c.GetNumDetectors(DetectorType::deDet) )
    , si_e( h, "si_e", c.GetNumDetectors(DetectorType::eDet) )
    , oscar_F( h, "oscarF", c.GetNumDetectors(DetectorType::oscarF) )
    , oscar_B( h, "oscarB", c.GetNumDetectors(DetectorType::oscarB) )
    , ppacs( h, "ppac", c.GetNumDetectors(DetectorType::ppac) )
    , oscarF_oscarB_coincidence( h.Create2D("oscarF_oscarB_coincidence", "Coincidences between strips/pads",
                                            32, 0, 32, "OSCAR_F ID", 32, 0, 32, "OSCAR_B ID") )
    , time_f05b15( h.Create1D("time_f05b15", "Time oscarF 5 oscarB 15", 6000, -3000, 3000, "Time [ns]") )
    , time_fb( h.Create3D("time_fb", "Time vs front/back", 32, 0, 32, "Front ID", 32, 0, 32, "Back ID",
                          6000, -3000, 3000, "Time [ns]") )
    , configuration( c )
    , userSort( h, configuration, custom_sort )
{
    const char *names[] = {"oscarEDE_f05b11", "oscarEDE_f21b27", "oscarEDE_f25b26", "oscarEDE_f22b23"};
    for ( int i = 0 ; i < 4 ; ++i )
        oscar_ede[i] = h.Create2D(names[i], "OSCAR front vs back", 4096, 0, 65536, "OSCAR back [ch]",
                                  4096, 0, 65536, "OSCAR front [ch]");
}

bool CoincidenceHistograms::Process(const Triggered_event &event)
{
    userSort.FillEvent(event);
    const auto *trigger = event.GetTrigger();
    if ( trigger && trigger->cfdfail )
        return false;

    labr.Fill(event.GetDetector(DetectorType::labr), trigger);
    si_de.Fill(event.GetDetector(DetectorType::deDet), trigger);
    si_e.Fill(event.GetDetector(DetectorType::eDet), trigger);
    ppacs.Fill(event.GetDetector(DetectorType::ppac), trigger);
    oscar_F.Fill(event.GetDetector(DetectorType::oscarF), trigger);
    oscar_B.Fill(event.GetDetector(DetectorType::oscarB), trigger);
    if ( !trigger )
        return false;

    for ( auto &front : event.GetDetector(DetectorType::oscarF) )
        for ( auto &back : event.GetDetector(DetectorType::oscarB) )
            time_fb->Fill(front.detectorID, back.detectorID, TimeDiff(front, back));
    return true;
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

void ParticleHistograms::Process(const Triggered_event &event)
{
    const auto *trigger = event.GetTrigger();
    if ( !trigger || trigger->type != DetectorType::deDet )
        return;

    const auto trapID = trigger->detectorID / 8;
    const auto ringID = trigger->detectorID % 8;
    auto [de_evts, e_evts] = event.GetTrap(trapID);
    if ( trapID < NUM_SI_E_DET )
        telescopes[trapID].Fill(de_evts, e_evts);
    if ( de_evts.size() != 1 || e_evts.size() != 1 )
        return;

    const auto &e = e_evts[0];
    const double etot = e.energy + trigger->energy;
    const double thick = configuration.GetRange().GetRange(etot) - configuration.GetRange().GetRange(e.energy);
    thickness->Fill(thick, ringID);
    const auto &par = configuration.GetAnalysisParameters();
    if ( !par.ParticleGatePass(thick) )
        return;

    ede_time->Fill(e.energy, TimeDiff(e, *trigger));
    ede_spectra[ringID]->Fill(e.energy, trigger->energy);
    particle_energy->Fill(etot, ringID);
    const auto Ex = par.CalculateExcitation(ringID, etot/1e3)*1e3;
    for ( const auto &g : event.GetDetector(DetectorType::labr) ){
        const double time = TimeDiff(g, *trigger);
        if ( Ex > 7000 )
            ts_ex_above_Sn->Fill(time, g.detectorID);
        if ( par.IsPrompt(time) ){
            alfna_prompt->Fill(g.energy, Ex);
            alfna_prompt_per_labr->Fill(g.energy, Ex, g.detectorID);
            prompt_per_ring[ringID]->Fill(g.energy, etot, g.detectorID);
            labr_energy_gated->Fill(g.adcvalue, g.detectorID);
            labr_energy_cal_gated->Fill(g.energy, g.detectorID);
        } else if ( par.IsBackground(time) ){
            alfna_background->Fill(g.energy, Ex);
            alfna_background_per_labr->Fill(g.energy, Ex, g.detectorID);
            background_per_ring[ringID]->Fill(g.energy, etot, g.detectorID);
        }
    }
    mult_ex->Fill(Ex, 0); // as today: the multiplicity is never counted
}
