#include "tx.h"

int main(int argc, char **argv)
{
    RdftEncode("test.txt", 11025, RDFT_REDUNDANCY_20, WAV_PCM, "out.wav");
    return 0;
}