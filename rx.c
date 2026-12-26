#include "rx.h"
#include "wav.h"
#include <stdio.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "map.h"
#include "modem.h"
#include "sigutils.h"
#include "rx_instance.h"
#include "rs.h"

constexpr float RDFT_COARSE_DFT_RESOLUTION = 20.f; /**< Coarse DFT resolution in Hz */
constexpr float RDFT_FINE_DFT_RESOLUTION = 5.f; /**< Fine DFT resolution in Hz */

Status RdftPrepareLeaderTrailerSearch(struct RdftRx *rx);
Status RdftFindLeader(struct RdftRx *rx);
Status RdftFindTrailer(struct RdftRx *rx);

Status RdftPrepareFrameSearch(struct RdftRx *rx);
Status RdftFindFraming(struct RdftRx *rx);

Status RdftDecodeFrames(struct RdftRx *rx);

Status RdftSeekAndDemodulate(struct RdftRx *rx, size_t count, size_t position, float *output, size_t *actualCount)
{
    /*
    The thing with the decoding is that when "position" is provided, we want to output the demodulated data
    corresponding directly to "position". But, firstly, the demodulator introduces a constant processing delay,
    and, secondly, the differential decoder needs an additional preceding symbol.

    This way, we feed the demodulator with:
    a. 1 symbol starting at "position" - 1 symbol time
    b. "count" symbols starting at "position"
    c. "RdftModemDelay()" symbols starting at "position" + "count"
    */
    Status status = OK;
    const size_t delay = rx->samplesPerSymbol;
    const bool boot = (RDFT_DEMOD_CONTINUE != position);
    const size_t surplus = boot ? (RdftModemDelay(rx->dem, false) + rx->samplesPerSymbol) : 0;
    const size_t total = count + surplus;
    const size_t zeroPadFront = (boot && (position < rx->samplesPerSymbol)) ? (rx->samplesPerSymbol - position) : 0;
    size_t zeroPadBack = 0;
    float *delayed = nullptr;
    size_t index = 0;

    if(boot)
    {
        rx->demodPosition = position;

        if(zeroPadFront)
            memset(rx->samples, 0, zeroPadFront * sizeof(*rx->samples));

        status = WavSeek(rx->wav, zeroPadFront ? 0 : (position - rx->samplesPerSymbol));
        if(OK != status)
            return status;
    }

    if((rx->demodPosition + total - zeroPadFront) > rx->totalSamples)
    {
        zeroPadBack = rx->demodPosition + total - rx->totalSamples - zeroPadFront;
    }

    status = WavRead(rx->wav, &rx->samples[zeroPadFront], total - zeroPadBack - zeroPadFront, actualCount);
    if(OK != status)
    {
        *actualCount = 0;
        return status;
    }
    else if(*actualCount != (total - zeroPadBack - zeroPadFront)) //this should never happen, as we care for the zero padding
    {
        *actualCount = 0;
        return RX_FAILED; 
    }

    *actualCount -= surplus;

    if(zeroPadBack)
    {
        memset(&rx->samples[total - zeroPadBack], 0, zeroPadBack * sizeof(*rx->samples));
    }

    while(1)
    {
        for(size_t i = 0; i < rx->demodBufferSize / RDFT_SC_COUNT; i++)
        {
            if(index == total)
            {
                memmove(rx->demodBuffer[0], &rx->demodBuffer[1][rx->demodBufferSize - i * RDFT_SC_COUNT], 
                    (rx->demodBufferSize - i * RDFT_SC_COUNT) * sizeof(rx->demodBuffer[1][0]));
                memcpy(&rx->demodBuffer[0][rx->demodBufferSize - i * RDFT_SC_COUNT], rx->demodBuffer[1],
                    i * RDFT_SC_COUNT * sizeof(rx->demodBuffer[1][0]));

                goto leave;
            }

            RdftDemodulate(rx->dem, rx->samples[index], &rx->demodBuffer[1][i * RDFT_SC_COUNT]);
            //obtain pointer to the symbols delayed by one symbol time, might be in our buffer or in the delay buffer
            if(i >= delay)
                delayed = &rx->demodBuffer[1][(i - delay) * RDFT_SC_COUNT];
            else
                delayed = &rx->demodBuffer[0][rx->demodBufferSize - (delay - i) * RDFT_SC_COUNT];

            if(index >= surplus)
            {
                for(size_t k = 0; k < RDFT_SC_COUNT; k++)
                {
                    float s = rx->demodBuffer[1][i * RDFT_SC_COUNT + k];

                    //do the differential encoding and limit the resulting phase from -pi to +pi
                    s -= delayed[k];
                    if(s < -F_PI)
                        s += F_2PI;
                    else if(s > F_PI)
                        s -= F_2PI;

                    output[k * (*actualCount) + (index - surplus)] = s;
                }
            }

            ++index;
        }

        //entire buffer processed, now need to update the delayed buffer
        memcpy(rx->demodBuffer[0], rx->demodBuffer[1], rx->demodBufferSize * sizeof(rx->demodBuffer[0][0]));

        if(index == total)
            break;
    }

leave:
    return OK;
}

