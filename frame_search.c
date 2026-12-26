#include "rx_instance.h"
#include <stdlib.h>
#include "rdftx.h"
#include "config.h"
#include "map.h"
#include <inttypes.h>
#include "sigutils.h"
#include <stdio.h>
#include "modem.h"

constexpr size_t RDFT_FRAME_SEQ_SEARCH_WINDOW = 100; /**< Number of symbols over which to search for a frame sequence delimiter */
constexpr float RDFT_FRAME_SEQ_ADJ_RANGE = 2e-3f; /**< Frame sequence adjustment range in second - single sided */
constexpr float RDFT_FRAME_SEQ_NMSE_LIMIT = 0.1f; /**< Normalized mean square error limit (in %) for determining if a framing sequence is good enough */

static void RdftFindBestSubcarrier(struct RdftRx *rx)
{
    float spsWeights = 0.f;
    float spsWeighted = 0.f;

    float bestMse = 1e10f;
    size_t bestSc = 0;
    for(size_t i = 0; i < RDFT_SC_COUNT; i++)
    {
        float nmsePerSc = 0.f;
        float spsPerSc = 0.f;

        for(size_t k = 0; k < rx->frameCount; k++)
        {
            float weight = 0.5f * (rx->frame[k].nmse[i] + rx->frame[k + 1].nmse[i]);
            spsPerSc += weight * (float)(rx->frame[k + 1].offset[i] + rx->frame[k + 1].position
                - rx->frame[k].offset[i] - rx->frame[k].position) / (float)RDFT_SYMBOLS_PER_FRAME;
            nmsePerSc += weight;
        }

        if(nmsePerSc < bestMse)
        {
            bestMse = nmsePerSc;
            bestSc = i;
        }

        spsWeighted += spsPerSc;
        spsWeights += nmsePerSc;
    }

    rx->bestSc = bestSc;
    rx->samplesPerSymbol = spsWeighted / spsWeights;
}

static void RdftFindCommonOffsetAndSpread(struct RdftRx *rx)
{
    for(size_t i = 0; i < rx->frameCount + 1; i++)
    {
        intptr_t lowestOffset = INTPTR_MAX;
        intptr_t highestOffset = INTPTR_MIN;
        for(size_t k = 0; k < RDFT_SC_COUNT; k++)
        {
            if(rx->frame[i].offset[k] < lowestOffset)
                lowestOffset = rx->frame[i].offset[k];
            if(rx->frame[i].offset[k] > highestOffset)
                highestOffset = rx->frame[i].offset[k];
        }
        rx->frame[i].spread = highestOffset - lowestOffset;
        rx->frame[i].position += lowestOffset;
        for(size_t k = 0; k < RDFT_SC_COUNT; k++)
        {
            rx->frame[i].offset[k] -= lowestOffset;
        }
    }
}

static void RdftFindAndCorrectOffsets(struct RdftRx *rx)
{
    float A = 0.f;
    float B = 0.f;
    float x[RDFT_SC_COUNT];
    float y[RDFT_SC_COUNT];
    size_t n = 0;

    /*
    Get "good enough" subcarriers per each framing sequence.
    If there are at least 2, find the linear fit for offsets. Average the linear fit coefficients
    over all framing sequences. Then, calculate the offsets for "not good enough" subcarriers.
    */
    for(size_t i = 0; i < rx->frameCount + 1; i++)
    {
        size_t goodOnes = 0;
        for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
        {
            if(rx->frame[i].goodEnough[sc])
            {
                x[goodOnes] = (float)sc;
                y[goodOnes] = (float)rx->frame[i].offset[sc];
                ++goodOnes;
            }

            if(goodOnes >= 2)
            {
                float a, b;
                FindLinearFit(x, y, goodOnes, &a, &b);
                A += a;
                B += b;
                ++n;
            }
        }
    }

    A /= (float)n;
    B /= (float)n;

    //limit the maximum slope, so that the spread won't exceed, say, 2 symbol times
    if(A * (float)(RDFT_SC_COUNT - 1) > (2.f * (float)rx->sampleRate / RDFT_BAUD_RATE))
    {
        A = 2.f * (float)rx->sampleRate / RDFT_BAUD_RATE / (float)(RDFT_SC_COUNT - 1);
    }

    for(size_t i = 0; i < rx->frameCount + 1; i++)
    {
        for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
        {
            if(!rx->frame[i].goodEnough[sc])
            {
                rx->frame[i].offset[sc] = (intptr_t)roundf(A * (float)sc + B);
            }
        }
    }
}

