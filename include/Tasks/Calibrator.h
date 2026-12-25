//
// Created by Vetle Wegner Ingeberg on 06/04/2022.
//

#ifndef CALIBRATOR_H
#define CALIBRATOR_H

#include <Task.h>
#include <Queue.h>
#include "PhysicalParam/ConfigManager.h"


namespace Task {

    //! Turns raw entries of either file format into calibrated ones.
    template<typename Raw>
    class BasicCalibrator : public Base {
    private:
        OCL::ConfigManager &calibration;
        EntryQueue_t output_queue;
        BatchedQueue<Raw> &input_queue;

    public:
        const char *name() override { return "Calibrator"; }
        BasicCalibrator(OCL::ConfigManager &cal, BatchedQueue<Raw> &input);
        auto &GetQueue(){ return output_queue; }
        void Run() override;

    };

    using Calibrator = BasicCalibrator<const XIA_base_t *>;
    using TDRCalibrator = BasicCalibrator<TDR::Hit_t>;

}

#endif // CALIBRATOR_H
