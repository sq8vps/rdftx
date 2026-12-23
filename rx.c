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

constexpr float RDFT_LEADER_SEARCH_RANGE = 400.f; /**< Leader/trailer search range in Hz - double sided */
constexpr float RDFT_MAXIMA_SEARCH_RANGE = 32.3f; /**< Leader/trailer maxima search range in Hz - double sided */
constexpr float RDFT_MAXIMA_QUALITY_DISTANCE = 21.5f; /**< Distance from leader/trailer maxima in Hz for quality factor calculation - single sided */
constexpr size_t RDFT_LEADER_SEARCH_PASSES = 3; /**< Minimum passes for leader/trailer search */

constexpr size_t RDFT_FRAME_SEQ_SEARCH_WINDOW = 100; /**< Number of symbols over which to search for a frame sequence delimiter */
constexpr float RDFT_FRAME_SEQ_ADJ_RANGE = 2e-3f; /**< Frame sequence adjustment range in second - single sided */

constexpr float RDFT_LEADER_CORR_THRESHOLD = 0.6f; /**< Coarse leader/trailer correlation threshold. 0.6 in the original code. */
constexpr size_t RDFT_MAXIMA_COUNT_THRESHOLD = 3; /**< Number of leader/trailer spectral maxima threshold */
constexpr float RDFT_MAXIMA_SPACING_THRESHOLD = 0.02f; /**< Relative leader/trailer maxima spacing error threshold */
constexpr float RDFT_FREQUENCY_SLOPE_LIMIT = 0.01f; /**< Maximum frequency slope - single sided */

constexpr float RDFT_COARSE_DFT_RESOLUTION = 20.f; /**< Coarse DFT resolution in Hz */
constexpr float RDFT_FINE_DFT_RESOLUTION = 5.f; /**< Fine DFT resolution in Hz */

constexpr char STEP_DELIMITER[] = "-----------------------------------------------------\n";
constexpr char STAGE_DELIMITER[] = "******************************************************\n";
#define PRINT_PASS_DELIMITER(n) printf("================ Starting pass %"PRIu64" ================\n", (uint64_t)(n))

constexpr size_t RDFT_FRAME_SEQ_SYMBOLS = sizeof(RdftFrameSymbol) / sizeof(RdftFrameSymbol[0]);
constexpr size_t RDFT_SYMBOLS_PER_FRAME = RDFT_OUTER_BLOCK_SIZE + RDFT_FRAME_SEQ_SYMBOLS;

struct RdftRx
{
    /* General structures */
    struct WavFile *wav; /**< WAVE file handle */
    struct RdftModem *dem; /**< RDFT modem handle */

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
    float *frameSeqMask; /**< Frame sequence symbol mask */
    size_t frameSeqMaskSize; /**< Size of the frame sequence symbol mask */
    float frameSeqMaskAvg; /**< Average of \a *frameSeqMask */
    float *demodBuffer[2]; /**< Buffer for demodulated samples to allow for differential decoding */
    size_t demodBufferSize; /**< Size of the demodulator buffer */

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
        float mse[RDFT_SC_COUNT]; /**< Mean squared error on each subcarrier */
        float corr[RDFT_SC_COUNT]; /**< Pearson correlation factor on each subcarrier */
        float avgDelta[RDFT_SC_COUNT]; /**< Delta of average value of the decoded and ideal frame sequence delimiter */
        float stdDev[RDFT_SC_COUNT]; /**< Standard deviation of frame sequence delimiter */
    } *frame;

    /* General decoding yield */
    float slope; /**< Frequency slope/scale */
    float drift; /**< Frequency drift (Hz/s) */
    float samplesPerSymbol; /**< Number of samples per symbol */
    size_t frameCount; /**< Number of frames */
    size_t bestSc; /**< Index of the best subcarrier */

    void *buffers;
};

static void RdftPrepareLeaderFrequencies(struct RdftRx *rx)
{
    /*
    Frequency is derivative of phase, so we can calculate the main peak frequency shift knowing the phase shift.
    Just calculate the accumulated phase over the entire second and divide by 2PI to get the frequency shift.
    We have two peaks per modulated carrier, but I don't know yet how to calculate the second peak.
    */
    size_t center = RDFT_PHASE_COUNT / 2;
    for(size_t i = 0; i < RDFT_SC_COUNT; i++)
    {
        rx->leaderFreqs[i] = RDFT_FIRST_SC + RDFT_SC_SHIFT * i 
            + RDFT_BAUD_RATE * ((float)RdftLeaderSymbol[i] - (float)center) * RDFT_PHASE_STEP / F_2PI;
    }
}

