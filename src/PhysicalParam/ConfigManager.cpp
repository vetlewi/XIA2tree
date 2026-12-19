//
// Created by Vetle Wegner Ingeberg on 19/04/2023.
//

#include "PhysicalParam/ConfigManager.h"

#include <iostream>

#include "PhysicalParam/ParticleRange.h"
#include "Tools/enumerate.h"

#include <magic_enum.hpp>
#include <yaml-cpp/yaml.h>

#include <algorithm>
#include <istream>

#define NUMBER_OF_MODULES_PER_CRATE 16      //! There are 4 bits for denoting module number (slot number)
#define NUMBER_OF_CHANNELS_PER_MODULE 16    //! There are 4 bits for denoting the channel number
#define NUMBER_OF_CRATES 2                  //! For now, we assume two crates. More could be supported...




template <>
struct magic_enum::customize::enum_range<XIA::ADCSamplingFreq> {
    static constexpr int min = 0;
    static constexpr int max = 1000;
    // (max - min) must be less than UINT16_MAX.
};

namespace YAML {
    template<>
    struct convert<DetectorType> {
        static Node encode(const DetectorType &dtype){
            Node node;
            node.push_back(std::string(magic_enum::enum_name(dtype)));
            return node;
        }
        static bool decode(const Node &node, DetectorType &type){
            if ( !node.IsScalar() )
                return false;
            auto type_opt = magic_enum::enum_cast<DetectorType>(node.Scalar());
            if ( type_opt.has_value() ) {
                type = type_opt.value();
                return true;
            }
            return false;
        }
    };

    template<>
    struct convert<XIA::ADCSamplingFreq> {
        static Node encode(const XIA::ADCSamplingFreq &dtype){
            Node node;
            node.push_back(std::string(magic_enum::enum_name(dtype)));
            return node;
        }
        static bool decode(const Node &node, XIA::ADCSamplingFreq &type){
            if ( !node.IsScalar() )
                return false;
            auto freq = node.as<int>();
            switch ( freq ) {
                case 0:
                    type = XIA::f000MHz;
                    break;
                case 100:
                    type = XIA::f100MHz;
                    break;
                case 250:
                    type = XIA::f250MHz;
                    break;
                case 500:
                    type = XIA::f500MHz;
                    break;
                default:
                    return false;
            }
            return true;
        }
    };

}

using namespace OCL;

void convert_array(const YAML::Node &node, double data[]) {
    if ( node.size() > 64 ) {
        throw std::out_of_range("Node size not supported.");
    }
    for ( size_t i = 0 ; i < node.size(); i++ ) {
        data[i] = node[i].as<double>();
    }
}

AnalysisParameters_t::AnalysisParameters_t(const YAML::Node &userConfig){
    // Try to find the Excitation curve setup

    try {
        convert_array(userConfig["analysis"]["a0"], ex_a0);
        convert_array(userConfig["analysis"]["a1"], ex_a1);
        convert_array(userConfig["analysis"]["a2"], ex_a2);
    } catch (std::exception &e) { // The error is not so severe that we cannot live with it. Just ignore for now...
        //std::cerr << e.what() << std::endl;
        std::cerr << "Could not read excitation curves. Got error '" << e.what() << "'" << std::endl;
        const double a0[] = {15.482874, 15.482970, 15.482859, 15.482356, 15.481656, 15.480574, 15.479027, 15.477125};
        const double a1[] = {-1.033612, -1.032484, -1.031292, -1.030005, -1.028671, -1.027260, -1.025767, -1.024225};
        const double a2[] = {0.000123, 0.000097, 0.000070, 0.000040, 0.000008, -0.000025, -0.000061, -0.000097};
        for ( int i = 0 ; i < 8 ; ++i) {
            ex_a0[i] = a0[i];
            ex_a1[i] = a1[i];
            ex_a2[i] = a2[i];
        }
    }

    try {
        prompt = {userConfig["analysis"]["prompt"]["lhs"].as<double>(),userConfig["analysis"]["prompt"]["rhs"].as<double>()};
        background = {userConfig["analysis"]["background"]["lhs"].as<double>(),userConfig["analysis"]["background"]["rhs"].as<double>()};
    } catch (std::exception &e) {
        std::cerr << "Could not read time gates. Got error '" << e.what() << "'" << std::endl;
        prompt = {-5., 5.};
        background = {58.5-5, 58.5+5};
    }

    try {
        particle_gate = {userConfig["analysis"]["particle_gate"]["lhs"].as<double>(),userConfig["analysis"]["particle_gate"]["rhs"].as<double>()};
    } catch (std::exception &e) {
        std::cerr << "Could not read particle gate. Got error '" << e.what() << "'" << std::endl;
        particle_gate = {110, 160};
    }
    return;
}


