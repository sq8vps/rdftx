#include "wav.h"
#include "modem.h"
#include "config.h"
#include "cfec/rs.h"
#include "map.h"
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <inttypes.h>

constexpr float RDFT_L3C_FREQUENCIES[10] = {690.f, 779.f, 881.f, 994.f, 1153.f, 1270.f, 1436.f, 1618.f, 1831.f, 2070.f};
constexpr float RDFT_T3C_FREQUENCIES[10] = {680.f, 925.f, 1110.f, 1332.f, 1500.f, 1651.f, 1781.f, 1895.f, 2000.f, 2090.f};
constexpr float RDFT_L3C_T3C_DURATION = 0.60517006802f; 

static Status RdftEncodeInner(struct CFecRS *rs, const size_t in[RDFT_INNER_DATA_SIZE], size_t out[RDFT_INNER_BLOCK_SIZE])
{
    DATA_TYPE d[RDFT_INNER_BLOCK_SIZE] = {0};
    for(size_t i = 0; i < 4; i++)
    {
        d[i] = in[i];
    }
    if(CFEC_OK != RsEncode(rs, d, RDFT_INNER_DATA_SIZE))
        return CFEC_ERROR;
    /*
    bin2sym.c in the original apparently puts the information symbols in the upper half of the subcarriers,
    which is the inverse of how RsEncode() works here. Need to swap them.
    */
    for(size_t i = 0; i < RDFT_INNER_BLOCK_SIZE / 2; i++)
    {
        out[i + RDFT_INNER_BLOCK_SIZE / 2] = d[i];
        out[i] = d[i + RDFT_INNER_BLOCK_SIZE / 2];
    }
    return OK;
}

Status RdftEncode(const char *inFile, uint32_t sampleRate, enum RdftRedundancy redundancy, bool skipL3cT3c, 
    enum WavType outType, const char *outFile)
{
    Status status = OK;
    FILE *f = nullptr; //file handle
    uint8_t *buffer = nullptr; //file read buffer
    size_t fileSize = 0; //file size
    FILE *tmp = nullptr; //temporary float file handle
    struct WavFile *wav = nullptr; //Wave file output handle
    struct RdftModem *mod = nullptr; //RDFT modulator handle
    struct CFecRS *rsOuter = nullptr, *rsInner = nullptr; //Outer and inner RS encoders
    DATA_TYPE *block = nullptr; //code block buffer
    size_t index = 0; //code block index
    float *samples = nullptr; //sample buffer
    size_t sampleIndex = 0; //sample buffer index
    size_t totalSamples = 0; //total number of samples
    size_t modeId[2][RDFT_SC_COUNT] = {0}; //encoded mode ID buffer
    const char *fileName = nullptr; //file name pointer
    size_t fileNameSize = 0; //file name size
    size_t symbols[RDFT_SC_COUNT] = {0}; //vector of encoded data symbols to be modulated
    float sum = 0.f; //sum of samples
    float sum2 = 0.f; //sum of square of samples
    size_t delay = 0; //internal modulator delay
    size_t samplesPerSymbol = 0; //output samples per symbol
    size_t dropped = 0; //number of dropped sampled required to overcome modulator delay

    if(redundancy > RDFT_REDUNDANCY_40)
        return BAD_PARAMETER;
    
    fileName = strrchr(inFile, '/');
    if(nullptr == fileName)
    {
        fileName = strrchr(inFile, '\\');
        if(nullptr == fileName)
            fileName = inFile;
    }

    printf("Input file path is %s, file name is %s.\n", inFile, fileName);
    printf("Output file path is %s.\n", outFile);
    printf("Generating %s samples at %"PRIu32" Hz.\n", (WAV_FLOAT == outType) ? "32-bit float" : "16-bit PCM", sampleRate);

    fileNameSize = strlen(fileName);
    if(fileNameSize > RDFT_MAX_FILE_NAME_LENGTH)
    {
        fileNameSize = RDFT_MAX_FILE_NAME_LENGTH;
        printf("File name length exceeds %"PRIuPTR" and was limited.", (uintptr_t)fileNameSize);
    }

    f = fopen(inFile, "rb");
    if(nullptr == f)
    {
        printf("Error: cannot open %s.\n", inFile);
        return LIBC_ERROR;
    }

