//
// Created by Vetle Wegner Ingeberg on 19/04/2023.
//

#ifndef CONFIGMANAGER_H
#define CONFIGMANAGER_H

#include <cstdlib>
#include <array>
#include <iosfwd>
#include <utility>
#include <vector>
#include <PhysicalParam/DetectorTypes.h>
#include <PhysicalParam/XIA_CFD.h>
#include <Format/xiaformat.h>
#include <Format/tdrformat.h>
#include <Format/entry.h>

#include <yaml-cpp/yaml.h>

#include "CommandLineInterface.h"

class ParticleRange;

namespace YAML {
    class Node;
}

namespace OCL {

    class AnalysisParameters_t {
    private:
        double ex_a0[64];
        double ex_a1[64];
        double ex_a2[64];

        struct gate_t { double lhs; double rhs; };
        gate_t prompt;
        gate_t background;
        gate_t particle_gate;

    public:
        AnalysisParameters_t(const YAML::Node &userConfig);

        [[nodiscard]] bool IsPrompt(const double &ts) const { return ( (ts > prompt.lhs) && (ts < prompt.rhs) ); }
        [[nodiscard]] bool IsBackground(const double &ts) const { return ( (ts > background.lhs) && (ts < background.rhs) ); }
        [[nodiscard]] bool ParticleGatePass(const double& thick) const { return ( (thick > particle_gate.lhs) && ( thick < particle_gate.rhs) ); }
        [[nodiscard]] double CalculateExcitation(const size_t& ringID, const double& p_energy) const {
            return ex_a0[ringID] + ex_a1[ringID] * p_energy + ex_a2[ringID] * p_energy * p_energy;
        }

    };

    class ConfigManager {
    private:

        struct DetectorInfo_t {
            size_t address;
            enum XIA::ADCSamplingFreq sfreq;
            enum DetectorType type;
            size_t detectorID;

            double quad, gain, shift;
            double cfd_shift;
            long long timestamp_shift;

            [[nodiscard]] inline double CalibrateEnergy(const unsigned short &channel) const
            {
                double ch = channel + (drand48() - 0.5);
                return quad*ch*ch + gain*ch + shift;
            }

            [[nodiscard]] inline XIA::XIA_CFD_t CalibrateCFD(const unsigned short &channel) const
            {
                return XIA::XIA_CFD_Decode(sfreq, uint16_t(channel));
            }
        };

        std::vector<DetectorInfo_t> dinfo;

    public:
        explicit ConfigManager(const YAML::Node &setup);
        static ConfigManager FromFile(const char *file);
        static ConfigManager FromFile(std::istream &);

        inline bool keep(const XIA_base_t *xia){
            return IsKeptType(dinfo.at(xia->index()).type);
        }

        //! The TDR address has room for more crates than the setup; those are not in use.
        inline bool keep(const TDR::Hit_t &hit) const {
            return hit.index() < dinfo.size() && IsKeptType(dinfo[hit.index()].type);
        }

        //! Spread of the time calibration (time_shift) over all kept channels, in ns:
        //! the largest shift minus the smallest. Calibration can move an entry this far
        //! relative to the raw, time-ordered stream.
        [[nodiscard]] double GetTimeShiftSpread() const;

    private:
        static bool IsKeptType(const DetectorType &type){
            switch ( type ) {
                case labr:
                case deDet:
                case eDet:
                case ppac:
                case rfchan:
                case qint:
                case oscarF:
                case oscarB:
                case any:
                    return true;
                default:
                    return false;
            }
        }

    public:
        inline Entry_t operator()(const XIA_base_t *raw) const
        {
            return Calibrate(raw->index(), raw->timestamp(), raw->eventEnergy, raw->cfd_result, raw->finishCode,
                             getQDC(raw), getTrace(raw));
        }

        //! TDR files have no QDC sums, and their traces are not read.
        inline Entry_t operator()(const TDR::Hit_t &raw) const
        {
            return Calibrate(raw.index(), raw.timestamp, raw.energy, raw.cfd, raw.fail, {}, {});
        }

    private:
        //! Calibrate the raw values of a hit; the same for every file format.
        inline Entry_t Calibrate(unsigned short address, int64_t ticks, unsigned short channel, unsigned short cfd,
                                 bool finishflag, const std::array<uint32_t, 8> &qdc, std::vector<uint16_t> trace) const
        {
            auto *detector = &dinfo.at(address);

            int64_t timestamp = ticks * (( detector->sfreq == XIA::f250MHz ) ? 8 : 10);

            double energy = detector->CalibrateEnergy(channel);
            auto [cfdcorr, cfdres] = detector->CalibrateCFD(cfd);

            timestamp += detector->timestamp_shift;
            cfdcorr += detector->cfd_shift;

            return {
                    detector->type,
                    static_cast<unsigned short>(detector->detectorID),
                    channel,
                    cfd,
                    address,
                    timestamp,
                    finishflag,
                    energy,
                    cfdcorr,
                    cfdres,
                    qdc,
                    std::move(trace)
            };
        }

    };

    class UserConfiguration {
    private:
        const YAML::Node userConfig;
        const ParticleRange &range;
        const AnalysisParameters_t analysisParameters;
        const DetectorType trigger;
        const CLI::sort_type sortType;

    public:
        UserConfiguration(const YAML::Node &userConfig, const DetectorType& trigger, const CLI::sort_type& sortType, const ParticleRange &range);
        static UserConfiguration FromFile(const char *file, const DetectorType& trigger, const CLI::sort_type& sortType, const ParticleRange &range);
        static UserConfiguration FromFile(std::istream &, const DetectorType& trigger, const CLI::sort_type& sortType, const ParticleRange &);

        [[nodiscard]] inline const YAML::Node &GetConfig() const { return userConfig; }
        [[nodiscard]] inline const ParticleRange &GetRange() const { return range; }
        [[nodiscard]] inline const AnalysisParameters_t &GetAnalysisParameters() const { return analysisParameters; }
        [[nodiscard]] const DetectorType &GetTrigger() const { return trigger; }
        [[nodiscard]] const CLI::sort_type &GetSortType() const { return sortType; }
        [[nodiscard]] const size_t GetNumDetectors(const DetectorType& type) const;
    };


}

#endif // CONFIGMANAGER_H
