#ifndef SIGUTILS_H_
#define SIGUTILS_H_

#include "rdftx.h"

struct Fft;

enum Window
{
    NO_WINDOW = 0, /**< No (rectangular) window */
    HAMMING = 1, /**< Hamming (raised cosine) window  */
};

/**
 * @brief Initialize FFT instance
 * @param K FFT size exponent, N=2^K
 * @param **fft Pointer to where the FFT instance will be returned
 * @return Status code
 */
Status FftInit(size_t K, struct Fft **fft);

/**
 * @brief Calculate forward FFT of a real signal
 * @param *fft FFT instance
 * @param *in Input data (real)
 * @param *outR Real output data
 * @param *outI Imaginary output data
 * @param window Window function to use
 * @return Status code
 */
Status FftForward(const struct Fft *fft, const float *restrict in, float *restrict outR, float *restrict outI, enum Window window);

/**
 * @brief Calculate magnitudes of a complex numbers vector
 * @param *real Real part vector
 * @param *imag Imaginary part vector
 * @param size Vector size
 * @param *out Output vector
 */
void Magnitude(const float *real, const float *imag, size_t size, float *out);

/**
 * @brief Calculate forward DFT of a real signal
 * @param *in Input data (real)
 * @param *outR Real output data
 * @param *outI Imaginary output data
 * @param inSize Number of input samples
 * @param outSize Number of output bins
 * @param window Window function to use
 */
void DftForward(const float *restrict in, float *restrict outR, float *restrict outI, size_t inSize, size_t outSize, enum Window window);

/**
 * @brief Calculate Pearson correlation coefficient
 * @param *x Data buffer of size \a size + \a range
 * @param *y Pattern buffer of size \a size
 * @param size Size of \a y buffer
 * @param range Range of \a x buffer shifts to look for the highest correlation
 * @param *best Index of the \a x position with highest correlation - set to \a nullptr if not needed
 * @return Highest (in terms of absolute value) correlation coefficient
 */
float CrossCorrelation(const float *restrict x, const float *restrict y, size_t size, size_t range, size_t *best);

/**
 * @brief Find local maxima in vector
 * @param *in Input vector
 * @param *ref Vector of reference points indicies (points to search around for local maxima)
 * @param count Number of reference points (\a ref vector)
 * @param range One-sided search range around reference points (total range is from \a -range to \a +range, inclusive)
 * @param *inIdx Output vector of local maxima indices in the \a *in vector
 * @param *refIdx Output vector of \a *ref indices that have a corresponding local maximum
 * @return Number of local maxima (equal to or less than \a count)
 */
size_t FindLocalMaxima(const float *in, const size_t *ref, size_t count, size_t range, size_t *inIdx, size_t *refIdx);

/**
 * @brief Find linear fit (y=ax+b) for a set of points
 * @param *x Vector of \a x values
 * @param *y Vector of \a y values
 * @param size Number of points = size of \a x and \a y
 * @param *a Output \a a coefficient for y=ax+b
 * @param *b Output \a b coefficient for y=ax+b
 */
void FindLinearFit(const float *restrict x, const float *restrict y, size_t size, float *a, float *b);

/**
 * @brief Calculate (normalized) mean squared error
 * @param *observed Vector of observed values
 * @param *predicted Vector of predicted values
 * @param size Length of the input vectors
 * @param normalized \a false for absolute output, \a true for normalized output
 * @return (Normalized) Mean squared error
 */
float MeanSquaredError(const float *restrict observed, const float *restrict predicted, size_t size, bool normalized);

/**
 * @brief Calculate average (and standard deviation)
 * @param *x Input vector of values
 * @param size Number of elements in vector \a x
 * @param *stdDev Where to output the standard deviation - set to \a nullptr if not needed
 * @return Average of vector \a x
 */
float AverageAndStandardDeviation(const float *restrict x, size_t size, float *stdDev);

#define MIN(a, b) ((a) <= (b) ? (a) : (b))

#endif