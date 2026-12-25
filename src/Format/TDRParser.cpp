#include "Format/TDRParser.h"

#include <algorithm>
#include <utility>

using namespace TDR;

namespace {
    // The CFD item follows its energy item closely, with at most a few items from other channels
    // in between (11 at most in the 131 M hits of a test file).
    constexpr uint64_t MAX_PAIR_DISTANCE = 64;
}

Parser::Parser(Sink_t _sink)
    : sink( std::move(_sink) )
{
}

const char *Parser::FindBlock(const char *pos, const char *end)
{
    pos = std::search(pos, end, std::begin(MAGIC), std::end(MAGIC));
    return ( size_t(end - pos) < sizeof(Header_t) ) ? end : pos;
}

const char *Parser::ParseBlock(const char *pos, const char *end)
{
    Header_t header{};
    std::memcpy(&header, pos, sizeof(header));
    pos += sizeof(header);
    ++counters.blocks;

    if ( header.my_endian != 1 || header.data_endian != 1 ){
        ++counters.bad_blocks;
        return FindBlock(pos, end);
    }

    if ( !last_sequence || header.sequence != *last_sequence + 1 ){
        // The missing data may hold the CFD of what is waiting, so don't pair across the gap.
        ReleaseAll();
        // Another file that does not go on where the last one ended can be from another run.
        if ( new_file )
            last_time.fill(std::nullopt);
        else if ( header.sequence > *last_sequence )
            counters.missing_blocks += header.sequence - *last_sequence - 1;
    }
    last_sequence = header.sequence;
    new_file = false;

    const char *data_end = pos + std::min(size_t(header.data_length), size_t(end - pos));
    while ( size_t(data_end - pos) >= sizeof(Item_t) ){
        Item_t item{};
        std::memcpy(&item, pos, sizeof(item));
        pos += sizeof(item);
        switch ( item.ident() ) {
            case adc_data :
                AddData(item);
                break;
            case module_info :
                AddInfo(item);
                break;
            case sample_trace :
                ++counters.traces;
                pos += std::min(item.trace_length() * sizeof(uint16_t), size_t(data_end - pos));
                break;
            case unknown :
                ++counters.unknown;
                break;
        }
    }
    return FindBlock(data_end, end);
}

void Parser::AddInfo(const Item_t &item)
{
    switch ( item.info_code() ) {
        case pause :
        case resume :
        case sync100 :
        case extended_timestamp :
            last_time[item.info_module()] = int64_t(item.info_field()) * ROLLOVER + item.time_low();
            break;
        default : // Information that is not needed to find the hits
            break;
    }
}

void Parser::AddData(const Item_t &item)
{
    ++item_no;
    auto &last = last_time[item.module()];
    if ( !last ){
        ++counters.no_time;
        return;
    }

    // Of the timestamps with these low bits, take the one closest to the module's last time.
    int64_t time = ( *last & ~( ROLLOVER - 1 ) ) | item.time_low();
    if ( time - *last > ROLLOVER / 2 )
        time -= ROLLOVER;
    else if ( *last - time > ROLLOVER / 2 )
        time += ROLLOVER;
    last = time;

    const auto address = Address(item.module(), item.channel());
    if ( !item.is_cfd() ){
        pending.push_back({{address, item.data(), 0, item.fail(), time}, item_no, false});
    } else {
        auto energy = std::find_if(pending.begin(), pending.end(), [&](const Pending_t &p){
            return !p.complete && p.hit.address == address && p.hit.timestamp == time;
        });
        if ( energy == pending.end() ){
            ++counters.unpaired;
        } else {
            energy->hit.cfd = item.data();
            energy->complete = true;
        }
    }
    Release();
}

void Parser::ReleaseFront()
{
    if ( pending.front().complete ){
        ++counters.hits;
        sink(pending.front().hit);
    } else {
        ++counters.unpaired;
    }
    pending.pop_front();
}

void Parser::Release()
{
    while ( !pending.empty() && ( pending.front().complete || item_no - pending.front().item_no > MAX_PAIR_DISTANCE ) )
        ReleaseFront();
}

void Parser::ReleaseAll()
{
    while ( !pending.empty() )
        ReleaseFront();
}