static Status RdftDetermineMode(struct RdftRx *rx)
{
    /*
    Determine the mode by finding the mode ID with the smallest distance.
    RS decoding is not used here.
    */
    Status status = OK;
    const size_t biggestSpread = (rx->frame[0].spread > rx->frame[rx->frameCount].spread) ? rx->frame[0].spread : rx->frame[rx->frameCount].spread;
    const size_t sampleCount = (size_t)(rx->samplesPerSymbol * (float)RDFT_MODE_ID_PAIR_COUNT * 2.f); //number of samples to read
    size_t actualSize = 0; //samples actually read
    float symbol[2][RDFT_MODE_ID_PAIR_COUNT][2][RDFT_SC_COUNT]; //soft decoded symbols - 2 sets, 3 pairs, 2 elements in pair, 8 subcarriers
    float ideal[RDFT_REDUNDANCY_MODES][2][RDFT_SC_COUNT]; //ideal encoded symbol values
    float distance[RDFT_REDUNDANCY_MODES]; //total distance between each ideal mode ID and the received mode ID
    float *data = malloc((sampleCount + biggestSpread) * RDFT_SC_COUNT * sizeof(*data));
    if(nullptr == data)
        return NO_RESOURCES;

    /*
    Demodulate mode ID symbols first - obtain soft symbols
    */
    for(size_t pass = 0; pass < 2; pass++)
    {
        //extremely unlikely
        if(((0 == pass) && (rx->frame[0].position < sampleCount))
            || ((0 != pass) && ((rx->totalSamples - rx->frame[rx->frameCount].position) < (RDFT_FRAME_SEQ_SYMBOLS * rx->samplesPerSymbol))))
        {
            status = RX_FAILED;
            goto leave;
        }

        status = RdftSeekAndDemodulate(rx, sampleCount + biggestSpread, 
            (0 == pass) ? (rx->frame[0].position - rx->samplesPerSymbol - sampleCount) : (rx->frame[rx->frameCount].position
            + (RDFT_FRAME_SEQ_SYMBOLS - 1) * rx->samplesPerSymbol), data, &actualSize);
        if(OK != status)
            goto leave;
        else if(actualSize < (sampleCount + biggestSpread))
        {
            printf("End of file reached prematurely.\n");
            status = RX_FAILED;
            goto leave;
        }

        for(size_t pair = 0; pair < RDFT_MODE_ID_PAIR_COUNT; pair++)
        {
            for(size_t element = 0; element < 2; element++)
            {
                for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
                {
                    symbol[pass][pair][element][sc] = 
                        data[(intptr_t)(sc * actualSize) 
                            + (intptr_t)(((float)(2 * pair) + (float)element + (1.f - RDFT_MOD_BETA_FACTOR)) * rx->samplesPerSymbol)
                            + rx->frame[(0 == pass) ? 0 : rx->frameCount].offset[sc]];
                }
            }
        }
    }

    /*
    Obtain ideal soft symbol values for all modes
    */
    for(size_t mode = 0; mode < RDFT_REDUNDANCY_MODES; mode++)
    {
        for(size_t element = 0; element < 2; element++)
        {
            /*
            Copy and encode ID
            */
            DATA_TYPE sym[RDFT_SC_COUNT];
            for(size_t k = 0; k < RDFT_INNER_DATA_SIZE; k++)
            {
                sym[k] = RdftIdSymbol[mode][element][k];
            }
            RsEncode(rx->inner, sym, RDFT_INNER_DATA_SIZE);
            /*
            Calculate phases for the ID
            */
            for(size_t k = 0; k < RDFT_SC_COUNT; k++)
            {
                //information subcarriers are 4-8 and redundancy subcarriers are 0-4 in on-air signal
                ideal[mode][element][(k >= (RDFT_SC_COUNT / 2)) ? (k - RDFT_SC_COUNT / 2) : (k + RDFT_SC_COUNT / 2)] = 
                    ((float)sym[k] - (float)(RDFT_PHASE_COUNT / 2)) * RDFT_PHASE_STEP;
            }
        }
    }

    /*
    Calculate lowest distance for each mode.
    Treat each element in pair as a separate vector and then sum the distances.
    Then, select the lowest distance from all 6 pairs.
    */
    for(size_t mode = 0; mode < RDFT_REDUNDANCY_MODES; mode++)
    {
        float passDist[2] = {10e3f, 10e3f};
        for(size_t pass = 0; pass < 2; pass++)
        {
            float pairDist[RDFT_MODE_ID_PAIR_COUNT];
            for(size_t pair = 0; pair < RDFT_MODE_ID_PAIR_COUNT; pair++)
            {
                float dist[2] = {0.f, 0.f}; //distance of each element in given pair
                for(size_t element = 0; element < 2; element++)
                {
                    for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
                    {
                        dist[element] += 
                            (symbol[pass][pair][element][sc] - ideal[mode][element][sc]) 
                                * (symbol[pass][pair][element][sc] - ideal[mode][element][sc]);
                    }
                }
                pairDist[pair] = sqrtf(dist[0]) + sqrtf(dist[1]);
            }
            for(size_t pair = 0; pair < RDFT_MODE_ID_PAIR_COUNT; pair++)
            {
                if(pairDist[pair] < passDist[pass])
                    passDist[pair] = pairDist[pass];
            }
        }
        distance[mode] = passDist[(passDist[0] < passDist[1]) ? 0 : 1];
    }

    if(DebugLevel >= 1)
    {
        printf(STAGE_DELIMITER);
        printf("Results of mode ID distance analysis:\nMode #\tDistance (lower = better)\n");
        for(size_t mode = 0; mode < RDFT_REDUNDANCY_MODES; mode++)
        {
            printf("%"PRIu64"\t%.3f\n", (uint64_t)mode, (double)distance[mode]);
        }
    }

    /*
    Find mode with the smallest distance
    */
    float best = 10e6f;
    for(size_t i = 1; i < RDFT_REDUNDANCY_MODES; i++)
    {
        if(distance[i] < best)
        {
            best = distance[i];
            rx->mode = i;
        }
    }

    printf("Determined %u%% redundancy mode (index = %"PRIu64").\n",
        (unsigned int)RDFT_REDUNDANCY_PERCENT[rx->mode], (uint64_t)rx->mode);

    leave:
    free(data);
    return status;
}

