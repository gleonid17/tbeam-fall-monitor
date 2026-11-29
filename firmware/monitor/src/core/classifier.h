// Classifier hook: features in, fall probability out.
//
// PLACEHOLDER used when the firmware is built without -DUSE_TFLM (see README). It is a hand-written rule, NOT the machine
// learning model, so that the whole system (alerts, timers, SMS) can be built and tested before the
// data exists. Replace the body of classify() with the TFLite Micro call (see README) and the
// rest of the firmware does not change. The presentation must use the trained model.
#pragma once
#include "fall_features.h"
#ifdef USE_TFLM
#include "../nn.h"   // must be outside namespace mon: the network functions are global (nn_tflm.cpp)
#endif

namespace mon {

inline float heuristicClassify(const float f[fallfeat::NFEAT])
{
    float amax = f[0] * 8.0f;          // g
    float post_std = f[8] * 1.0f;      // g
    float post_g = f[9] * 300.0f;      // deg/s
    float tilt = f[12] * 180.0f;       // degrees
    bool impact = amax >= 2.5f;
    bool still_after = post_std < 0.08f && post_g < 25.0f;
    bool orientation_changed = tilt >= 40.0f;
    return (impact && still_after && orientation_changed) ? 0.9f : 0.1f;
}

inline float classify(const float f[fallfeat::NFEAT])
{
#ifdef USE_TFLM
    float p;
    if (nnReady() && nnPredict(f, &p)) return p;   // trained network on the board
#endif
    return heuristicClassify(f);                    // placeholder rule (no model built in)
}

}  // namespace mon
