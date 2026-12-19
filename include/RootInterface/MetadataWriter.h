//
// Created by Vetle Wegner Ingeberg on 20/04/2026.
//

#ifndef XIA2TREE_METADATAWRITER_H
#define XIA2TREE_METADATAWRITER_H

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include <TFile.h>
#include <TDirectory.h>

struct ProcessedDataMetadata {
    std::map<std::string, size_t> processedData;
    bool exportData() const;
};

//! Entries the Buffer dropped because they arrived too late to be put in time order.
struct DroppedEntriesMetadata {
    struct Channel_t {
        int crate;
        int module;
        int channel;
        std::string detectorType;
        int detectorID;
        int64_t dropped;
    };
    std::vector<Channel_t> channels;
    //! Writes the total (LateEntriesDropped) and a per-channel tree (LateEntriesDroppedPerChannel).
    bool exportData() const;
};

class MetadataWriter {
private:
    TFile file;
    TDirectory *metaDir;

    ProcessedDataMetadata processedData;
    DroppedEntriesMetadata droppedEntries;

    bool WriteString(const std::string& key, const std::string& value);

    template <typename T>
    bool WriteNumeric(const std::string& key, const T& value);

    bool WriteSystemInfo();

public:
    MetadataWriter(const char* fname, const char* folder_name="Metadata", const char* options="UPDATE");
    ~MetadataWriter();

    void AddProcessedMetadata(const std::map<std::string, size_t>& map){ processedData = {map};}
    void AddDroppedEntries(const std::vector<DroppedEntriesMetadata::Channel_t>& channels){ droppedEntries = {channels}; }
    bool Write();

};

#endif //XIA2TREE_METADATAWRITER_H
