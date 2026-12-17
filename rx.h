#ifndef RX_H_
#define RX_H_

#include "rdftx.h"

/**
 * @brief Demodulate and decode
 * @param *inFile Input recording file path
 * @return Status code
 */
Status RdftDecode(const char *inFile);



#endif