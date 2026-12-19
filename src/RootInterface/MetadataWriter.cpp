//
// Created by Vetle Wegner Ingeberg on 20/04/2026.
//

#include <TFile.h>
#include <TNamed.h>
#include <TParameter.h>
#include <TTree.h>

#include <string>
#include <type_traits>

#include <hwinfo/hwinfo.h>
#include <hwinfo/utils/unit.h>

#include "MetadataWriter.h"
#include "version.h"

bool ProcessedDataMetadata::exportData() const {
    // Total number of events read from file
    if ( processedData.empty() )
        return false;
    //auto events_found = processedData[std::string("XIAReader")];
    TParameter events_found("RawEntries", static_cast<int64_t>(processedData.at("XIAReader")));
    if (events_found.Write() == 0) return false;

    TParameter entriesDropped("DroppedEvents", static_cast<int64_t>(processedData.at("Buffer")) - static_cast<int64_t>(processedData.at("Calibrator")));
    if (entriesDropped.Write() == 0) return false;

    TParameter eventsFound("EventsFound",  static_cast<int64_t>(processedData.at("Trigger")));
    if (eventsFound.Write() == 0) return false;

    TParameter triggeredEventsFound("TriggeredEvents", static_cast<int64_t>(processedData.at("Sorter")));
    if (triggeredEventsFound.Write() == 0) return false;

    return true;
}

bool DroppedEntriesMetadata::exportData() const {
    Long64_t total = 0;
    for ( const auto &channel : channels )
        total += channel.dropped;
    TParameter<Long64_t> totalDropped("LateEntriesDropped", total);
    if (totalDropped.Write() == 0) return false;

    // One row per channel that had entries dropped (written even when empty, for scripts).
    Int_t crate, module, channel, detectorID;
    std::string detectorType;
    Long64_t dropped;
    TTree tree("LateEntriesDroppedPerChannel", "Entries dropped by the Buffer for arriving too late to be time-ordered");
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
    return (tree.Write() > 0);
}

bool MetadataWriter::WriteString(const std::string &key, const std::string &value) {
    TNamed obj(key.c_str(), value.c_str());
    return (obj.Write() > 0);
}

template<typename T>
bool MetadataWriter::WriteNumeric(const std::string &key, const T &value) {
    // ROOT only has dictionaries for signed TParameter types (no unsigned 64-bit),
    // so store every integer as Long64_t to get the same type on all platforms.
    if constexpr ( std::is_integral_v<T> && !std::is_same_v<T, bool> ) {
        TParameter<Long64_t> param(key.c_str(), static_cast<Long64_t>(value));
        return (param.Write() > 0);
    } else {
        TParameter param(key.c_str(), value);
        return (param.Write() > 0);
    }
}

MetadataWriter::MetadataWriter(const char* fname, const char* folder_name, const char* options)
    : file(fname, options)
    , metaDir( file.GetDirectory(folder_name) )
{
    if ( !metaDir ) {
        metaDir = file.mkdir(folder_name);
    }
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

MetadataWriter::~MetadataWriter() {
    Write();
    file.Close();
}

bool MetadataWriter::Write() {
    metaDir->cd();
    if (!processedData.exportData()) return false;
    if (!droppedEntries.exportData()) return false;
    return (file.Write() > 0);
}