// Reads windows from a binary file and prints the C++ features, one line per window.
// File layout: float acc_scale, float gyr_scale, then repeated windows of
// WIN*3 int16 accel followed by WIN*3 int16 gyro.   usage: test_features windows.bin
#include <stdio.h>
#include <stdlib.h>
#include "fall_features.h"

int main(int argc, char **argv)
{
    if (argc < 2) return 2;
    FILE *f = fopen(argv[1], "rb");
    if (!f) return 3;
    float s[2];
    if (fread(s, sizeof(float), 2, f) != 2) return 4;
    static int16_t a[fallfeat::WIN][3], g[fallfeat::WIN][3];
    float out[fallfeat::NFEAT];
    while (fread(a, sizeof(a), 1, f) == 1 && fread(g, sizeof(g), 1, f) == 1) {
        fallfeat::compute(a, g, s[0], s[1], out);
        for (int k = 0; k < fallfeat::NFEAT; k++) printf("%.7g%c", out[k], k + 1 < fallfeat::NFEAT ? ' ' : '\n');
    }
    fclose(f);
    return 0;
}
