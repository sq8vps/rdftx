#include "wav.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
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
    struct WavHeader *header;
    struct WavFmt *fmt;
    struct WavFact *fact;
    struct WavData *data;
    enum WavType type; /**< Wave file type */
    enum WavOperation dir; /**< Write or read */
    int16_t *pcm; /**< PCM conversion buffer */
    size_t samplesTotal; /**< Number of samples written or available in the file */
    size_t dataPosition; /**< Position of the first sample */
};

Status WavOpen(const char *path, enum WavOperation dir, enum WavType type, uint32_t sampleRate, struct WavFile **wf)
{
    Status status = OK;
    struct WavFile *w = nullptr;

    if(nullptr == wf)
        return BAD_PARAMETER;
    
    w = calloc(1, sizeof(*w));
    if(nullptr == w)
        return NO_RESOURCES;

    w->f = fopen(path, (WAV_READ == dir) ? "rb" : "wb+");
    if(nullptr == w->f)
    {
        printf("Cannot open %s\n", path);
        return LIBC_ERROR;
    }
    
    w->header = malloc(WAVE_FLOAT_HEADER_SIZE);
    if(nullptr == w->header)
    {
        status = NO_RESOURCES;
        goto error;
    }
    memset(w->header, 0, WAVE_FLOAT_HEADER_SIZE);

    w->type = type;
    w->dir = dir;

    w->fmt = (struct WavFmt*)(w->header + 1);

    if(WAV_WRITE == dir)
    {
        if(WAV_FLOAT == type)
            w->fact = (struct WavFact*)(w->fmt + 1);
        else
            w->fact = (struct WavFact*)((uintptr_t)w->fmt + sizeof(*w->fmt) - 2);
        w->data = (struct WavData*)(w->fact + 1);

        memcpy(w->header->riff, WAVE_RIFF_ID, 4);
        memcpy(w->header->wave, WAVE_WAVE_ID, 4);
        
        memcpy(w->fmt->id, WAVE_FMT_ID, 4);
        w->fmt->size = (WAV_FLOAT == type) ? 18 : 16;
        w->fmt->format = (WAV_FLOAT == type) ? WAVE_FORMAT_IEEE_FLOAT : WAVE_FORMAT_PCM;
        w->fmt->channels = 1;
        w->fmt->sampleRate = sampleRate;
        w->fmt->bitsPerSample = (WAV_FLOAT == type) ? 32 : 16;
        w->fmt->dataRate = sampleRate * w->fmt->bitsPerSample / 8;
        w->fmt->align = w->fmt->bitsPerSample / 8;

        //non-PCM only below
        w->fmt->extensionSize = 0;

        memcpy(w->fact->id, WAVE_FACT_ID, 4);
        w->fact->size = 4;

        memcpy(w->data->id, WAVE_DATA_ID, 4);

        if(0 != fseek(w->f, (WAV_FLOAT == w->type) ? WAVE_FLOAT_HEADER_SIZE : WAVE_PCM_HEADER_SIZE, SEEK_SET))
        {
            status = LIBC_ERROR;
            goto error;
        }
    }
    else //if(WAV_READ == dir)
    {
        struct
        {
            char id[4];
            uint32_t size;
        } buf;
        bool fmtFound = false;

        w->data = (struct WavData*)(w->fmt + 1);

        if(sizeof(*w->header) != fread(w->header, 1, sizeof(*w->header), w->f))
        {
            if(feof(w->f))
                printf("File is too short.\n");
            status = BAD_FORMAT;
            goto error;
        }

        if(memcmp(w->header->riff, WAVE_RIFF_ID, sizeof(w->header->riff))
            || memcmp(w->header->wave, WAVE_WAVE_ID, sizeof(w->header->wave)))
        {
            printf("File is not a WAVE file - bad header.\n");
            status = BAD_FORMAT;
            goto error;
        }

        while(1)
        {
            if(sizeof(buf) != fread(&buf, 1, sizeof(buf), w->f))
            {
                printf("File is too short.\n");
                status = BAD_FORMAT;
                goto error;
            }

            if(!memcmp(buf.id, WAVE_FMT_ID, sizeof(buf.id)))
            {
                //fmt chunk must be at least 16 bytes long, but can have extensions, too
                if(buf.size < 16)
                {
                    printf("File is broken.\n");
                    status = BAD_FORMAT;
                    goto error;
                }
                if(16 != fread(&w->fmt->format, 1, 16, w->f))
                {
                    printf("File is broken.\n");
                    status = BAD_FORMAT;
                    goto error;
                }

                if((WAVE_FORMAT_PCM != w->fmt->format) && (WAVE_FORMAT_IEEE_FLOAT != w->fmt->format))
                {
                    printf("WAVE format 0x%"PRIX16" not supported.\n", w->fmt->format);
                    status = BAD_FORMAT;
                    goto error;
                }

                type = (WAVE_FORMAT_PCM == w->fmt->format) ? WAV_PCM : WAV_FLOAT;
                w->type = type;

                if(1 != w->fmt->channels)
                {
                    printf("Unsupported number of channels (%"PRIu16").\n", w->fmt->channels);
                    status = BAD_FORMAT;
                    goto error;
                }

                if((WAVE_FORMAT_PCM == w->fmt->format) && (16 != w->fmt->bitsPerSample))
                {
                    printf("%"PRIu16" bits per sample are not supported for the PCM format.\n", w->fmt->bitsPerSample);
                    status = BAD_FORMAT;
                    goto error;
                }
                else if((WAVE_FORMAT_IEEE_FLOAT == w->fmt->format) && (32 != w->fmt->bitsPerSample))
                {
                    printf("%"PRIu16" bits per sample are not supported for the IEEE float format.\n", w->fmt->bitsPerSample);
                    status = BAD_FORMAT;
                    goto error;
                }

                if(buf.size != 16)
                {
                    if(fseek(w->f, buf.size - 16, SEEK_CUR))
                    {
                        status = LIBC_ERROR;
                        goto error;
                    }
                }

                fmtFound = true;
            }
            else if(!memcmp(buf.id, WAVE_DATA_ID, sizeof(buf.id)))
            {
                if(0 == buf.size)
                {
                    printf("WAVE file has no samples.\n");
                    status = BAD_FORMAT;
                    goto error;
                }

                size_t start = ftell(w->f);
                if((size_t)(-1) == start)
                {
                    status = LIBC_ERROR;
                    goto error;
                }

                if(fseek(w->f, 0, SEEK_END))
                {
                    status = LIBC_ERROR;
                    goto error;
                }

                size_t end = ftell(w->f);
                if((size_t)(-1) == end)
                {
                    status = LIBC_ERROR;
                    goto error;
                }

                if(fseek(w->f, start, SEEK_SET))
                {
                    status = LIBC_ERROR;
                    goto error;
                }

                w->dataPosition = start;
                w->samplesTotal = (end - start) / (w->fmt->channels * w->fmt->bitsPerSample / 8);
                if(buf.size != (end - start))
                {
                    printf("Number of data bytes do not match: expected %"PRIu32", calculated %"PRIu64".\n",
                        buf.size, (uint64_t)(end - start));
                }

                w->data->size = buf.size;
                break;
            }
            else if(fseek(w->f, buf.size, SEEK_CUR))
            {
                status = LIBC_ERROR;
                goto error;
            }
        }

        if(!fmtFound)
        {
            printf("\"fmt\" chunk not found in WAVE file.\n");
            status = BAD_FORMAT;
            goto error;
        }
    }

    if(WAV_PCM == type)
    {
        w->pcm = malloc(sizeof(*w->pcm) * SAMPLE_BUFFER_SIZE);
        if(nullptr == w->pcm)
        {
            status = NO_RESOURCES;
            goto error;
        }
    }

    *wf = w;

    return OK;

error:
    fclose(w->f);
    free(w->header);
    free(w->pcm);
    free(w);
    return status;
}