static Status RdftPrepareLeaderMask(struct RdftRx *rx)
{
    Status status = OK;
    struct RdftModem *mod = nullptr;
    float *samples = nullptr;

    samples = malloc(sizeof(*samples) * rx->coarseDftSize);
    if(nullptr == samples)
        return NO_RESOURCES;

    status = RdftModemInit(rx->sampleRate, 1.f, 0.f, 0.f, &mod);
    if(OK != status)
    {
        free(samples);
        return status;
    }

    for(size_t i = 0; i < rx->coarseDftSize; i++)
        RdftModulate(mod, RdftLeaderSymbol, &samples[i]);

    FftForward(rx->coarseFft, samples, rx->dftBufferR, rx->dftBufferI, HAMMING);
    Magnitude(rx->dftBufferR, rx->dftBufferI, rx->leaderMaskSize, rx->leaderMask);

    RdftModemDestroy(mod);
    free(samples);
    return OK;
}

static Status RdftPrepareFrameSeqMask(struct RdftRx *rx)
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
        rx->frameSeqMask[i] = s[i + samplesPerSymbol] - s[i];
    }

    rx->frameSeqMaskAvg = AverageAndStandardDeviation(rx->frameSeqMask, rx->frameSeqMaskSize, nullptr);

    free(s);
    return OK;
}

