//
// Created by Vetle Wegner Ingeberg on 24/03/2026.
//

#include "Tools/Metadata.h"

#include <hwinfo/hwinfo.h>
#include <hwinfo/utils/unit.h>

#include <iostream>
using namespace hwinfo::unit;

void tst_hwinfo() {

    auto cpus = hwinfo::getAllCPUs();
    for (auto& cpu : cpus) {
        std::cout << "CPU ID: " << cpu.id() << std::endl;
        std::cout << "CPU vendor: " << cpu.vendor() << std::endl;
        std::cout << "CPU name: " << cpu.modelName() << std::endl;
        std::cout << "CPU number of phys. cores: " << cpu.numPhysicalCores() << std::endl;
        std::cout << "CPU number of log. cores: " << cpu.numLogicalCores() << std::endl;
        // hwinfo reports frequencies and caches per core; show the first core.
        if ( !cpu.cores().empty() ) {
            const auto &core = cpu.cores().front();
            std::cout << "max frequency:" << core.max_frequency_hz / 1000000 << std::endl;
            std::cout << "regular frequency:" << core.regular_frequency_hz / 1000000 << std::endl;
            std::cout << "cache size [KiB]:\t" << unit_prefix_to(core.cache.l1_data, IECPrefix::KIBI) << std::endl;
            std::cout << "\t\t" << unit_prefix_to(core.cache.l2, IECPrefix::KIBI) << std::endl;
            std::cout << "\t\t" << unit_prefix_to(core.cache.l3, IECPrefix::GIBI) << std::endl;
        }
        std::cout << "CPU flags: " << std::endl;
        for (const auto& flag : cpu.flags()){
            std::cout << "\t\t" << flag << std::endl;
        }
    }
}