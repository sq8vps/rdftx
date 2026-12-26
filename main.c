#include "tx.h"
#include "rx.h"

int DebugLevel = 1;
bool AllowPartialDecoding = true;

int main(int argc, char **argv)
{
    //RdftEncode("test.txt", 11025, RDFT_REDUNDANCY_20, true, WAV_PCM, "out.wav");
    RdftDecode("out.wav");
    return 0;
}