static Status RdftFindLeaderTrailer(struct RdftRx *rx, bool trailer)
{
    Status status = OK;
    size_t step = rx->coarseDftSize * 3 / 4; //25% overlap seems to be more or less what the original code does
    size_t position = trailer ? rx->totalSamples : 0;
    size_t actualSize = 0;
    size_t maskShift = 0.5f * RDFT_LEADER_SEARCH_RANGE / rx->coarseDftStep;
    struct LeaderTrailer *lt = trailer ? &rx->trailer : &rx->leader;

    if(DebugLevel >= 1)
    {
        printf("Starting search for %s.\n", trailer ? "trailer" : "leader");
    }

    while(1)
    {
        if((!trailer && (position >= (rx->totalSamples / 2)))
            || (trailer && (position < (rx->totalSamples / 2))))
        {
            status = RX_FAILED;
            break;
        }

        if(DebugLevel >= 1)
            PRINT_PASS_DELIMITER(lt->pass);

        status = WavSeek(rx->wav, trailer ? (position - rx->coarseDftSize) : position);
        if(OK != status)
            break;

        status = WavRead(rx->wav, rx->samples, rx->coarseDftSize, &actualSize);
        if(OK != status)
            break;
        else if(actualSize != rx->coarseDftSize)
        {
            //this should never happen on the trailer and if it (EOF) alread happens on the leader, then
            //it's impossible to have any data afterwards
            status = RX_FAILED;
            break;
        }

        //Calculate magnitude of the leader spectrum
        FftForward(rx->coarseFft, rx->samples, rx->dftBufferR, rx->dftBufferI, HAMMING);
        Magnitude(rx->dftBufferR, rx->dftBufferI, rx->leaderMaskSize, rx->magnitude);

        /*
        Calculate sweeped cross correlation of the obtained spectrum and leader spectrum mask.
        The sweep allows us to get the initial idea of frequency error.
        */
        float corr = 0.f;
        size_t off = 0;
        intptr_t offset = 0;
        corr = CrossCorrelation(rx->magnitude, &rx->leaderMask[maskShift], rx->leaderMaskSize - maskShift, maskShift * 2, &off);
        offset = (intptr_t)off - (intptr_t)maskShift;
        
        if(DebugLevel >= 1)
        {
            printf("Sample index = %"PRIu64" (%.3f ms), correlation coefficient = %.3f at offset %"PRId64".\n", 
                (uint64_t)position, 1000. * (float)position / (float)rx->sampleRate, (double)corr, (int64_t)offset);
            printf(STEP_DELIMITER);
        }

        if(corr > RDFT_LEADER_CORR_THRESHOLD)
        {
            float frqOffset = (float)offset * rx->coarseDftStep; //coarse frequency offset
            size_t referencePeaks[RDFT_SC_COUNT]; //reference peak DFT indices including frequency offset
            size_t maximaIdx[RDFT_SC_COUNT]; //indices of the local maxima found in spectrum
            size_t matchingSc[RDFT_SC_COUNT]; //indices of the matching subcarriers
            float maximaFrq[RDFT_SC_COUNT]; //estimated frequencies of the local maxima
            float maximaQ[RDFT_SC_COUNT]; //local maxima quality factors
            size_t maximaCount = 0; //number of local maxima found in spectrum
            float quality = 0.f; //total quality factor of the matched subcarriers

            if(DebugLevel >= 1)
            {
                printf("Starting detailed leader/trailer search. Coarse frequency offset = %.3f Hz (resolution = %.3f Hz).\n", 
                    (double)frqOffset, (double)rx->coarseDftStep);
            }

            /*
            Prepare reference spectral peak positions that will be used to find the local maxima on the spectrum.
            Include previously found frequency offset.
            */
            for(size_t i = 0; i < RDFT_SC_COUNT; i++)
                referencePeaks[i] = (rx->leaderFreqs[i] + frqOffset) / (float)rx->fineDftStep;

            /*
            Now do the more detailed DFT. We want the samples to be centered in the same spot as previously.
            */
            size_t startIdx = rx->fineDftSize / 2 - rx->coarseDftSize / 2;
            if((position - startIdx + rx->fineDftSize) > rx->totalSamples)
                startIdx = rx->totalSamples - rx->fineDftSize;
            else if(position > startIdx)
                startIdx = position - startIdx;
            else
                startIdx = 0;

            status = WavSeek(rx->wav, startIdx);
            if(OK != status)
                break;

            status = WavRead(rx->wav, rx->samples, rx->fineDftSize, &actualSize);
            if(OK != status)
                break;
            else if(actualSize != rx->fineDftSize)
            {
                status = RX_FAILED;
                break;
            }

            FftForward(rx->fineFft, rx->samples, rx->dftBufferR, rx->dftBufferI, HAMMING);
            Magnitude(rx->dftBufferR, rx->dftBufferI, rx->fineDftSize, rx->magnitude);

            /*
            Find local maxima around the shifted reference spectral peaks
            */
            maximaCount = FindLocalMaxima(rx->magnitude, referencePeaks, RDFT_SC_COUNT, 
                0.5f * RDFT_MAXIMA_SEARCH_RANGE / rx->fineDftStep, maximaIdx, matchingSc);

            /*
            For all local maxima indices, estimate the corresponding frequencies and calculate their quality factors
            */
            for(size_t i = 0; i < maximaCount; i++)
            {
                //1. averaged frequency weighted by magnitudes in bins
                //2. quality factor as a ratio between the main peak and a sum of a few points a few bins away
                float weightedSum = 0.f, sumOfWeights = 0.f, noise = 0.f;
                for(intptr_t k = -1; k <= 1; k++)
                {
                    weightedSum += ((maximaIdx[i] + k) * rx->fineDftStep * rx->magnitude[maximaIdx[i] + k]);
                    sumOfWeights += rx->magnitude[maximaIdx[i] + k];
                    noise += 
                        (rx->magnitude[maximaIdx[i] + k + (size_t)(RDFT_MAXIMA_QUALITY_DISTANCE / rx->fineDftStep)]
                        + rx->magnitude[maximaIdx[i] + k - (size_t)(RDFT_MAXIMA_QUALITY_DISTANCE / rx->fineDftStep)]);
                }
                maximaFrq[i] = weightedSum / sumOfWeights;
                if(noise < 1e-3f)
                    noise = 1e-3f;
                maximaQ[i] = rx->magnitude[maximaIdx[i]] / noise;
                quality += maximaQ[i];
            }

            quality /= (float)maximaCount;

            if(DebugLevel >= 1)
            {
                printf("Found %"PRIu64" matching spectral local maxima.\nNo.\tFrequency (Hz)\tQuality factor\t(resolution = %.3f Hz)\n", 
                    (uint64_t)maximaCount, (double)rx->fineDftStep);
                for(size_t i = 0; i < maximaCount; i++)
                {
                    printf("%"PRIu64"\t%.3f\t%.3f\n", (uint64_t)(i + 1), (double)maximaFrq[i], (double)maximaQ[i]);
                }
                printf(STEP_DELIMITER);
            }

            if(maximaCount >= RDFT_MAXIMA_COUNT_THRESHOLD)
            {
                size_t matchingScCount = 0; //number of subcarriers that were found and are correctly spaced
                size_t matchingCombinations[RDFT_SC_COUNT]; //number of matching combinations for each subcarrier
                /*
                Enough spectral maxima found. Now check spacing between these maximas.
                */
                memset(matchingCombinations, 0, sizeof(matchingCombinations));
                printf("Checking spacing between peaks.\nIndices\tError\tOK/Bad\n");
                for(size_t i = 0; i < maximaCount; i++)
                {
                    for(size_t k = i + 1; k < maximaCount; k++)
                    {
                        if(k == i)
                            continue;
                        
                        float d = (maximaFrq[i] - maximaFrq[k]) 
                            / (rx->leaderFreqs[matchingSc[i]] - rx->leaderFreqs[matchingSc[k]]) - 1.f;

                        d = fabsf(d);
                        
                        if(DebugLevel >= 1)
                        {
                            printf("%"PRIu64"<->%"PRIu64"\t%.3f%%\t%s\n", (uint64_t)(i + 1), (uint64_t)(k + 1), (double)(100.f * d),
                                (d < RDFT_MAXIMA_SPACING_THRESHOLD) ? "OK" : "Bad");
                        }

                        if(d < RDFT_MAXIMA_SPACING_THRESHOLD)
                        {
                            ++matchingCombinations[i];
                            ++matchingCombinations[k];
                        }
                    }
                }

                //rearrange matchingSc[], maximaQ[], and maximaFrq[], so that the contain only the verified peaks
                for(size_t i = 0; i < RDFT_SC_COUNT; i++)
                {
                    if(matchingCombinations[i] >= (maximaCount - RDFT_MAXIMA_COUNT_THRESHOLD))
                    {
                        matchingSc[matchingScCount] = i;
                        maximaQ[matchingScCount] = maximaQ[i];
                        maximaFrq[matchingScCount++] = maximaFrq[i];
                    }
                }

                if(DebugLevel >= 1)
                {
                    printf("Found %"PRIu64" correctly spaced subcarriers.\nNo.\tFrequency (Hz)\n", (uint64_t)matchingScCount);
                    for(size_t i = 0; i < matchingScCount; i++)
                    {
                        printf("%"PRIu64"\t%.3f\n", (uint64_t)(matchingSc[i] + 1), (double)maximaFrq[i]);
                    }
                }

                /*
                Calculate the overall quality factor. The original code calculates this as an average of quality factors
                obtained when finding local maxima, and then multiplying it by the number of matched (properly spaced) subcarriers.
                This approach seems reasonable, so that the cases of properly spaced subcarriers are preferred.
                */
                quality *= (float)matchingScCount;

                if(DebugLevel >= 1)
                {
                    printf("Pass = %"PRIu64" finished, total quality = %.3f, highest quality = %.3f.\n", 
                        (uint64_t)lt->pass, (double)quality, (double)lt->quality);
                    printf(STEP_DELIMITER);
                }
                
                //check if this pass has higher quality than the highest one we had
                if(quality > lt->quality)
                {
                    if(matchingScCount >= RDFT_MAXIMA_COUNT_THRESHOLD)
                    {   
                        float idealFrq[RDFT_SC_COUNT]; //ideal subcarrier frequencies correspoding to the ones found in the signal
                        float slope = 0.f; //calculated frequency slope
                        for(size_t i = 0; i < matchingScCount; i++)
                            idealFrq[i] = rx->leaderFreqs[matchingSc[i]];
                        
                        /*
                        Find linear fit between the calculated subcarrier frequencies and the ideal subcarrier frequencies.
                        This gives the frequency offset and slope, which comes from the sampling rate mismatch.
                        */
                        FindLinearFit(idealFrq, maximaFrq, matchingScCount, &slope, &frqOffset);

                        if(DebugLevel >= 1)
                        {
                            printf("Best fitting frequency slope = %.3f, offset = %.3f Hz.\n", (double)slope, (double)frqOffset);
                        }

                        lt->found = true;
                        lt->quality = quality;
                        lt->matchingScCount = matchingScCount;
                        lt->offset = frqOffset;
                        lt->slope = slope;
                        lt->position = startIdx;
                    }
                    else if(DebugLevel >= 1)
                    {
                        printf("Too few properly spaced subcarriers, continuing.\n");
                    }
                }
                else //this pass has lower quality than the highest one
                {
                    if(RDFT_LEADER_SEARCH_PASSES == lt->pass++)
                    {
                        if(!lt->found)
                            status = RX_FAILED;
                        break;
                    }
                }
            }
            else if(DebugLevel >= 1)
            {
                printf("Too few local maxima, continuing.\n");
            }
            
        }
        else if(DebugLevel >= 1)
        {
            printf("Correlation too low, continuing.\n");
        }

        if(trailer) 
            position -= step;
        else
            position += step;
    }

    if(lt->found)
    {
        if((lt->slope > (1.f + RDFT_FREQUENCY_SLOPE_LIMIT)) || (lt->slope < (1.f - RDFT_FREQUENCY_SLOPE_LIMIT)))
        {
            if(DebugLevel >= 1)
                printf("Limiting suspicious frequency slope of %.5f.", (double)lt->slope);
            
            if(lt->slope > (1.f + RDFT_FREQUENCY_SLOPE_LIMIT))
                lt->slope = 1.f + RDFT_FREQUENCY_SLOPE_LIMIT;
            else if(lt->slope < (1.f - RDFT_FREQUENCY_SLOPE_LIMIT))
                lt->slope = 1.f - RDFT_FREQUENCY_SLOPE_LIMIT;
        }

        if((lt->offset > RDFT_LEADER_SEARCH_RANGE) || (lt->offset < -RDFT_LEADER_SEARCH_RANGE))
        {
            if(DebugLevel >= 1)
                printf("Limiting suspicious frequency offset of %.1f Hz.", (double)lt->offset);
            if(lt->offset > RDFT_LEADER_SEARCH_RANGE)
                lt->offset = RDFT_LEADER_SEARCH_RANGE;
            else if(lt->offset < -RDFT_LEADER_SEARCH_RANGE)
                lt->offset = -RDFT_LEADER_SEARCH_RANGE;
        } 

        if(DebugLevel >= 1)
        {
            printf(STAGE_DELIMITER);
            printf("%s found at sample index = %"PRIu64" (%.3f ms), quality factor = %.3f.\n"
                "Matched %"PRIu64" subcarriers, slope = %.3f, frequency offset = %.3f Hz.\n", trailer ? "Trailer" : "Leader",
                (uint64_t)lt->position, 1000. * (float)lt->position / (float)rx->sampleRate, (double)lt->quality,
                (uint64_t)lt->matchingScCount, (double)lt->slope, (double)lt->offset);
            printf(STAGE_DELIMITER);
        }
        return OK;
    }
    else if(RX_FAILED == status)
    {
        printf("%s not found in the %s half of the file.\n", trailer ? "Trailer" : "Leader", trailer ? "second" : "first");
    }
    return status;
}

