//
// Created by Vetle Wegner Ingeberg on 04/04/2023.
//

#ifndef TTREEMANAGER_H
#define TTREEMANAGER_H

#include <noroot/File.h>
#include <noroot/Tree.h>

#include <algorithm>
#include <array>
#include <cstring>

#include <entry.h>
#include <event.h>

#ifndef MAX_ENTRIES
#define MAX_ENTRIES 128
#endif // MAX_ENTRIES

#ifndef TRACE_MAX_LENGTH
#define TRACE_MAX_LENGTH 8192
#endif // TRACE_MAX_LENGTH

#ifndef QDC_SIZE
#define QDC_SIZE 8
#endif // QDC_SIZE

namespace Task {

    namespace details {
        class TriggerEntry {
        private:
            unsigned short ID;
            bool finishflag;
            unsigned int adcvalue; // stored as Trigger_ADCValue/i
            long long timestamp;
            double energy;
            bool cfdfail;
            double cfdcorr;
            unsigned short idx;     //!< Index in list of detectors that the trigger corresponds to.
            std::array<uint32_t, QDC_SIZE> qdc;
            std::array<uint16_t, TRACE_MAX_LENGTH> trace;

        public:
            explicit TriggerEntry(noroot::TTree &tree, const bool& traces);

            inline void Fill(const Entry_t *trigger)
            {
                ID = trigger->detectorID;
                finishflag = trigger->finishflag;
                adcvalue = trigger->adcvalue;
                timestamp = trigger->timestamp;
                energy = trigger->energy;
                cfdfail = trigger->cfdfail;
                cfdcorr = trigger->cfdcorr;
                qdc = trigger->qdc;
                trace.fill(0);
                if ( trigger->trace.size() <= TRACE_MAX_LENGTH )
                    std::copy(trigger->trace.begin(), trigger->trace.end(), trace.begin());
            }
        };

        class DetectorEntries
        {
        private:
            int mult;    //!< Number of entries of the detector type in event    */
            unsigned short ID[MAX_ENTRIES]; //!< ID number of the detector event.           */
            bool finishflag[MAX_ENTRIES];   //!< Pile-up flag   */
            unsigned int adcvalue[MAX_ENTRIES]; //!< 16-bit ADC reading */
            //unsigned short cfdvalue[MAX_ENTRIES]; //!< 16-bit CFD result (obmitted for now since this should not be done afterwards...) */
            long long timestamp[MAX_ENTRIES];   //!< Timestamp in ns    */
            double energy[MAX_ENTRIES]; //!< Energy of the event    */
            double time[MAX_ENTRIES];   //!< Time w.r.t. trigger    */
            bool cfdfail[MAX_ENTRIES];  //!< Result of the CFD filter   */
            double cfdcorr[MAX_ENTRIES]; //!< CFD correction to the timestamp    */
            unsigned qdc[MAX_ENTRIES][QDC_SIZE]; //!< QDC entries */
            int trace_entries[MAX_ENTRIES]; //!< Number of trace entries */
            unsigned short trace[MAX_ENTRIES][TRACE_MAX_LENGTH]; //!< Trace entries */
            //MultiTraceType trace; //!< Traces (if applicable) */

        public:
            DetectorEntries(noroot::TTree &tree, const char *base_name, const bool& traces);


            inline void Fill(const subvector<Entry_t> &entries, const Entry_t *trigger = nullptr){
                mult = 0;
                for ( auto &entry : entries ){
                    if ( mult == MAX_ENTRIES )
                        break; // the arrays are full
                    ID[mult] = entry.detectorID;
                    finishflag[mult] = entry.finishflag;
                    adcvalue[mult] = entry.adcvalue;
                    timestamp[mult] = entry.timestamp;
                    energy[mult] = entry.energy;

                    if ( trigger ){
                        time[mult] = double(entry.timestamp - trigger->timestamp);
                        time[mult] += entry.cfdcorr - trigger->cfdcorr;
                    } else {
                        time[mult] = 0;
                    }

                    if ( !entry.qdc.empty() ) {
                        //for (int i = 0; i < 8; ++i) qdc[mult][i] = entry.qdc[i];
                        memcpy(qdc[mult], entry.qdc.data(), QDC_SIZE * sizeof(unsigned));
                    } else {
                        //for (int i = 0; i < 8; ++i) qdc[mult][i] = 0;
                        memset(qdc[mult], 0, QDC_SIZE * sizeof(unsigned));
                    }
                    trace_entries[mult] = entry.trace.size();
                    if ( !entry.trace.empty() && entry.trace.size() <= TRACE_MAX_LENGTH ) {
                        memcpy(trace[mult], entry.trace.data(), entry.trace.size() * sizeof(unsigned short));
                    } else {
                        memset(trace[mult], 0, TRACE_MAX_LENGTH * sizeof(unsigned short));
                    }

                    cfdfail[mult] = entry.cfdfail;
                    cfdcorr[mult++] = entry.cfdcorr;

                }
            }

            inline void reset(){ mult = 0; }
        };

    }

    namespace ROOT {
        //! Writes triggered events to the tree "ocl_events" of a file.
        /*!
         * The file owns the tree and writes it when it closes; the TTreeManager
         * holds the values of the current event, so it must live until the last Fill().
         */
        class TTreeManager {
        private:
            noroot::TTree &tree;

            details::TriggerEntry trigger;
            details::DetectorEntries deDet;
            details::DetectorEntries eDet;
            details::DetectorEntries ppacDet;
            details::DetectorEntries labrDet;
            details::DetectorEntries qintDet;
            details::DetectorEntries oscarFDet;
            details::DetectorEntries oscarBDet;

            details::DetectorEntries *GetDet(const DetectorType &type){
                switch ( type ) {
                    case DetectorType::labr : return &labrDet;
                    case DetectorType::deDet : return &deDet;
                    case DetectorType::eDet : return &eDet;
                    case DetectorType::ppac : return &ppacDet;
                    case DetectorType::qint : return &qintDet;
                    case DetectorType::oscarF : return &oscarFDet;
                    case DetectorType::oscarB : return &oscarBDet;
                    default : return nullptr;
                }
            }

        public:


            TTreeManager(noroot::Directory &directory, const bool& traces, const char *title = "OCL events")
                : tree( directory.MakeTree("ocl_events", title) )
                , trigger( tree, traces )
                , deDet( tree, "deDet", traces )
                , eDet( tree, "eDet", traces )
                , ppacDet( tree, "ppac", traces )
                , labrDet( tree, "labr", traces )
                , qintDet( tree, "qint", traces )
                , oscarFDet( tree, "oscar", traces )
                , oscarBDet( tree, "oscarB", traces )
            {
            }

            inline void Fill(const Triggered_event &event)
            {
                if ( event.GetTrigger() )
                    trigger.Fill(event.GetTrigger());
                for ( auto &type : {DetectorType::labr, DetectorType::deDet, DetectorType::eDet,DetectorType::ppac,
                                    DetectorType::qint, DetectorType::oscarF, DetectorType::oscarB,} ){
                    GetDet(type)->reset();
                    GetDet(type)->Fill(event.GetDetector(type), event.GetTrigger());
                }
                tree.Fill();
            }
        };
    }
}



#endif // TTREEMANAGER_H
