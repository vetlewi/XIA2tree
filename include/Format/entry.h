//
// Created by Vetle Wegner Ingeberg on 06/04/2022.
//

#ifndef ENTRY_H
#define ENTRY_H

#include "PhysicalParam/DetectorTypes.h"

#include <cstdint>
#include <vector>
#include <array> 

struct Entry_t {

    DetectorType type;
    unsigned short detectorID; // I.e. detector number.

    unsigned short adcvalue;
    unsigned short cfdvalue;
    unsigned short address; // Raw channel address, (crate << 8) | (slot << 4) | channel, as XIA_base_t::index()
    long long timestamp;
    bool finishflag; // Pile-up flag

    // Derived values
    double energy;
    double cfdcorr;
    bool cfdfail;

    // QDC values
    std::array<uint32_t, 8> qdc{0};

    // Traces
    std::vector<uint16_t> trace{0};
};

//! Time from b to a in ns, including the CFD correction.
inline double TimeDiff(const Entry_t &a, const Entry_t &b)
{
    return double(a.timestamp - b.timestamp) + (a.cfdcorr - b.cfdcorr);
}

#endif // ENTRY_H
