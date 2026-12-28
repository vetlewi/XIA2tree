//
// The TDR (Total Data Readout) data format, version 3.3.2, as written by MIDAS:
// https://npg.dl.ac.uk/documents/edoc504/edoc504.html
//
// Only the Channel Ident layout of XIA (and Lyrtech) modules is supported, not the layouts of
// the CAEN, FEBEX, AIDA or R3B modules.
//

#ifndef TDRFORMAT_H
#define TDRFORMAT_H

#include <cstddef>
#include <cstdint>
#include <cstring>

namespace TDR {

    //! Every block starts with this, and so does the file.
    inline constexpr char MAGIC[8] = {'E', 'B', 'Y', 'E', 'D', 'A', 'T', 'A'};

    //! Header of a block of data (24 bytes).
    struct Header_t {
        char id[8];             //!< MAGIC
        uint32_t sequence;      //!< Block number; skips numbers where blocks are missing
        uint16_t stream;        //!< Data acquisition stream
        uint16_t tape;          //!< Always 1
        uint16_t my_endian;     //!< Native 1 of the tape server
        uint16_t data_endian;   //!< Native 1 of the hardware that wrote the data
        uint32_t data_length;   //!< Bytes of data after this header; the rest of the block is padding
    };
    static_assert(sizeof(Header_t) == 24);

    //! What a data item is.
    enum Ident {
        unknown = 0,
        sample_trace = 1,
        module_info = 2,
        adc_data = 3
    };

    //! Information codes with bits 47:28 of the timestamp in the information field.
    enum InfoCode {
        pause = 2,
        resume = 3,
        sync100 = 4,
        extended_timestamp = 7
    };

    //! Rollover of the 28 bit timestamp that follows every item, in clock ticks.
    inline constexpr int64_t ROLLOVER = int64_t(1) << 28;

    inline constexpr size_t NUM_MODULES = 64;

    //! A data item: two 32 bit words, stored with the timestamp first.
    struct Item_t {
        uint32_t time_word;
        uint32_t data_word;

        [[nodiscard]] Ident ident() const { return Ident(data_word >> 30); }
        [[nodiscard]] uint32_t time_low() const { return time_word & 0x0FFFFFFF; }

        // ADC items. An XIA channel sends two per hit: first the energy, then the CFD.
        [[nodiscard]] uint16_t data() const { return data_word & 0xFFFF; }
        [[nodiscard]] unsigned channel() const { return ( data_word >> 16 ) & 0xF; }
        [[nodiscard]] bool is_cfd() const { return ( data_word >> 20 ) & 1; }
        [[nodiscard]] unsigned module() const { return ( data_word >> 21 ) & 0x3F; }
        [[nodiscard]] bool fail() const { return ( data_word >> 29 ) & 1; }

        // Trace items
        [[nodiscard]] size_t trace_length() const { return data_word & 0xFFFF; } //!< Number of 16 bit samples that follow

        // Information items
        [[nodiscard]] unsigned info_module() const { return ( data_word >> 24 ) & 0x3F; }
        [[nodiscard]] unsigned info_code() const { return ( data_word >> 20 ) & 0xF; }
        [[nodiscard]] uint32_t info_field() const { return data_word & 0xFFFFF; }
    };
    static_assert(sizeof(Item_t) == 8);

    //! Channel address as XIA_base_t::index(), (crate << 8) | (slot << 4) | channel. There are 8 slots per crate.
    inline uint16_t Address(unsigned module, unsigned channel)
    {
        return uint16_t(( ( module >> 3 ) << 8 ) | ( ( module & 7 ) << 4 ) | channel);
    }

    //! One hit of a channel: the energy and CFD items put together.
    struct Hit_t {
        uint16_t address;   //!< See Address()
        uint16_t energy;
        uint16_t cfd;
        bool fail;          //!< Same as the finishCode of an XIA event
        int64_t timestamp;  //!< Full 48 bit timestamp in clock ticks, as XIA_base_t::timestamp()

        [[nodiscard]] unsigned short index() const { return address; }
    };

    //! Does the data start like a TDR file?
    inline bool IsTDR(const char *data, size_t size)
    {
        return size >= sizeof(MAGIC) && std::memcmp(data, MAGIC, sizeof(MAGIC)) == 0;
    }

}

#endif // TDRFORMAT_H