Status WavWrite(struct WavFile *w, const float *restrict data, size_t size)
{
    if(nullptr == w)
        return BAD_PARAMETER;

    if(WAV_WRITE != w->dir)
        return BAD_PARAMETER;

    size_t written = 0;

    if(WAV_FLOAT == w->type)
    {
        written = fwrite(data, sizeof(float), size, w->f);
    }
    else
    {
        size_t s = 0;
        while(s != size)
        {
            size_t chunkSize = ((size - s) > SAMPLE_BUFFER_SIZE) ? SAMPLE_BUFFER_SIZE : (size - s);

            for(size_t i = 0; i < chunkSize; i++)
                w->pcm[i] = data[s + i] * (float)INT16_MAX;

            written += fwrite(w->pcm, sizeof(w->pcm[0]), chunkSize, w->f);
            s += chunkSize;
        }
    }
    w->samplesTotal += written;
    if(written < size)
        return LIBC_ERROR;

    return OK;
}

Status WavRead(struct WavFile *w, float *restrict data, size_t requestedSize, size_t *actualSize)
{
    if(nullptr == w)
        return BAD_PARAMETER;
        
    if(WAV_READ != w->dir)
        return BAD_PARAMETER;

    if(feof(w->f))
    {
        *actualSize = 0;
        return OK;
    }

    if(WAV_FLOAT == w->type)
    {
        *actualSize = fread(data, sizeof(float), requestedSize, w->f);
        if((*actualSize != requestedSize) && ferror(w->f))
            return LIBC_ERROR;
    }
    else
    {
        size_t read = 0;
        size_t s = 0;
        while(read != requestedSize)
        {
            size_t chunkSize = ((requestedSize - read) > SAMPLE_BUFFER_SIZE) ? SAMPLE_BUFFER_SIZE : (requestedSize - read);

            s = fread(w->pcm, sizeof(int16_t), chunkSize, w->f);
            if((s != chunkSize) && ferror(w->f))
                return LIBC_ERROR;

            for(size_t i = 0; i < s; i++)
                data[read + i] = (float)w->pcm[i] * (1.f / (float)INT16_MAX);

            read += s;

            if(feof(w->f))
                break;
        }

        *actualSize = read;
    }

    return OK;
}

