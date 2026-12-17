#ifndef TX_H_
#define TX_H_

#include "rdftx.h"
#include "wav.h"

/**
 * @brief Encode and modulate
 * @param *inFile Input file path
 * @param sampleRate Target sample rate (Hz)
 * @param redundancy RDFT mode (redundancy level)
 * @param skipL3cT3c \a true to skip "start recording" leader (L3C) and "stop recording" trailer (T3C)
 * @param outType Output wave file type
 * @param *outFile Output (wave) file path
 * @return Status code
 */
Status RdftEncode(const char *inFile, uint32_t sampleRate, enum RdftRedundancy redundancy, bool skipL3cT3c, enum WavType outType, const char *outFile);


#endif