    fseek(f, 0, SEEK_END);
    fileSize = ftell(f);
    rewind(f);

    if(0 == fileSize)
    {
        printf("Error: input file is empty.\n");
        status = BAD_PARAMETER;
        goto leave;
    }

    printf("File size is %"PRIuPTR" bytes.\n", (uintptr_t)fileSize);

    block = calloc(RDFT_OUTER_BLOCK_SIZE, sizeof(*block));
    if(nullptr == block)
        return NO_RESOURCES;

    samples = calloc(SAMPLE_BUFFER_SIZE, sizeof(*samples));
    if(nullptr == samples)
    {
        status = NO_RESOURCES;
        goto leave;
    }

    buffer = malloc(RDFT_OUTER_DATA_SIZE[redundancy] * sizeof(*buffer));
    if(nullptr == buffer)
    {
        status = NO_RESOURCES;
        goto leave;
    }

    tmp = tmpfile();
    if(nullptr == tmp)
    {
        status = LIBC_ERROR;
        goto leave;
    }

    status = WavOpen((nullptr != outFile) ? outFile : DEFAULT_OUTPUT_NAME, WAV_WRITE, outType, sampleRate, &wav);
    if(OK != status)
        goto leave;

    status = RdftModemInit(sampleRate, 1.f, 0.f, 0.f, &mod);
    if(OK != status)
        goto leave;

    delay = RdftModemDelay(mod, true);
    samplesPerSymbol = RdftModemSamplesPerSymbol(mod);

    if(CFEC_OK != RsInit(RDFT_OUTER_BLOCK_SIZE, RDFT_OUTER_BLOCK_SIZE - RDFT_OUTER_DATA_SIZE[redundancy], 
        RDFT_OUTER_FCR, RDFT_OUTER_PRIMITIVE, &rsOuter))
    {
        status = CFEC_ERROR;
        goto leave;
    }

    if(CFEC_OK != RsInit(RDFT_INNER_BLOCK_SIZE, RDFT_INNER_BLOCK_SIZE - RDFT_INNER_DATA_SIZE, RDFT_INNER_FCR, 
        RDFT_INNER_PRIMITIVE, &rsInner))
    {
        status = CFEC_ERROR;
        goto leave;
    }

    if(!skipL3cT3c)
    {
        //write "start recording" leader
        for(float t = 0.f; t < RDFT_L3C_T3C_DURATION; t += (1.f / (float)sampleRate))
        {
            samples[sampleIndex] = 0.f;
            for(size_t k = 0; k < sizeof(RDFT_L3C_FREQUENCIES) / sizeof(RDFT_L3C_FREQUENCIES[0]); k++)
            {
                samples[sampleIndex] += cosf(fmodf(F_2PI * RDFT_L3C_FREQUENCIES[k] * t, F_2PI));
            }
            samples[sampleIndex] *= 2.f / (float)(sizeof(RDFT_L3C_FREQUENCIES) / sizeof(RDFT_L3C_FREQUENCIES[0]));
            if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
            {
                if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
                {
                    status = LIBC_ERROR;
                    goto leave;
                }
                totalSamples += SAMPLE_BUFFER_SIZE;
                sampleIndex = 0;
            }
        }
    }

    //write leader symbols, which are not coded
    for(size_t i = 0; i < RDFT_LEADER_LENGTH; /* increment only after full symbol has been transmitted*/ )
    {
        if(RdftModulate(mod, RdftLeaderSymbol, &samples[sampleIndex]))
            ++i;

        if(dropped++ > delay)
        {
            sum += samples[sampleIndex];
            sum2 += (samples[sampleIndex] * samples[sampleIndex]);

            if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
            {
                if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
                {
                    status = LIBC_ERROR;
                    goto leave;
                }
                totalSamples += SAMPLE_BUFFER_SIZE;
                sampleIndex = 0;
            }
        }
    }

    //encode mode ID and modulate
    status = RdftEncodeInner(rsInner, RdftIdSymbol[redundancy][0], modeId[0]);
    if(OK != status)
        goto leave;
    status = RdftEncodeInner(rsInner, RdftIdSymbol[redundancy][1], modeId[1]);
    if(OK != status)
        goto leave;
    
