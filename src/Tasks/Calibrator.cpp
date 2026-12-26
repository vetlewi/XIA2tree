//
// Created by Vetle Wegner Ingeberg on 06/04/2022.
//

#include "Calibrator.h"


#include <ConfigManager.h>

using namespace Task;

template<typename Raw>
BasicCalibrator<Raw>::BasicCalibrator(OCL::ConfigManager &cal, BatchedQueue<Raw> &input)
    : calibration( cal )
    , output_queue( )
    , input_queue( input )
{
}

template<typename Raw>
void BasicCalibrator<Raw>::Run()
{
    QueueWorker worker(output_queue);
    Raw raw;
    while ( input_queue.wait_and_pop(raw, [this]{ output_queue.flush(); }) ) {
        ++entries_processed;

        if ( !calibration.keep(raw) ){
            continue;
        }

        Entry_t entry = calibration(raw);
        output_queue.push(entry);
    }
    output_queue.mark_as_finish();
    is_done = true;
}

template class Task::BasicCalibrator<const XIA_base_t *>;
template class Task::BasicCalibrator<TDR::Hit_t>;
