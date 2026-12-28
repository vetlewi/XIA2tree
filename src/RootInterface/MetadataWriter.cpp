//
// Created by Vetle Wegner Ingeberg on 20/04/2026.
//

#include <norooto/File.h>
#include <norooto/Parameter.h>
#include <norooto/Tree.h>

#include <cstdint>
#include <string>
#include <type_traits>

#include <hwinfo/hwinfo.h>
#include <hwinfo/utils/unit.h>

#include "MetadataWriter.h"
#include "version.h"

// Errors writing to the file are thrown by NoROOTo; false means there was nothing to write.

bool ProcessedDataMetadata::exportData(norooto::Directory &dir) const {
    // Total number of events read from file
    if ( processedData.empty() )
        return false;
    dir.Write(norooto::TParameter<std::int64_t>("RawEntries", static_cast<int64_t>(processedData.at("Reader"))));
    dir.Write(norooto::TParameter<std::int64_t>("DroppedEvents", static_cast<int64_t>(processedData.at("Buffer")) - static_cast<int64_t>(processedData.at("Calibrator"))));
    dir.Write(norooto::TParameter<std::int64_t>("EventsFound", static_cast<int64_t>(processedData.at("Trigger"))));
    dir.Write(norooto::TParameter<std::int64_t>("TriggeredEvents", static_cast<int64_t>(processedData.at("Sorter"))));
    return true;
}

bool InputMetadata::exportData(norooto::Directory &dir) const {
    if ( format.empty() )
        return false;
    dir.Write(norooto::TNamed("InputFormat", format));
    for ( const auto &[name, count] : counters )
        dir.Write(norooto::TParameter<std::int64_t>(name, count));
    return true;
}

bool DroppedEntriesMetadata::exportData(norooto::Directory &dir) const {
    std::int64_t total = 0;
    for ( const auto &channel : channels )
        total += channel.dropped;
    dir.Write(norooto::TParameter<std::int64_t>("LateEntriesDropped", total));

    // One row per channel that had entries dropped (written even when empty, for scripts).
    int32_t crate, module, channel, detectorID;
    std::string detectorType; // stored as a C string (detectorType/C)
    int64_t dropped;
    auto &tree = dir.MakeTree("LateEntriesDroppedPerChannel", "Entries dropped by the Buffer for arriving too late to be time-ordered");
    tree.Branch("crate", &crate, "crate/I");
    tree.Branch("module", &module, "module/I");
    tree.Branch("channel", &channel, "channel/I");
    tree.Branch("detectorType", &detectorType);
    tree.Branch("detectorID", &detectorID, "detectorID/I");
    tree.Branch("dropped", &dropped, "dropped/L");
    for ( const auto &c : channels ){
        crate = c.crate;
        module = c.module;
        channel = c.channel;
        detectorType = c.detectorType;
        detectorID = c.detectorID;
        dropped = c.dropped;
        tree.Fill();
    }
    tree.Write(); // now, while the branch variables exist
    return true;
}

bool MetadataWriter::WriteString(const std::string &key, const std::string &value) {
    metaDir.Write(norooto::TNamed(key, value));
    return true;
}

template<typename T>
bool MetadataWriter::WriteNumeric(const std::string &key, const T &value) {
    // ROOT only has dictionaries for signed TParameter types (no unsigned 64-bit),
    // so store every integer as Long64_t to get the same type on all platforms.
    if constexpr ( std::is_integral_v<T> && !std::is_same_v<T, bool> ) {
        metaDir.Write(norooto::TParameter<std::int64_t>(key, static_cast<std::int64_t>(value)));
    } else {
        metaDir.Write(norooto::TParameter<T>(key, value));
    }
    return true;
}

MetadataWriter::MetadataWriter(norooto::Directory &parent, const char* folder_name)
    : metaDir( parent.Mkdir(folder_name) )
{
}

bool MetadataWriter::WriteSystemInfo() {
    auto cpus = hwinfo::getAllCPUs();
    WriteString("CPU.vendor", cpus[0].vendor());
    WriteString("CPU.model", cpus[0].modelName());
    WriteNumeric("CPU.physicalCores", cpus[0].numPhysicalCores());
    WriteNumeric("CPU.logicalCores", cpus[0].numLogicalCores());
    // hwinfo reports frequency per core in Hz; keep writing MHz as before.
    const auto &cores = cpus[0].cores();
    const std::uint64_t frequency_MHz = cores.empty() ? 0 : cores.front().regular_frequency_hz / 1000000;
    WriteNumeric("CPU.frequency", frequency_MHz);

    hwinfo::Memory memory;
    WriteNumeric("Memory.totalSize", memory.size());

    hwinfo::OS os;
    WriteString("OS.name", os.name());
    WriteString("OS.kernel", os.kernel());
    WriteString("OS.version", os.version());
    WriteString("OS.endian", (os.isBigEndian() ? "BigEndian" : "LittleEndian") );

    WriteString("Version", PROJECT_VERSION);
    WriteString("BuildDate", __DATE__);
    WriteString("BuildTime", __TIME__);
    WriteString("BuildType", BUILD_TYPE);
    WriteString("Architecture", ARCHITECTURE);
    WriteString("Compiler", COMPILER);
    WriteString("Compiler version", COMPILER_VERSION);
    WriteString("C++ version", CPLUSPLUS_VERSION);

    return true;
}

bool MetadataWriter::Write() {
    if ( written )
        return true;
    written = true;
    input.exportData(metaDir);
    if (!processedData.exportData(metaDir)) return false;
    return droppedEntries.exportData(metaDir);
}