#ifndef WAV_H_
#define WAV_H_

#include <stdint.h>
#include <stddef.h>
#include "rdftx.h"

enum WavOperation
{
    WAV_READ = 0, /**< Read WAVE file */
    WAV_WRITE = 1, /**< Write WAVE file */
};

enum WavType
{
    WAV_PCM = 0, /**< 16-bit PCM */
    WAV_FLOAT = 1, /**< 32-bit float */
};

struct WavFile;

/**
 * @brief Open WAVE file
 * @param *path File path
 * @param dir Data direction: \ref WAV_READ or \ref WAV_WRITE
 * @param type File type: \ref WAV_PCM or \ref WAV_FLOAT. Ignored for \ref WAV_READ.
 * @param sampleRate Sample rate in Hz. Ignored for \ref WAV_READ.
 * @param **wf Pointer to which the WAVE file handle will be returned
 * @return Status code
 */
Status WavOpen(const char *path, enum WavOperation dir, enum WavType type, uint32_t sampleRate, struct WavFile **wf);

/**
 * @brief Write samples to WAVE file
 * @param *w WAVE file handle
 * @param *data Float samples buffer
 * @param size Number of samples (no hard limit).
 * @return Status code
 */
Status WavWrite(struct WavFile *w, const float *restrict data, size_t size);

/**
 * @brief Read samples from WAVE file
 * @param *w WAVE file handle
 * @param *data Float samples buffer
 * @param requestedSize Maximum number of samples (no hard limit).
 * @param *actualSize Pointer to where to return the actual number of read samples.
 * @return Status code
 */
Status WavRead(struct WavFile *w, float *restrict data, size_t requestedSize, size_t *actualSize);

/**
 * @brief Flush and close WAVE file
 * @param *w WAVE file handle
 * @return Status code
 */
Status WavClose(struct WavFile *w);

/**
 * @brief Set read sample position
 * @param *w WAVE file handle
 * @param position Sample position
 * @return Status code
 */
Status WavSeek(struct WavFile *w, size_t position);

/**
 * @brief Get WAVE file sample rate
 * @param *w WAVE file handle
 * @return Sample rate or 0 if \a *w is invalid.
 */
uint32_t WavGetSampleRate(const struct WavFile *w);

/**
 * @brief Get number of samples written or available in WAVE file
 * @param *w WAVE file handle
 * @return Number of samples written to/available in the WAVE file or 0 if \a *w is invalid.
 */
size_t WavGetTotalSamples(const struct WavFile *w);

#endif