static void RdftPrintFramingSearchYield(const struct RdftRx *rx)
{
    printf(STAGE_DELIMITER);
    printf("Results of the framing sequence search:\n"
        "Seq #\tPosition\tTime (ms)\tPer-subcarrier NMSE (offset)\t(* = good framing sequence)\n");
    for(size_t i = 0; i < rx->frameCount + 1; i++)
    {
        printf("%"PRIu64"\t%-8"PRIu64"\t%-9"PRIu64"\t", (uint64_t)(i + 1), (uint64_t)rx->frame[i].position,
            (uint64_t)((float)rx->frame[i].position * 1000.f / (float)rx->sampleRate));
        for(size_t k = 0; k < RDFT_SC_COUNT; k++)
            printf("%.3f (%"PRId64")%c ", (double)rx->frame[i].nmse[k], (int64_t)(rx->frame[i].offset[k]),
            rx->frame[i].goodEnough[k] ? '*' : ' ');
        printf("\n");
    }
    printf("Samples per symbol refined to %.5f. Best subcarrier = %"PRIu64".\n", (double)rx->samplesPerSymbol,
        (uint64_t)(rx->bestSc + 1));
    printf(STAGE_DELIMITER);
}

Status RdftFindFraming(struct RdftRx *rx)
{
    Status status = OK;
    //number of frames (blocks)
    rx->frameCount = (size_t)((float)(rx->trailer.position - rx->leader.position) 
        / (rx->samplesPerSymbol * RDFT_SYMBOLS_PER_FRAME));
    size_t position = rx->leader.position + rx->fineDftSize / 2 
        + RDFT_MODE_ID_PAIR_COUNT * 2 * rx->samplesPerSymbol; //sample position
    size_t actualSize = 0; //number of samples actually read
    float *data = nullptr; //demodulated symbols
    const size_t windowSize = (size_t)roundf((float)RDFT_FRAME_SEQ_SEARCH_WINDOW * rx->samplesPerSymbol); //search window size
    const size_t adjRange = (size_t)roundf((float)rx->sampleRate * RDFT_FRAME_SEQ_ADJ_RANGE); //single-sided adjustment range in samples

    data = malloc(sizeof(*data) * windowSize * RDFT_SC_COUNT);
    if(nullptr == data)
        return NO_RESOURCES;

    rx->frame = calloc((rx->frameCount + 1), sizeof(*rx->frame));
    if(nullptr == rx->frame)
        return NO_RESOURCES;

    if(DebugLevel >= 1)
    {
        printf("Expecting %"PRIu64" blocks.\n", (uint64_t)rx->frameCount);
        printf("Searching for frame sequence delimiters...\n");
    }
    
    /*
    Stage 1:
    Perform search of all frame sequence delimiters on all subcarriers.
    The expected demodulated phase shift table ("mask") is shifted in each step,
    so that the timing gets recovered already quite precisely.
    
    Here, the MSE is calculated for a combination of each subcarrier and each frame delimiter,
    with the mask being shifted in a loop. Then, the best MSE and mask offset is stored for each
    combination. The original RDFT code basically find only the best per-subcarrier offset
    for all frame sequences, so there is an additional step where the "clocks-per-block" parameter
    is sweeped. Here, because we already have offsets for all frame sequences, the clocks-per-symbol parameter
    might be obtained directly.
    */
    for(size_t i = 0; i < (rx->frameCount + 1); i++)
    {
        status = RdftSeekAndDemodulate(rx, windowSize, position, data, &actualSize);
        if(OK != status)
            goto leave;

        if(actualSize < rx->frameSeq.size)
        {
            printf("End of file reached before frame sequence delimiter #%"PRIu64" was found.\n", (uint64_t)i);
            status = RX_FAILED;
            goto leave;
        }

        rx->frame[i].position = position;

        for(size_t k = 0; k < (actualSize - rx->frameSeq.size); k++)
        {
            for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
            {
                float nmse = 0.f; //frame sequence delimiter mean squared error
                
                /*
                Compare demodulated signal to the mask by the MSE.
                This is more correct than cross correlation, because the correlation does not really care
                for scaling. Here the scaling is important, because the sample values represent actual phase shifts
                in radians.
                */
                nmse = MeanSquaredError(&data[sc * actualSize + k], rx->frameSeq.mask, rx->frameSeq.size, true);
                if((nmse < rx->frame[i].nmse[sc]) || (0 == k))
                {
                    rx->frame[i].nmse[sc] = nmse;
                    rx->frame[i].offset[sc] = k;
                    if(rx->frame[i].nmse[sc] <= RDFT_FRAME_SEQ_NMSE_LIMIT)
                        rx->frame[i].goodEnough[sc] = true;
                    else
                        rx->frame[i].goodEnough[sc] = false;
                }
            }
        }

        position += (size_t)(rx->samplesPerSymbol * (float)RDFT_SYMBOLS_PER_FRAME);
    }

    /*
    Get common offset part so that we can maximize "position" and minimize "offset".
    Also, calculate offset spread.
    */
    RdftFindCommonOffsetAndSpread(rx);

    /*
    Find best subcarrier and refine samples per symbols based on best offsets.
    */
    RdftFindBestSubcarrier(rx);

    if(DebugLevel >= 1)
        RdftPrintFramingSearchYield(rx);

    /*
    Stage 2 - refine frame sequence positions and obtain additional parameters
    */

    if(DebugLevel >= 1)
    {
        printf("Refining frame positions...\n");
    }
    
    /*
    While the initial search uses MSE for frame sequence matching, here we may want to use a cross correlation.
    Cross correlation does not care about scaling/offset, so it might be good for adjusting the timing.
    However, because of that, the correlation itself is not a good metric of framing sequence quality.
    That's why the MSE is calculated again and it is used then for detecting whether a framing sequence is
    good enough.
    TODO: This is not tested well, I'm not sure if correlation is beneficial here.
    */

    for(size_t i = 0; i < (rx->frameCount + 1); i++)
    {
        /*
        Demodulate samples over the entire frame sequence positions spread, and the double-sided adjustment range.
        */
        const size_t size = rx->frameSeq.size + 2 * adjRange + 1 + rx->frame[i].spread;
        status = RdftSeekAndDemodulate(rx, size, rx->frame[i].position - adjRange,
            data, &actualSize);
        if(OK != status)
        {
            goto leave;
        }

        if(actualSize < size)
        {
            printf("End of file reached prematurely.\n");
            status = RX_FAILED;
            goto leave;
        }

        for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
        {
            size_t best = 0;
            CrossCorrelation(&data[(intptr_t)(sc * actualSize) + rx->frame[i].offset[sc]], 
                rx->frameSeq.mask, rx->frameSeq.size, 2 * adjRange + 1, &best);
            rx->frame[i].offset[sc] += ((intptr_t)best - (intptr_t)adjRange);
            rx->frame[i].nmse[sc] = 
                MeanSquaredError(&data[(intptr_t)(sc * actualSize) + rx->frame[i].offset[sc] + adjRange],
                rx->frameSeq.mask, rx->frameSeq.size, true);
            rx->frame[i].avg[sc] = AverageAndStandardDeviation(
                &data[(intptr_t)(sc * actualSize) + rx->frame[i].offset[sc] + adjRange], 
                rx->frameSeq.size, nullptr);
            if(rx->frame[i].nmse[sc] <= RDFT_FRAME_SEQ_NMSE_LIMIT)
                rx->frame[i].goodEnough[sc] = true;
            else
                rx->frame[i].goodEnough[sc] = false;
        }
    }

    /*
    Similarly, minimize offsets, find the best subcarrier, and update samples per symbol.
    */
    RdftFindCommonOffsetAndSpread(rx);
    RdftFindBestSubcarrier(rx);

    /*
    Obtain offset equation using "good enough" subcarriers and update "not good enough" subcarriers.
    */
    RdftFindAndCorrectOffsets(rx);
    //minimize offsets again
    RdftFindCommonOffsetAndSpread(rx);

    if(DebugLevel >= 1)
        RdftPrintFramingSearchYield(rx);

    leave:

    if(OK != status)
        free(rx->frame);
    free(data);

    return status;
}

