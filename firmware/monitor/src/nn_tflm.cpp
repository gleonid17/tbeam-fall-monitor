// On-board inference with TensorFlow Lite Micro (same approach as the course ML lab).
// Compiled only with -DUSE_TFLM. Model bytes come from model_data.cc (exported by fall_ml/train.py),
// symbols g_model_data / g_model_data_len, exactly like the lab's model_data.h.
//
// NOTE: the lab pins tanakamasayuki/TensorFlowLite_ESP32 @ 1.0.0 and its model_runner.cpp is the reference
// for the interpreter calls. If the build complains about the MicroInterpreter constructor or the op
// resolver, copy those few lines from the lab's src/common/model_runner.cpp. Everything else here stays.
#ifdef USE_TFLM
#include <Arduino.h>
#include <TensorFlowLite_ESP32.h>
#include "tensorflow/lite/micro/micro_interpreter.h"
#include "tensorflow/lite/micro/micro_mutable_op_resolver.h"
#include "tensorflow/lite/micro/micro_error_reporter.h"
#include "tensorflow/lite/schema/schema_generated.h"
#include "model_data.h"
#include "nn.h"

namespace {
constexpr int kArenaBytes = 16 * 1024;
alignas(16) uint8_t g_arena[kArenaBytes];
const tflite::Model* g_model = nullptr;
tflite::MicroMutableOpResolver<4> g_resolver;
tflite::MicroInterpreter* g_interp = nullptr;
TfLiteTensor* g_in = nullptr;
TfLiteTensor* g_out = nullptr;
bool g_ok = false;
}  // namespace

bool nnInit()
{
    g_model = tflite::GetModel(g_model_data);
    if (g_model->version() != TFLITE_SCHEMA_VERSION) { Serial.println("nn: schema version mismatch"); return false; }
    g_resolver.AddFullyConnected();
    g_resolver.AddLogistic();
    g_resolver.AddReshape();
    g_resolver.AddRelu();
    static tflite::MicroErrorReporter errReporter;   // this library version needs the reporter passed in
    static tflite::MicroInterpreter interp(g_model, g_resolver, g_arena, kArenaBytes, &errReporter);
    g_interp = &interp;
    if (g_interp->AllocateTensors() != kTfLiteOk) { Serial.println("nn: AllocateTensors failed"); return false; }
    g_in = g_interp->input(0);
    g_out = g_interp->output(0);
    if (g_in->type != kTfLiteFloat32 || g_out->type != kTfLiteFloat32 || g_in->dims->data[1] != NN_NFEAT) {
        Serial.println("nn: model must be float32 [1,13] -> [1,1]");
        return false;
    }
    Serial.printf("nn: ready, model %u bytes, arena used %u bytes\n", g_model_data_len, (unsigned)g_interp->arena_used_bytes());
    g_ok = true;
    return true;
}

bool nnReady() { return g_ok; }

bool nnPredict(const float* feat, float* prob)
{
    if (!g_ok) return false;
    for (int i = 0; i < NN_NFEAT; i++) g_in->data.f[i] = feat[i];   // every input assigned before Invoke
    if (g_interp->Invoke() != kTfLiteOk) return false;
    *prob = g_out->data.f[0];
    return true;
}
#endif