    for(size_t i = 0; i < RDFT_MODE_ID_PAIR_COUNT; i++)
    {
        for(size_t k = 0; k < sizeof(modeId) / sizeof(modeId[0]); /* increment only after full symbol has been transmitted*/ )
        {
            if(RdftModulate(mod, modeId[k], &samples[sampleIndex]))
                ++k;

            sum += samples[sampleIndex];
            sum2 += (samples[sampleIndex] * samples[sampleIndex]);

            if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
            {
                if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
                {
                    status = LIBC_ERROR;
                    goto leave;
                }
                totalSamples += SAMPLE_BUFFER_SIZE;
                sampleIndex = 0;
            }
        }
    }

    //write frame delimiter (not coded)
    for(size_t i = 0; i < sizeof(RdftFrameSymbol) / sizeof(RdftFrameSymbol[0]); /* increment only after full symbol has been transmitted*/ )
    {
        if(RdftModulate(mod, RdftFrameSymbol[i], &samples[sampleIndex]))
            ++i;

        sum += samples[sampleIndex];
        sum2 += (samples[sampleIndex] * samples[sampleIndex]);

        if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
        {
            if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
            {
                status = LIBC_ERROR;
                goto leave;
            }
            totalSamples += SAMPLE_BUFFER_SIZE;
            sampleIndex = 0;
        }
    }

    //start with the normal outer-encoded block
    //SOH, file name size, file size, file name, SOD, and then the data
    block[index++] = RdftStartOfHeader;
    block[index++] = fileNameSize;
    block[index++] = fileSize & 0xFF;
    block[index++] = (fileSize >> 8) & 0xFF;
    for(size_t i = 0; i < fileNameSize; i++)
        block[index++] = fileName[i];
    block[index++] = RdftStartOfData;

    while(0 != fileSize)
    {
        size_t bytes = fread(buffer, 1, RDFT_OUTER_DATA_SIZE[redundancy] - index, f);
        for(size_t i = 0; i < bytes; i++)
            block[index++] = buffer[i];

        fileSize -= bytes;
        if((0 == fileSize) && (RDFT_OUTER_DATA_SIZE[redundancy] != index))
        {
            for(; index < RDFT_OUTER_DATA_SIZE[redundancy]; index++)
                block[index] = RdftFiller;
        }

        if(RDFT_OUTER_DATA_SIZE[redundancy] == index)
        {
            if(CFEC_OK != RsEncode(rsOuter, block, RDFT_OUTER_DATA_SIZE[redundancy]))
            {
                status = CFEC_ERROR;
                goto leave;
            }

            for(size_t i = 0; i < RDFT_OUTER_BLOCK_SIZE; i++)
            {
                status = RdftEncodeInner(rsInner, RdftOuterToSymbol[block[i]], symbols);
                if(OK != status)
                    goto leave;

                while(1)
                {
                    bool finish = RdftModulate(mod, symbols, &samples[sampleIndex]);
                    sum += samples[sampleIndex];
                    sum2 += (samples[sampleIndex] * samples[sampleIndex]);

                    if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
                    {
                        if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
                        {
                            status = LIBC_ERROR;
                            goto leave;
                        }
                        totalSamples += SAMPLE_BUFFER_SIZE;
                        sampleIndex = 0;
                    }

                    if(finish)
                        break;
                }
            }

            //write frame delimiter (not coded)
            for(size_t i = 0; i < sizeof(RdftFrameSymbol) / sizeof(RdftFrameSymbol[0]); /* increment only after full symbol has been transmitted*/ )
            {
                if(RdftModulate(mod, RdftFrameSymbol[i], &samples[sampleIndex]))
                    ++i;

                sum += samples[sampleIndex];
                sum2 += (samples[sampleIndex] * samples[sampleIndex]);

                if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
                {
                    if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
                    {
                        status = LIBC_ERROR;
                        goto leave;
                    }
                    totalSamples += SAMPLE_BUFFER_SIZE;
                    sampleIndex = 0;
                }
            }

            index = 0;
        }
    }

    //write mode ID symbols again
    for(size_t i = 0; i < RDFT_MODE_ID_PAIR_COUNT; i++)
    {
        for(size_t k = 0; k < sizeof(modeId) / sizeof(modeId[0]); /* increment only after full symbol has been transmitted*/ )
        {
            if(RdftModulate(mod, modeId[k], &samples[sampleIndex]))
                ++k;

            sum += samples[sampleIndex];
            sum2 += (samples[sampleIndex] * samples[sampleIndex]);

            if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
            {
                if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
                {
                    status = LIBC_ERROR;
                    goto leave;
                }
                totalSamples += SAMPLE_BUFFER_SIZE;
                sampleIndex = 0;
            }
        }
    }

