#ifndef WAV_H_
#define WAV_H_

#include <stdint.h>
#include <stddef.h>
#include "rdftx.h"

enum WavOperation
{
    WAV_READ = 0,
    WAV_WRITE = 1,
};

enum WavType
{
    WAV_PCM = 0, /**< 16-bit PCM */
    WAV_FLOAT = 1, /**< 32-bit float */
};

struct WavFile;

Status WavOpen(const char *path, enum WavOperation dir, enum WavType type, uint32_t sampleRate, struct WavFile **wf);

Status WavWrite(struct WavFile *w, const float *restrict data, size_t size);

Status WavClose(struct WavFile *w);

#endif