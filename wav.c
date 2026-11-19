#include "wav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"

#define PACKED __attribute__ ((packed))

enum
{
    WAVE_FORMAT_PCM = 1,
    WAVE_FORMAT_IEEE_FLOAT = 3,
};

struct WavHeader
{
    char riff[4]; /**< "RIFF" header */
    uint32_t size; /**< Total size */
    char wave[4]; /**< "WAVE" ID */
} PACKED;

#define WAVE_RIFF_ID "RIFF"
#define WAVE_WAVE_ID "WAVE"

struct WavFmt
{
    char id[4]; /**< "fmt " */
    uint32_t size; /**< Chunk size */
    uint16_t format; /**< Format tag */
    uint16_t channels; /**< Number of channels */
    uint32_t sampleRate; /**< Sample rate (Hz) */
    uint32_t dataRate; /**< Avg. data rate: sample rate * bits per sample * channels / 8 */
    uint16_t align; /**< Data block alignment: channels * bits per sample / 8 */
    uint16_t bitsPerSample; /**< Bits per sample */
    uint16_t extensionSize; /**< Extension size, non-PCM only */
} PACKED;

#define WAVE_FMT_ID "fmt "

struct WavFact
{
    char id[4]; /**< "fact" */
    uint32_t size; /**< Chunk size */
    uint32_t samplesPerChannel; /**< Samples per channel */
} PACKED;

#define WAVE_FACT_ID "fact"

struct WavData
{
    char id[4]; /**< "data" */
    uint32_t size; /**< Chunk size */
    char samples[]; /**< Samples */
} PACKED;

#define WAVE_DATA_ID "data"

#define WAVE_FLOAT_HEADER_SIZE (sizeof(struct WavHeader) + sizeof(struct WavFmt) + sizeof(struct WavFact) + sizeof(struct WavData))
#define WAVE_PCM_HEADER_SIZE (WAVE_FLOAT_HEADER_SIZE - 2)

struct WavFile
{
    FILE* f; /**< C file handle */
    void *header; /**< Wave header buffer */
    enum WavType type; /**< Wave file type */
    enum WavOperation dir; /**< Write or read */
    size_t samplesWritten; /**< Number of samples written */
    int16_t *pcm; /**< PCM conversion buffer */
};

Status WavOpen(const char *path, enum WavOperation dir, enum WavType type, uint32_t sampleRate, struct WavFile **wf)
{
    struct WavFile *w = nullptr;
    struct WavHeader *header = nullptr;
    struct WavFmt *fmt = nullptr;
    struct WavFact *fact = nullptr;
    struct WavData *data = nullptr;

    if(nullptr == wf)
        return BAD_PARAMETER;
    
    w = calloc(1, sizeof(*w));
    if(nullptr == w)
        return NO_RESOURCES;

    w->f = fopen(path, (WAV_READ == dir) ? "rb" : "wb+");
    if(nullptr == w->f)
        return LIBC_ERROR;
    
    w->header = malloc(WAVE_FLOAT_HEADER_SIZE);
    if(nullptr == w->header)
    {
        fclose(w->f);
        free(w);
        return NO_RESOURCES;
    }
    
    if(WAV_PCM == type)
    {
        w->pcm = malloc(sizeof(*w->pcm) * SAMPLE_BUFFER_SIZE);
        if(nullptr == w->pcm)
        {
            fclose(w->f);
            free(w->header);
            free(w);
            return NO_RESOURCES;
        }
    }

    w->type = type;
    w->dir = dir;

    header = w->header;
    fmt = (struct WavFmt*)(header + 1);
    if(WAV_FLOAT == type)
        fact = (struct WavFact*)(fmt + 1);
    else
        fact = (struct WavFact*)((uintptr_t)fmt + sizeof(*fmt) - 2);
    data = (struct WavData*)(fact + 1);

    memcpy(header->riff, WAVE_RIFF_ID, 4);
    memcpy(header->wave, WAVE_WAVE_ID, 4);
    
    memcpy(fmt->id, WAVE_FMT_ID, 4);
    fmt->size = (WAV_FLOAT == type) ? 18 : 16;
    fmt->format = (WAV_FLOAT == type) ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM;
    fmt->channels = 1;
    fmt->sampleRate = sampleRate;
    fmt->bitsPerSample = (WAV_FLOAT == type) ? 32 : 16;
    fmt->dataRate = sampleRate * fmt->bitsPerSample / 8;
    fmt->align = fmt->bitsPerSample / 8;

    //non-PCM only below
    fmt->extensionSize = 0;

    memcpy(fact->id, WAVE_FACT_ID, 4);
    fact->size = 4;

    memcpy(data->id, WAVE_DATA_ID, 4);

    if(0 != fseek(w->f, (WAV_FLOAT == w->type) ? WAVE_FLOAT_HEADER_SIZE : WAVE_PCM_HEADER_SIZE, SEEK_SET))
    {
        free(w->header);
        fclose(w->f);
        free(w);
        return LIBC_ERROR;
    }

    *wf = w;

    return OK;
}

Status WavWrite(struct WavFile *w, const float *restrict data, size_t size)
{
    if(nullptr == w)
        return BAD_PARAMETER;

    if(WAV_READ == w->dir)
        return BAD_PARAMETER;

    size_t written = 0;

    if(WAV_FLOAT == w->type)
    {
        written = fwrite(data, sizeof(float), size, w->f);
    }
    else
    {
        for(size_t i = 0; i < size; i++)
            w->pcm[i] = data[i] * (float)INT16_MAX;

        written = fwrite(w->pcm, sizeof(w->pcm[0]), size, w->f);
    }
    w->samplesWritten += written;
    if(written < size)
        return LIBC_ERROR;

    return OK;
}

Status WavClose(struct WavFile *w)
{
    struct WavHeader *header = nullptr;
    struct WavFmt *fmt = nullptr;
    struct WavFact *fact = nullptr;
    struct WavData *wdata = nullptr;

    if(nullptr == w)
        return BAD_PARAMETER;

    header = w->header;
    fmt = (struct WavFmt*)(header + 1);
    if(WAV_FLOAT == w->type)
        fact = (struct WavFact*)(fmt + 1);
    else
        fact = (struct WavFact*)((uintptr_t)fmt + sizeof(*fmt) - 2);
    wdata = (struct WavData*)(fact + 1);

    wdata->size = (fmt->bitsPerSample / 8) * w->samplesWritten;
    fact->samplesPerChannel = w->samplesWritten;
    header->size = 4 + 26 + 12 + 8 + (fmt->bitsPerSample / 8) * w->samplesWritten;

    rewind(w->f);
    fwrite(w->header, 1, (WAV_FLOAT == w->type) ? WAVE_FLOAT_HEADER_SIZE : WAVE_PCM_HEADER_SIZE, w->f);

    fflush(w->f);
    fclose(w->f);
    free(w->header);
    free(w->pcm);
    free(w);
    return OK;
}