#include "sf_input_service.h"
#include <cerrno>

namespace {
int state, nextState, configured, starts, stops, stopDelay;
bool stopping;
}
extern "C" void FixtureReset(int initialState, int afterStart) {
    state = initialState;
    nextState = afterStart;
    configured = starts = stops = stopDelay = 0;
    stopping = false;
}
extern "C" void FixtureSetState(int value) { state = value; }
extern "C" int FixtureConfigurations() { return configured; }
extern "C" int FixtureStarts() { return starts; }
extern "C" int FixtureStops() { return stops; }
extern "C" void FixtureStopDelay(int polls) { stopDelay = polls; }
extern "C" int AYCPU_SF_Status() {
    if (stopping && stopDelay >= 0 && stopDelay-- == 0) { state = 3; stopping = false; }
    return state;
}
extern "C" int AYCPU_SF_ConfigureInput(const surface_lab::InputConfig *config) {
    if (state != 0 && state != 3) return EBUSY;
    if (!config || !surface_lab::ValidInputConfig(*config)) return EINVAL;
    ++configured;
    return 0;
}
extern "C" int AYCPU_SF_Start() {
    if (state != 0 && state != 3) return EALREADY;
    ++starts;
    state = nextState;
    return 0;
}
extern "C" void AYCPU_SF_Stop() {
    ++stops;
    if (stopDelay == 0) state = 3;
    else stopping = true;
}