    //write trailer symbols, which are not coded
    //include modulator delay so we don't lose the symbols that are still being processed
    for(size_t i = 0; i < RDFT_TRAILER_LENGTH + (size_t)ceilf((float)delay / (float)samplesPerSymbol); /* increment only after full symbol has been transmitted*/ )
    {
        if(RdftModulate(mod, RdftLeaderSymbol, &samples[sampleIndex]))
            ++i;

        sum += samples[sampleIndex];
        sum2 += (samples[sampleIndex] * samples[sampleIndex]);

        if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
        {
            if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
            {
                status = LIBC_ERROR;
                goto leave;
            }
            totalSamples += SAMPLE_BUFFER_SIZE;
            sampleIndex = 0;
        }
    }

    //write all the delayed samples
    while(1)
    {
        bool leave = RdftFinishModulation(mod, &samples[sampleIndex]);
        sum += samples[sampleIndex];
        sum2 += (samples[sampleIndex] * samples[sampleIndex]);
        if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
        {
            if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
            {
                status = LIBC_ERROR;
                goto leave;
            }
            totalSamples += SAMPLE_BUFFER_SIZE;
            sampleIndex = 0;
        }

        if(leave)
            break;
    }

    if(!skipL3cT3c)
    {
        //write "stop recording" trailer
        for(float t = 0.f; t < RDFT_L3C_T3C_DURATION; t += (1.f / (float)sampleRate))
        {
            samples[sampleIndex] = 0.f;
            for(size_t k = 0; k < sizeof(RDFT_T3C_FREQUENCIES) / sizeof(RDFT_T3C_FREQUENCIES[0]); k++)
            {
                samples[sampleIndex] += cosf(fmodf(F_2PI * RDFT_T3C_FREQUENCIES[k] * t, F_2PI));
            }
            samples[sampleIndex] *= 2.f / (float)(sizeof(RDFT_T3C_FREQUENCIES) / sizeof(RDFT_T3C_FREQUENCIES[0]));
            if(SAMPLE_BUFFER_SIZE == ++sampleIndex)
            {
                if(SAMPLE_BUFFER_SIZE != fwrite(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp))
                {
                    status = LIBC_ERROR;
                    goto leave;
                }
                totalSamples += SAMPLE_BUFFER_SIZE;
                sampleIndex = 0;
            }
        }
    }

    if(0 != sampleIndex)
    {
        if(sampleIndex != fwrite(samples, sizeof(*samples), sampleIndex, tmp))
        {
            status = LIBC_ERROR;
            goto leave;
        }
        totalSamples += sampleIndex;
    }

    printf("Produced %"PRIuPTR" samples.\n", totalSamples);

    float mean = sum / (float)totalSamples; //mean sample value
    float clipping = 2.17f * sqrtf(sum2 / (float)totalSamples - mean * mean); //clipping factor from standard deviation
    float gain = 0.5f / clipping; //gain to make signal half full scale, as in original RDFT
    size_t samplesRead = 0; //samples read from the temporary file

    printf("Clipping factor is %f.\n", (double)clipping);
    
    rewind(tmp);

    do
    {
        samplesRead = fread(samples, sizeof(*samples), SAMPLE_BUFFER_SIZE, tmp);
        if(0 != ferror(tmp))
        {
            status = LIBC_ERROR;
            goto leave;
        }

        for(size_t i = 0; i < samplesRead; i++)
        {
            if(samples[i] > clipping)
                samples[i] = clipping;
            else if(samples[i] < -clipping)
                samples[i] = -clipping;

            samples[i] *= gain;
        }

        status = WavWrite(wav, samples, samplesRead);
        if(OK != status)
            goto leave;
    }
    while(samplesRead == SAMPLE_BUFFER_SIZE);

leave:
    free(block);
    free(samples);
    free(buffer);
    WavClose(wav);
    fclose(f);
    fclose(tmp);
    RdftModemDestroy(mod);

    printf("RDFT modulation done.\n");
    return status;
}