Status WavClose(struct WavFile *w)
{
    if(nullptr == w)
        return BAD_PARAMETER;

    if(WAV_WRITE == w->dir)
    {   
        w->data->size = (w->fmt->bitsPerSample / 8) * w->samplesTotal;
        w->fact->samplesPerChannel = w->samplesTotal;
        w->header->size = 4 + 26 + 12 + 8 + (w->fmt->bitsPerSample / 8) * w->samplesTotal;

        rewind(w->f);
        fwrite(w->header, 1, (WAV_FLOAT == w->type) ? WAVE_FLOAT_HEADER_SIZE : WAVE_PCM_HEADER_SIZE, w->f);
        
        fflush(w->f);
    }

    fclose(w->f);
    free(w->header);
    free(w->pcm);
    free(w);
    return OK;
}

Status WavSeek(struct WavFile *w, size_t position)
{
    if(nullptr == w)
        return BAD_PARAMETER;
    if(WAV_READ != w->dir)
        return BAD_PARAMETER;

    if(fseek(w->f, w->dataPosition + position * (w->fmt->channels * w->fmt->bitsPerSample / 8), SEEK_SET))
    {
        if(ferror(w->f))
            return LIBC_ERROR;
    }
    return OK;
}

uint32_t WavGetSampleRate(const struct WavFile *w)
{
    if(nullptr == w)
        return 0;
    return w->fmt->sampleRate;
}

size_t WavGetTotalSamples(const struct WavFile *w)
{
    if(nullptr == w)
        return 0;
    return w->samplesTotal;
}