UserConfiguration UserConfiguration::FromFile(const char *file, const DetectorType& trig, const CLI::sort_type& stype, const ParticleRange &r)
{
    return UserConfiguration(YAML::LoadFile(file), trig, stype, r);
}

UserConfiguration UserConfiguration::FromFile(std::istream &s, const DetectorType& trig, const CLI::sort_type& stype, const ParticleRange &r)
{
    return UserConfiguration(YAML::Load(s), trig, stype, r);
}

UserConfiguration::UserConfiguration(const YAML::Node &_userConfig, const DetectorType& trig, const CLI::sort_type& stype, const ParticleRange &_range)
    : userConfig( _userConfig )
    , range( _range )
    , analysisParameters( _userConfig )
    , trigger( trig )
    , sortType( stype )
{
}

const size_t UserConfiguration::GetNumDetectors(const DetectorType &type) const {
    try {
        return userConfig["setup"]["detectors"][std::string(magic_enum::enum_name(type))].as<size_t>();
    } catch (const std::exception &e) {
        std::cerr << e.what() << std::endl;
        return 0;
    }
}

ConfigManager ConfigManager::FromFile(const char *file)
{
    return ConfigManager(YAML::LoadFile(file));
}

ConfigManager ConfigManager::FromFile(std::istream &s)
{
    return ConfigManager(YAML::Load(s));
}

double ConfigManager::GetTimeShiftSpread() const
{
    bool any_kept = false;
    double lowest = 0, highest = 0;
    for ( const auto &det : dinfo ){
        if ( !IsKeptType(det.type) )
            continue;
        // time_shift is split into whole ns (timestamp_shift) and the fraction (cfd_shift)
        const double shift = double(det.timestamp_shift) + det.cfd_shift;
        lowest = any_kept ? std::min(lowest, shift) : shift;
        highest = any_kept ? std::max(highest, shift) : shift;
        any_kept = true;
    }
    return highest - lowest;
}


ConfigManager::ConfigManager(const YAML::Node &setup)
    : dinfo( NUMBER_OF_CRATES * NUMBER_OF_MODULES_PER_CRATE * NUMBER_OF_CHANNELS_PER_MODULE )
{
    for ( auto [num, det] : enumerate(dinfo) ){
        det = {num, XIA::f000MHz, unused, 0};
    }
    for ( auto &crate : setup["setup"]["crates"] ){
        for ( auto &slot : crate["slots"] ){
            auto freq = slot["speed"].as<XIA::ADCSamplingFreq>();
            for ( auto &channel : slot["detectors"] ){
                size_t address = crate["crate"].as<size_t>() * NUMBER_OF_MODULES_PER_CRATE * NUMBER_OF_CHANNELS_PER_MODULE;
                address += slot["slot"].as<size_t>() * NUMBER_OF_CHANNELS_PER_MODULE;
                address += channel["channel"].as<size_t>();
                auto type = channel["type"].as<DetectorType>();
                auto num = channel["detectorID"].as<size_t>();

                auto quad = setup["calibration"][std::string(magic_enum::enum_name(type))]["quad"][num].as<double>();
                auto gain = setup["calibration"][std::string(magic_enum::enum_name(type))]["gain"][num].as<double>();
                auto shift = setup["calibration"][std::string(magic_enum::enum_name(type))]["shift"][num].as<double>();
                auto time_shift = setup["calibration"][std::string(magic_enum::enum_name(type))]["time_shift"][num].as<double>();

                dinfo[address] = {address,
                                  freq,
                                  type,
                                  num,
                                  quad,
                                  gain,
                                  shift,
                                  time_shift - int(time_shift),
                                  int(time_shift)};
            }
        }
    }
}