#include "rx_instance.h"
#include <stdlib.h>
#include "rdftx.h"
#include "config.h"
#include "map.h"
#include <inttypes.h>
#include "sigutils.h"
#include <stdio.h>
#include "rs.h"

static void RdftSoftToHard(const float *phase, DATA_TYPE *symbol, float *error)
{
    for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
    {
        float p = phase[sc] / RDFT_PHASE_STEP;
        symbol[sc] = roundf(p) + (RDFT_PHASE_COUNT / 2);
        error[sc] = p - (float)((int32_t)symbol[sc] - 4);
    }
}

static size_t EncodeInner(const DATA_TYPE *inner)
{
    size_t x = 0;
    size_t mul = 1;
    for(size_t i = 0; i < RDFT_INNER_BLOCK_SIZE; i++)
    {
        x += inner[(i >= (RDFT_INNER_BLOCK_SIZE / 2)) ? (i - RDFT_INNER_BLOCK_SIZE / 2) : (i + RDFT_INNER_BLOCK_SIZE / 2)] * mul;
        mul *= RDFT_PHASE_COUNT;
    }
    return x;
}

static DATA_TYPE ExtractOuter(const DATA_TYPE *inner)
{
    size_t encoded = EncodeInner(inner);

    size_t top = RDFT_OUTER_BLOCK_SIZE;
    size_t bottom = 0;
    size_t middle = (top + bottom) / 2;

    while(1)
    {
        if((top - 1) == bottom)
        {
            if(encoded == RdftInnerBaseSorted[top])
                return RdftInnerBaseSortedToOuter[top];
            else
                return RdftInnerBaseSortedToOuter[bottom];
        }
        if(encoded < RdftInnerBaseSorted[middle])
        {
            top = middle;
        }
        else if(encoded > RdftInnerBaseSorted[middle])
        {
            bottom = middle;
        }
        else //equal
        {
            return RdftInnerBaseSortedToOuter[middle];
        }
        middle = (top + bottom) / 2;
    }
}

static Status RdftDecodeFrame(struct RdftRx *rx, size_t frame)
{
    Status status = OK;
    CFecStatus rsStatus = CFEC_OK;
    const float samplesPerSymbol = (float)(rx->frame[frame + 1].position - rx->frame[frame].position) / (float)RDFT_SYMBOLS_PER_FRAME;
    const size_t samplesPerFrame = (float)RDFT_OUTER_BLOCK_SIZE * samplesPerSymbol + rx->frame[frame].spread;
    float *data = nullptr; //raw demodulated data
    DATA_TYPE *block = nullptr; //decoded data block
    size_t actualSamples = 0;

    data = malloc(samplesPerFrame * RDFT_SC_COUNT * sizeof(*data));
    if(nullptr == data)
    {
        status = NO_RESOURCES;
        goto leave;
    }

    block = malloc(RDFT_OUTER_BLOCK_SIZE * sizeof(*block));
    if(nullptr == block)
    {
        status = NO_RESOURCES;
        goto leave;
    }

    //demodulate whole frame (block)
    status = RdftSeekAndDemodulate(rx, samplesPerFrame, 
        rx->frame[frame].position + (size_t)((float)(RDFT_FRAME_SEQ_SYMBOLS - 1) * rx->samplesPerSymbol), 
        data, &actualSamples);
    if(OK != status)
        goto leave;
    else if(actualSamples < samplesPerFrame)
    {
        printf("End of file reached prematurely.\n");
        status = RX_FAILED;
        goto leave;
    }

    for(size_t i = 0; i < RDFT_OUTER_BLOCK_SIZE; i++)
    {
        float softSymbol[RDFT_SC_COUNT];
        DATA_TYPE hardSymbol[RDFT_SC_COUNT];
        float symbolError[RDFT_SC_COUNT];
        size_t fixed = 0;
        
        //obtain "soft" symbol (phase value) for each symbol
        //reverse subcarriers so that we have information symbols at the bottom
        for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
        {
            softSymbol[(sc >= (RDFT_SC_COUNT / 2)) ? (sc - RDFT_SC_COUNT / 2) : (sc + RDFT_SC_COUNT / 2)] = 
                data[(intptr_t)(sc * actualSamples) 
                    + (intptr_t)(((float)i + (1.f - RDFT_MOD_BETA_FACTOR)) * rx->samplesPerSymbol)
                    + rx->frame[frame].offset[sc]];
        }

        //calculate closest "hard" symbol and normalized error
        RdftSoftToHard(softSymbol, hardSymbol, symbolError);

        //Try to decode. There is a good chance that the RS decoder will handle this.
        rsStatus = RsDecode(rx->inner, hardSymbol, RDFT_INNER_DATA_SIZE, &fixed);
        if(OK == rsStatus)
        {
            if(0 != fixed)
            {
                rx->frame[frame].outerErrors++;
                rx->frame[frame].innerErrors += fixed;
            }
        }

        block[i] = ExtractOuter(hardSymbol);
    }

    /*
    Fix with the outer RS decoder. Use erasure positions determined from the previous step,
    so that more symbols can be fixed. If this fails, not much can be done.
    */
    rsStatus = RsDecode(rx->outer, block, RDFT_OUTER_DATA_SIZE[rx->mode], nullptr);
    if(CFEC_OK != rsStatus)
    {
        if(CFEC_UNCORRECTABLE == rsStatus)
        {
            printf("Block %"PRIu64" is uncorrectable - too many errors (%"PRIu64").\n",
                (uint64_t)frame, (uint64_t)rx->frame[frame].outerErrors);
            status = BLOCK_UNCORRECTABLE;
        }
        else
        {
            status = CFEC_ERROR;
        }
    }
    else
    {
        rx->frame[frame].success = true;
    }

    leave:
    free(data);
    free(block);
    return status;
}

Status RdftDecodeFrames(struct RdftRx *rx)
{
    Status status = OK;
    
    for(size_t i = 0; i < rx->frameCount; i++)
    {
        status = RdftDecodeFrame(rx, i);
        if(OK != status)
        {
            if((BLOCK_UNCORRECTABLE == status) && AllowPartialDecoding)
                continue;
            else
                return status;
        }
    }

    return status;
}

