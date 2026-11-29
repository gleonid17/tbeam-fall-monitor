#pragma once
// Neural network interface (implemented in nn_tflm.cpp when built with -DUSE_TFLM).
#define NN_NFEAT 13
bool nnInit();
bool nnReady();
bool nnPredict(const float* feat, float* prob);