Status RdftDecode(const char *inFile)
{
    Status status = OK;
    struct RdftRx *rx = nullptr;

    rx = calloc(1, sizeof(*rx));
    if(nullptr == rx)
    {
        status = NO_RESOURCES;
        goto leave;
    }

    printf("Input file path is %s.\n", inFile);

    status = WavOpen(inFile, WAV_READ, WAV_FLOAT, 0, &rx->wav);
    if(OK != status)
        goto leave;

    rx->sampleRate = WavGetSampleRate(rx->wav);
    printf("Sample rate is %"PRIu32" Hz.\n", rx->sampleRate);

    if((11025 != rx->sampleRate) && (22050 != rx->sampleRate) && (44100 != rx->sampleRate))
    {
        printf("This sample rate is not supported.\n");
        status = BAD_FORMAT;
        goto leave;
    }

    if(CFEC_OK != RsInit(RDFT_INNER_BLOCK_SIZE, RDFT_INNER_BLOCK_SIZE - RDFT_INNER_DATA_SIZE, RDFT_INNER_FCR, 
        RDFT_INNER_PRIMITIVE, &rx->inner))
    {
        status = CFEC_ERROR;
        goto leave;
    }

    size_t K = ceilf(log2f((float)rx->sampleRate / RDFT_COARSE_DFT_RESOLUTION));
    status = FftInit(K, &rx->coarseFft);
    if(OK != status)
        goto leave;

    rx->coarseDftSize = (size_t)1 << K;

    K = ceilf(log2f((float)rx->sampleRate / RDFT_FINE_DFT_RESOLUTION));
    status = FftInit(K, &rx->fineFft);
    if(OK != status)
        goto leave;

    rx->fineDftSize = (size_t)1 << K;

    rx->coarseDftStep = (float)rx->sampleRate / (float)rx->coarseDftSize;
    rx->fineDftStep = (float)rx->sampleRate / (float)rx->fineDftSize;

    //Leader/trailer spectrum mask size. This is used to limit the number of DFT bins calculated by
    //calculating just the bins corresponding to frequencies from 0 to the highest subcarrier with a margin
    rx->leaderMaskSize = ((RDFT_SC_COUNT - 1) * RDFT_SC_SHIFT + RDFT_FIRST_SC + RDFT_BAUD_RATE) / rx->coarseDftStep;

    rx->frameSeq.size = (size_t)ceilf((float)(RDFT_FRAME_SEQ_SYMBOLS - 1) * ((float)rx->sampleRate / RDFT_BAUD_RATE));

    rx->totalSamples = WavGetTotalSamples(rx->wav);
    printf("Got %"PRIu64" samples.\n", (uint64_t)rx->totalSamples);

    //buffer needed for the differential decoding
    rx->demodBufferSize = (size_t)ceilf((float)rx->sampleRate / RDFT_BAUD_RATE * (1.f + RDFT_FREQUENCY_SLOPE_LIMIT)) * RDFT_SC_COUNT;

    rx->buffers = calloc(SAMPLE_BUFFER_SIZE + rx->leaderMaskSize + rx->frameSeq.size + rx->fineDftSize * 2
        + rx->demodBufferSize * 2, sizeof(float));
    if(nullptr == rx->buffers)
    {
        status = NO_RESOURCES;
        goto leave;
    }

    rx->leaderMask = rx->buffers;
    rx->frameSeq.mask = &rx->leaderMask[rx->leaderMaskSize];
    rx->dftBufferR = &rx->frameSeq.mask[rx->frameSeq.size];
    rx->dftBufferI = &rx->dftBufferR[rx->fineDftSize];
    rx->demodBuffer[0] = &rx->dftBufferI[rx->fineDftSize];
    rx->demodBuffer[1] = &rx->demodBuffer[0][rx->demodBufferSize];
    rx->samples = &rx->demodBuffer[1][rx->demodBufferSize];

    status = RdftPrepareLeaderTrailerSearch(rx);
    if(OK != status)
        goto leave;

    /*
    Calculate "mask" for frame sequences, so that we can do the cross correlation with the demodulated samples
    to find frame sequences.
    */
    status = RdftPrepareFrameSearch(rx);
    if(OK != status)
        goto leave;

    /*
    Find RDFT leader and trailer. If any of these fail, we don't know the message length, so probably there is no
    point in further decoding.
    */
    status = RdftFindLeader(rx);
    if(OK != status)
        goto leave;
    
    status = RdftFindTrailer(rx);
    if(OK != status)
        goto leave;

    /*
    Obtain frequency slope, which is caused by a sample rate mismatch.
    Calculate drift (linear shift of frequency in time), caused by the clock drift.
    */
    rx->slope = 0.5f * (rx->leader.slope + rx->trailer.slope);
    rx->drift = (rx->trailer.offset - rx->leader.offset) 
        * (float)(rx->trailer.position - rx->leader.position) / (float)rx->sampleRate;
    //initial approximation of samples per symbol
    rx->samplesPerSymbol = roundf((float)rx->sampleRate / RDFT_BAUD_RATE * rx->slope);

    printf("Leader frequency offset is %.1f Hz, frequency drift is %.3f Hz/s.\n", (double)rx->leader.offset, (double)rx->drift);

    status = RdftModemInit(rx->sampleRate, rx->slope, rx->leader.offset, rx->drift, &rx->dem);
    if(OK != status)
        goto leave;

    /*
    Find framing sequences and gather all the low-level signal details.
    Then, we are able to start the actual decoding of mode ID and frames.
    */
    status = RdftFindFraming(rx);
    if(OK != status)
        goto leave;

    /*
    Determine redundancy mode
    */
    status = RdftDetermineMode(rx);
    if(OK != status)
        goto leave;

    //knowing the mode the outer RS decoder can be initialized
    if(CFEC_OK != RsInit(RDFT_OUTER_BLOCK_SIZE, RDFT_OUTER_BLOCK_SIZE - RDFT_OUTER_DATA_SIZE[rx->mode], 
        RDFT_OUTER_FCR, RDFT_OUTER_PRIMITIVE, &rx->outer))
    {
        status = CFEC_ERROR;
        goto leave;
    }

    status = RdftDecodeFrames(rx);

leave:
    return status;
}