#ifndef TX_H_
#define TX_H_

#include "rdftx.h"
#include "wav.h"

/**
 * @brief Encode and modulate
 * @param *inFile Input file path
 * @param sampleRate Target sample rate (Hz)
 * @param redundancy RDFT mode (redundancy level)
 * @param outType Output wave file type
 * @param *outFile Output (wave) file path
 * @return Status code
 */
Status RdftEncode(const char *inFile, uint32_t sampleRate, enum RdftRedundancy redundancy, enum WavType outType, const char *outFile);


#endif