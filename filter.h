#ifndef FILTER_H_
#define FILTER_H_

#include "rdftx.h"

struct Filter;

/**
 * @brief Construct low-pass FIR filter
 * @param fs Sampling frequency (Hz)
 * @param fc Cutoff frequency (Hz)
 * @param N Filter length (taps)
 * @param **filter Pointer to where the filter instance will be stored
 * @return Status code
 */
Status FilterInitFir(uint32_t fs, float fc, size_t N, struct Filter **filter);

/**
 * @brief Initialize FIR with provided coefficients
 * @param *coeffs Coefficients to be used
 * @param N Filter length (taps)
 * @param **filter Pointer to where the filter instance will be stored
 * @return Status code
 */
Status FilterInitFirEx(const float *coeffs, size_t N, struct Filter **filter);


/**
 * @brief Destroy filter
 * @param *f Filter instance
 * @return Status code
 */
Status FilterDeinit(struct Filter *f);

/**
 * @brief Filter sample
 * @param *f Filter instance
 * @param in Input sample
 * @return Output sample or 0 on failure
 */
float FilterProcess(struct Filter *f, float in);

/**
 * @brief Filter sample
 * @param *f Filter instance
 * @param in Input sample
 * @param skip True to skip output sample calculation
 * @return Output sample when \a skip is \a false, 0 on failure or if \a skip is \a true
 */
float FilterProcessA(struct Filter *f, float in, bool skip);

#endif