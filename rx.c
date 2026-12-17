#include "rx.h"
#include "wav.h"
#include <stdio.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include "config.h"
#include "map.h"
#include "mod.h"
#include "sigutils.h"

constexpr float RDFT_LEADER_SEARCH_RANGE = 400.f; /**< Leader/trailer search range in Hz - double sided */
constexpr float RDFT_MAXIMA_SEARCH_RANGE = 32.3f; /**< Leader/trailer maxima search range in Hz - double sided */
constexpr float RDFT_MAXIMA_QUALITY_DISTANCE = 21.5f; /**< Distance from leader/trailer maxima in Hz for quality factor calculation - single sided */
constexpr size_t RDFT_LEADER_SEARCH_PASSES = 3; /**< Minimum passes for leader/trailer search */

constexpr float RDFT_LEADER_CORR_THRESHOLD = 0.6f; /**< Coarse leader/trailer correlation threshold. 0.6 in the original code. */
constexpr size_t RDFT_MAXIMA_COUNT_THRESHOLD = 3; /**< Number of leader/trailer spectral maxima threshold */
constexpr float RDFT_MAXIMA_SPACING_THRESHOLD = 0.02f; /**< Relative leader/trailer maxima spacing error threshold */

constexpr float RDFT_COARSE_DFT_RESOLUTION = 20.f; /**< Coarse DFT resolution in Hz */
constexpr float RDFT_FINE_DFT_RESOLUTION = 5.f; /**< Fine DFT resolution in Hz */

constexpr char STEP_DELIMITER[] = "-----------------------------------------------------\n";
constexpr char STAGE_DELIMITER[] = "******************************************************\n";
#define PRINT_PASS_DELIMITER(n) printf("================ Starting pass %"PRIu64" ================\n", (uint64_t)(n))

struct RdftRx
{
    struct WavFile *wav; /**< WAVE file handle */

    uint32_t sampleRate; /**< Sample rate */
    size_t totalSamples; /**< Total number of samples */
    struct Fft *coarseFft; /**< Coarse FFT instance */
    size_t coarseDftSize; /**< Coarse DFT length */
    struct Fft *fineFft; /**< Fine DFT instance */
    size_t fineDftSize; /**< Fine DFT length */
    float coarseDftStep; /**< Coarse DFT frequency step */
    float fineDftStep; /**< Fine DFT frequency step */
    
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

    struct LeaderTrailer
    {
        bool found; /**< Leader/trailer was found */
        size_t pass; /**< Current search pass number */
        size_t position; /**< Sample position */
        size_t matchingScCount; /**< Number of matching subcarriers */
        float quality; /**< Total quality factor */
        float slope; /**< Frequency slope */
        float offset; /**< Frequency offset */
    } leader, trailer;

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
    struct RdftMod *mod = nullptr;
    float *samples = nullptr;

    samples = malloc(sizeof(*samples) * rx->coarseDftSize);
    if(nullptr == samples)
        return NO_RESOURCES;

    status = RdftModInit(rx->sampleRate, &mod);
    if(OK != status)
    {
        free(samples);
        return status;
    }

    for(size_t i = 0; i < rx->coarseDftSize; i++)
        RdftModulate(mod, RdftLeaderSymbol, &samples[i]);

    FftForward(rx->coarseFft, samples, rx->dftBufferR, rx->dftBufferI, HAMMING);
    Magnitude(rx->dftBufferR, rx->dftBufferI, rx->leaderMaskSize, rx->leaderMask);

    RdftModDestroy(mod);
    free(samples);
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
                            printf("%"PRIu64"<->%"PRIu64"\t%.3f%%\t%s\n", (uint64_t)i, (uint64_t)k, (double)(100.f * d),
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
                        lt->position = position;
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

    if((11025 != rx->sampleRate) && (22050 != rx->sampleRate) && (44100 != rx->sampleRate))
    {
        printf("This sample rate is not supported.\n");
        status = BAD_FORMAT;
        goto leave;
    }

    rx->totalSamples = WavGetTotalSamples(rx->wav);
    printf("Got %"PRIu64" samples.\n", (uint64_t)rx->totalSamples);

    rx->buffers = malloc(sizeof(float) * (SAMPLE_BUFFER_SIZE + rx->leaderMaskSize + rx->fineDftSize * 2));
    if(nullptr == rx->buffers)
    {
        status = NO_RESOURCES;
        goto leave;
    }

    rx->leaderMask = rx->buffers;
    rx->dftBufferR = &rx->leaderMask[rx->leaderMaskSize];
    rx->dftBufferI = &rx->dftBufferR[rx->fineDftSize];
    rx->samples = &rx->dftBufferI[rx->fineDftSize];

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

    RdftFindLeaderTrailer(rx, false);
    RdftFindLeaderTrailer(rx, true);

leave:

}