Status RdftPrepareFrameSearch(struct RdftRx *rx)
{
    size_t samplesPerSymbol = (float)rx->sampleRate / RDFT_BAUD_RATE;
    float *s = calloc(RDFT_FRAME_SEQ_SYMBOLS * samplesPerSymbol, sizeof(*s));

    if(nullptr == s)
        return NO_RESOURCES;

    //Obtain symbol shaping table for each frame sequence symbol
    for(size_t i = 0; i < RDFT_FRAME_SEQ_SYMBOLS; i++)
    {
        RdftGetModShapingTable(samplesPerSymbol, RdftFrameSymbol[i][0], &s[i * samplesPerSymbol]);
    }

    //The modulator accumulates the phase, so here we do the same.
    //Don't wrap phase around +-2*pi, so we won't need to unwrap it.
    for(size_t i = 1; i < (RDFT_FRAME_SEQ_SYMBOLS * samplesPerSymbol); i++)
    {
        s[i] += s[i - 1];
    }

    //Do the differential decoding with one symbol time spacing
    for(size_t i = 0; i < ((RDFT_FRAME_SEQ_SYMBOLS - 1) * samplesPerSymbol); i++)
    {
        rx->frameSeq.mask[i] = s[i + samplesPerSymbol] - s[i];
    }

    rx->frameSeq.avg = AverageAndStandardDeviation(rx->frameSeq.mask, rx->frameSeq.size, nullptr);

    free(s);
    return OK;
}
