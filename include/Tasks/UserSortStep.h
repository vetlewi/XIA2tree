#ifndef USERSORTSTEP_H
#define USERSORTSTEP_H

#include "EventStep.h"

#include <UserSort/UserSortManager.h>

namespace Task {

    //! Gives every event to the user sort plugin (-u). Never drops an event.
    class UserSortStep : public EventStep {
        UserSortManager plugin;
    public:
        UserSortStep(const OCL::UserConfiguration &config, const char *library)
            : plugin( histograms, config, library ) {}
        const char *name() const override { return "UserSort"; }
        bool Process(const Triggered_event &event) override { plugin.FillEvent(event); return true; }
    };
}

#endif // USERSORTSTEP_H
