#ifndef RX_INSTANCE_H_
#define RX_INSTANCE_H_

#include <stddef.h>
#include <stdint.h>
#include "rdftx.h"
#include "config.h"

struct WavFile;
struct RdftModem;
struct Fft;
struct CFecRS;

/**
 * @brief Main RDFT receiver instance
 */
struct RdftRx
{
    /* General structures */
    struct WavFile *wav; /**< WAVE file handle */
    struct RdftModem *dem; /**< RDFT modem handle */
    struct CFecRS *outer; /**< Outer RS encoder/decoder */
    struct CFecRS *inner; /**< Innter RS encoder/decoder */

    /* Receiver configuration */
    uint32_t sampleRate; /**< Sample rate */
    size_t totalSamples; /**< Total number of samples */
    struct Fft *coarseFft; /**< Coarse FFT instance */
    size_t coarseDftSize; /**< Coarse DFT length */
    struct Fft *fineFft; /**< Fine DFT instance */
    size_t fineDftSize; /**< Fine DFT length */
    float coarseDftStep; /**< Coarse DFT frequency step */
    float fineDftStep; /**< Fine DFT frequency step */
    
    /* Buffers and reference tables */
    float *samples; /**< Sample buffer */
    float leaderFreqs[RDFT_SC_COUNT]; /**< List of leader/trailer spectral peaks frequencies */
    union
    {
        float *magnitude; /**< Buffer for spectrum magnitude */
        float *dftBufferR; /**< Buffer for real DFT outputs */
    };
    float *dftBufferI; /**< Buffer for imaginary DFT outputs */
    float *leaderMask; /**< Leader/trailer coarse tuning spectral mask */
    size_t leaderMaskSize; /**< Size of the leader/trailer spectral mask */

    struct
    {
        float *mask; /**< Frame sequence symbol mask */
        size_t size; /**< Size of the frame sequence symbol mask */
        float avg; /**< Average of \a *mask */
    } frameSeq;

    float *demodBuffer[2]; /**< Buffer for demodulated samples to allow for differential decoding */
    size_t demodBufferSize; /**< Size of the demodulator buffer */

    size_t demodPosition; /**< Current demodulator position (samples) */

    /* Specialized decoding yield */

    /**
     * @brief Leader and trailer decoding yield
     */
    struct LeaderTrailer
    {
        bool found; /**< Leader/trailer was found */
        size_t pass; /**< Current search pass number */
        size_t position; /**< Sample position */
        size_t matchingScCount; /**< Number of matching subcarriers */
        float quality; /**< Total quality factor */
        float slope; /**< Frequency slope/scale */
        float offset; /**< Frequency offset */
    } leader, trailer;

    /**
     * @brief Frame decoding yield
     */
    struct Frame
    {
        size_t position; /**< Sample position */
        size_t spread; /**< Spread of offsets */
        intptr_t offset[RDFT_SC_COUNT]; /**< Sample position offset on each subcarrier */
        size_t length[RDFT_SC_COUNT]; /**< Number of samples in a frame (including frame sequence delimiter) on each subcarrier */
        float nmse[RDFT_SC_COUNT]; /**< Normalized mean squared error on each subcarrier */
        float avg[RDFT_SC_COUNT]; /**< Average value of the decoded frame sequence delimiter */
        bool goodEnough[RDFT_SC_COUNT]; /**< Is the decoded frame sequence delimiter good enough on its own? */

        size_t outerErrors; /**< Total number of outer symbol errors */
        size_t innerErrors; /**< Total number (sum) of inner symbol errors (errors in all subcarriers) */
        bool success; /**< Was this frame decoded succesfully? */
    } *frame;

    /* General decoding yield */
    float slope; /**< Frequency slope/scale - sampling frequency mismatch */
    float drift; /**< Frequency drift (Hz/s) */
    float samplesPerSymbol; /**< Number of samples per symbol */
    size_t frameCount; /**< Number of frames */
    size_t bestSc; /**< Index of the best subcarrier */
    size_t mode; /**< Transmission mode index (redundancy) */

    struct
    {
        float slope; /**< Slope of offsets between each subcarrier */
        intptr_t offset0; /**< Offset of the earliest subcarrier  */
    } offset;

    void *buffers;
};

constexpr char STEP_DELIMITER[] = "-----------------------------------------------------\n";
constexpr char STAGE_DELIMITER[] = "******************************************************\n";
#define PRINT_PASS_DELIMITER(n) printf("================ Starting pass %"PRIu64" ================\n", (uint64_t)(n))

constexpr size_t RDFT_DEMOD_CONTINUE = (size_t)(-1);

/**
 * @brief Seek and demodulate
 * @param *rx RDFT receiver instance
 * @param count Number of samples to output
 * @param position Starting sample position
 * @param *output Output sample buffer
 * @param *actualCount Number of actually produced output values, less or equal to \a count
 * @return Status code
 * @note This function relies on \a rx->samplesPerSymbol parameter for proper differential decoding.
 */
Status RdftSeekAndDemodulate(struct RdftRx *rx, size_t count, size_t position, float *output, size_t *actualCount);

#endif