static Status RdftFindLeader(struct RdftRx *rx)
{
    return RdftFindLeaderTrailer(rx, false);
}

static Status RdftFindTrailer(struct RdftRx *rx)
{
    return RdftFindLeaderTrailer(rx, true);
}

static Status RdftFullDemodulate(struct RdftRx *rx, size_t count, size_t position, size_t backoff, 
    float *output, size_t *actualCount)
{
    Status status = OK;
    const size_t delay = rx->samplesPerSymbol;
    const size_t zeroPad = (position >= backoff) ? 0 : (backoff - position);
    const size_t total = count + backoff;
    float *delayed = nullptr;
    size_t index = 0;

    //provide zero padding if offset extended beyond the position
    if(0 != zeroPad)
    {
        memset(rx->samples, 0, zeroPad * sizeof(*rx->samples));
    }

    status = WavSeek(rx->wav, (0 == zeroPad) ? (position - backoff) : 0);
    if(OK != status)
        return status;

    if(total > zeroPad)
    {
        status = WavRead(rx->wav, &rx->samples[zeroPad], total - zeroPad, actualCount);
        if(OK != status)
        {
            *actualCount = 0;
            return status;
        }
    }

    *actualCount += zeroPad;
    *actualCount -= backoff;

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

            if(index >= backoff)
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

                    output[k * (*actualCount) + (index - backoff)] = s;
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

static void RdftFindBestSubcarrier(struct RdftRx *rx)
{
    float spsWeights = 0.f;
    float spsWeighted = 0.f;

    float bestMse = 1e10f;
    size_t bestSc = 0;
    for(size_t i = 0; i < RDFT_SC_COUNT; i++)
    {
        float msePerSc = 0.f;
        float spsPerSc = 0.f;

        for(size_t k = 0; k < rx->frameCount; k++)
        {
            float weight = 0.5f * (rx->frame[k].mse[i] + rx->frame[k + 1].mse[i]);
            spsPerSc += weight * (float)(rx->frame[k + 1].offset[i] + rx->frame[k + 1].position
                - rx->frame[k].offset[i] - rx->frame[k].position) / (float)RDFT_SYMBOLS_PER_FRAME;
            msePerSc += weight;
        }

        if(msePerSc < bestMse)
        {
            bestMse = msePerSc;
            bestSc = i;
        }

        spsWeighted += spsPerSc;
        spsWeights += msePerSc;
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

static Status RdftFindFraming(struct RdftRx *rx)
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
    const size_t modemDelay = RdftModemDelay(rx->dem, false); //delay introduced by the demodulator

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
        status = RdftFullDemodulate(rx, windowSize, position, modemDelay + (size_t)rx->samplesPerSymbol, data, &actualSize);
        if(OK != status)
            goto leave;

        if(actualSize < rx->frameSeqMaskSize)
        {
            printf("End of file reached before frame sequence delimiter #%"PRIu64" was found.\n", (uint64_t)i);
            status = RX_FAILED;
            goto leave;
        }

        rx->frame[i].position = position;

        for(size_t k = 0; k < actualSize; k++)
        {
            for(size_t sc = 0; sc < RDFT_SC_COUNT; sc++)
            {
                float mse = 0.f; //frame sequence delimiter mean squared error
                
                /*
                Compare demodulated signal to mask by the MSE.
                This is more correct than cross correlation, because the correlation does not really care
                for scaling. Here the scaling is important, because the sample values represent actual phase shifts
                in radians.
                */
                mse = MeanSquaredError(&data[sc * actualSize + k], rx->frameSeqMask, rx->frameSeqMaskSize);
                if((mse < rx->frame[i].mse[sc]) || (0 == k))
                {
                    rx->frame[i].mse[sc] = mse;
                    rx->frame[i].offset[sc] = k;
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
    {
        printf(STAGE_DELIMITER);
        printf("Results of the frame sequence delimiter search:\n"
            "Seq #\tPosition\tPer-subcarrier MSE (offset)\n");
        for(size_t i = 0; i < rx->frameCount + 1; i++)
        {
            printf("%"PRIu64"\t%"PRIu64" (%.1f ms)\t", (uint64_t)(i + 1), (uint64_t)rx->frame[i].position,
                (double)((float)rx->frame[i].position * 1000.f / (float)rx->sampleRate));
            for(size_t k = 0; k < RDFT_SC_COUNT; k++)
                printf("%.3f (%"PRId64") ", (double)rx->frame[i].mse[k], (int64_t)(rx->frame[i].offset[k]));
            printf("\n");
        }
        printf("Samples per symbol refined to %.5f. Best subcarrier = %"PRIu64".\n", (double)rx->samplesPerSymbol,
            (uint64_t)(rx->bestSc + 1));
        printf(STAGE_DELIMITER);
    }

    /*
    Stage 2 - refine frame sequence positions and obtain additional parameters
    */

    if(DebugLevel >= 1)
    {
        printf("Refining frame positions...\n");
    }
    
    /*
    
    */

    for(size_t i = 0; i < (rx->frameCount + 1); i++)
    {
        /*
        Demodulate samples over the entire frame sequence positions spread, and the double-sided adjustment range.
        */
        const size_t size = rx->frameSeqMaskSize + 2 * adjRange + 1 + rx->frame[i].spread;
        status = RdftFullDemodulate(rx, size, rx->frame[i].position - adjRange, modemDelay + (size_t)rx->samplesPerSymbol,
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
            rx->frame[i].corr[sc] = CrossCorrelation(&data[(intptr_t)(sc * actualSize) + rx->frame[i].offset[sc]], 
                rx->frameSeqMask, rx->frameSeqMaskSize, 2 * adjRange + 1, &best);
            rx->frame[i].offset[sc] += ((intptr_t)best - (intptr_t)adjRange);
            rx->frame[i].avgDelta[sc] = AverageAndStandardDeviation(
                &data[(intptr_t)(sc * actualSize) + rx->frame[i].offset[sc]], 
                rx->frameSeqMaskSize, &rx->frame[i].stdDev[sc]) - rx->frameSeqMaskAvg;
        }
    }

    /*
    Similarly, minimize offsets, find the best subcarrier, and update samples per symbol.
    */
    RdftFindCommonOffsetAndSpread(rx);
    RdftFindBestSubcarrier(rx);

    if(DebugLevel >= 1)
    {
        printf(STAGE_DELIMITER);
        printf("Results of the frame sequence timing adjustment:\n"
            "Seq #\tPosition\tPer-subcarrier correlation (offset)\n");
        for(size_t i = 0; i < rx->frameCount + 1; i++)
        {
            printf("%"PRIu64"\t%"PRIu64" (%.1f ms)\t", (uint64_t)(i + 1), (uint64_t)rx->frame[i].position,
                (double)((float)rx->frame[i].position * 1000.f / (float)rx->sampleRate));
            for(size_t k = 0; k < RDFT_SC_COUNT; k++)
                printf("%.3f (%"PRId64") ", (double)rx->frame[i].corr[k], (int64_t)(rx->frame[i].offset[k]));
            printf("\n");
        }
        printf("Samples per symbol refined to %.5f. Best subcarrier = %"PRIu64".\n", (double)rx->samplesPerSymbol,
            (uint64_t)(rx->bestSc + 1));
        printf(STAGE_DELIMITER);
    }

    leave:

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

    rx->frameSeqMaskSize = (size_t)ceilf((float)(RDFT_FRAME_SEQ_SYMBOLS - 1) * ((float)rx->sampleRate / RDFT_BAUD_RATE));

    rx->totalSamples = WavGetTotalSamples(rx->wav);
    printf("Got %"PRIu64" samples.\n", (uint64_t)rx->totalSamples);

    //buffer needed for the differential decoding
    rx->demodBufferSize = (size_t)ceilf((float)rx->sampleRate / RDFT_BAUD_RATE * (1.f + RDFT_FREQUENCY_SLOPE_LIMIT)) * RDFT_SC_COUNT;

    rx->buffers = calloc(SAMPLE_BUFFER_SIZE + rx->leaderMaskSize + rx->frameSeqMaskSize + rx->fineDftSize * 2
        + rx->demodBufferSize * 2, sizeof(float));
    if(nullptr == rx->buffers)
    {
        status = NO_RESOURCES;
        goto leave;
    }

    rx->leaderMask = rx->buffers;
    rx->frameSeqMask = &rx->leaderMask[rx->leaderMaskSize];
    rx->dftBufferR = &rx->frameSeqMask[rx->frameSeqMaskSize];
    rx->dftBufferI = &rx->dftBufferR[rx->fineDftSize];
    rx->demodBuffer[0] = &rx->dftBufferI[rx->fineDftSize];
    rx->demodBuffer[1] = &rx->demodBuffer[0][rx->demodBufferSize];
    rx->samples = &rx->demodBuffer[1][rx->demodBufferSize];

    /*
    Calculate frequencies of main leader/trailer spectral peaks. This is going to be used
    for fine tuning of the receiver.
    */
    RdftPrepareLeaderFrequencies(rx);

    /*
    Calculate spectral mask of leader/trailer. This is going to be used for
    finding the leader/trailer positions and coarse tuning.
    */
    status = RdftPrepareLeaderMask(rx);
    if(OK != status)
        goto leave;

    /*
    Calculate "mask" for frame sequences, so that we can do the cross correlation with the demodulated samples
    to find frame sequences.
    */
    status = RdftPrepareFrameSeqMask(rx);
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

    rx->slope = 0.5f * (rx->leader.slope + rx->trailer.slope);
    rx->drift = (rx->trailer.offset - rx->leader.offset) 
        * (float)(rx->trailer.position - rx->leader.position) / (float)rx->sampleRate;
    //initial approximation of samples per symbol
    rx->samplesPerSymbol = roundf((float)rx->sampleRate / RDFT_BAUD_RATE * rx->slope);

    printf("Leader frequency offset is %.1f Hz, frequency drift is %.3f Hz/s.\n", (double)rx->leader.offset, (double)rx->drift);

    status = RdftModemInit(rx->sampleRate, rx->slope, rx->leader.offset, rx->drift, &rx->dem);
    if(OK != status)
        goto leave;

    status = RdftFindFraming(rx);

leave:

}