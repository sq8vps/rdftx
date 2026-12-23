#include "modem.h"
#include <stdlib.h>
#include <math.h>
#include <string.h>
#include "config.h"
#include "filter.h"
#include "filter_coeffs.h"
#include "sigutils.h"

constexpr uint32_t RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE = 2205; /**< Sampling rate for the 1st stage */
constexpr uint32_t RDFT_MODEM_FILTER_DECIMATION = 4; /**< Decimation rate for final filtering */

struct PskModem
{
    struct
    {
        struct
        {
            struct Filter *s0[2]; /**< 0th stage decimation low pass filter (demodulator only) */
            struct Filter *s1[2]; /**< Decimation low pass filter */
            struct Filter *s2[2]; /**< Final PSK (de)modulation low pass filter */
        } down;
        struct
        {
            struct Filter *s1[2]; /**< 1st stage interpolation filter */
            struct Filter *s2[2]; /**< 2nd stage interpolation filter */
        } up;
    } filter; 

    float step; /**< Carrier phase step per sample */
    bool accumulating; /**< Accumulate phase changes? */
    float drift; /**< Frequency drift to be added to \a step on each sample */

    float carrierAngle; /**< Instantaneous carrier angle */
    float modAngle; /**< Current phase shift */

    size_t decimation; /**< Total decimation factor = sample rate / (RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE / RDFT_MODEM_FILTER_DECIMATION) */
    size_t initialDecimation; /**< Initial decimation = sample rate / RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE */
    size_t decimationCounter; /**< Counter for skipping/adding samples for down- and upsampling */
};

struct RdftModem
{
    struct
    {
        struct PskModem *psk; /**< PSK modulator instance */
        float *buffer; /**< Circular buffer for delaying samples */
        size_t head, tail; /**< Circular buffer indices */
    } mod[RDFT_SC_COUNT];
    size_t samplesPerSymbol; /**< Samples per symbol */
    size_t decimation; /**< Decimation factor = sample rate / RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE */
    float shift; /**< Symbol sample shift between subcarriers */
    size_t sampleIndex; /**< Sample index within a symbol */
    float shape[]; /**< Pulse shaping tables */
};

static Status PskInitQuadratureFilter(const float *coeffs, size_t N, struct Filter **filter)
{
    Status status = FilterInitFirEx(coeffs, N, filter);
    if(OK != status)
    {
        return status;
    }
    status = FilterInitFirEx(coeffs, N, &(filter[1]));
    if(OK != status)
    {
        FilterDeinit(filter[0]);
        return status;
    }
    return status;
}

static void PskModemDestroy(struct PskModem *mod)
{
    for(size_t i = 0; i < 2; i++)
    {
        FilterDeinit(mod->filter.down.s1[i]);
        FilterDeinit(mod->filter.down.s2[i]);
        FilterDeinit(mod->filter.up.s1[i]);
        FilterDeinit(mod->filter.up.s2[i]);
    }
    free(mod);
}

/**
 * @brief Initialize PSK modem
 * @param f Carrier frequency (Hz)
 * @param sampleRate Sample rate (Hz)
 * @param accumulating If \a true, phase shifts get accumulated (modulator only)
 * @param phase Initial carrier phase (rad)
 * @param drift Drift rate (Hz/s)
 * @param **modUser Pointer to where the PSK modem instance will be returned
 * @return Status code
 */
static Status PskModemInit(float f, uint32_t sampleRate, bool accumulating, float phase, float drift, struct PskModem **modUser)
{
    Status status = OK;
    const float *interpolationFilter = nullptr;
    size_t interpolationN = 0;

    if(44100 == sampleRate)
    {
        interpolationFilter = RdftFilter2205_44100;
        interpolationN = sizeof(RdftFilter2205_44100) / sizeof(RdftFilter2205_44100[0]);
    }
    else if(22050 == sampleRate)
    {
        interpolationFilter = RdftFilter2205_22050;
        interpolationN = sizeof(RdftFilter2205_22050) / sizeof(RdftFilter2205_22050[0]);
    }
    else if(11025 == sampleRate)
    {
        interpolationFilter = RdftFilter2205_11025;
        interpolationN = sizeof(RdftFilter2205_11025) / sizeof(RdftFilter2205_11025[0]);
    }
    else
        return BAD_PARAMETER;

    struct PskModem *mod = malloc(sizeof(*mod));
    if(nullptr == mod)
        return NO_RESOURCES;

    memset(mod, 0, sizeof(*mod));

    mod->accumulating = accumulating;
    mod->initialDecimation = (float)sampleRate / (float)RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE;
    mod->decimation = (float)sampleRate / ((float)RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE / (float)RDFT_MODEM_FILTER_DECIMATION);
    mod->drift = 2.f * F_PI * drift / ((float)sampleRate * (float)sampleRate);

    mod->step = 2.f * F_PI * f / (float)sampleRate;
    mod->carrierAngle = phase;

    //this filter is used by the demodulator only
    status = PskInitQuadratureFilter(interpolationFilter, interpolationN, mod->filter.down.s0);
    if(OK != status)    
        goto leave;
    status = PskInitQuadratureFilter(RdftFilter551_2205, 
        sizeof(RdftFilter551_2205) / sizeof(RdftFilter551_2205[0]), mod->filter.down.s1);
    if(OK != status)    
        goto leave;
    status = PskInitQuadratureFilter(RdftFilter551, 
        sizeof(RdftFilter551) / sizeof(RdftFilter551[0]), mod->filter.down.s2);
    if(OK != status)    
        goto leave;
    status = PskInitQuadratureFilter(RdftFilter551_2205, 
        sizeof(RdftFilter551_2205) / sizeof(RdftFilter551_2205[0]), mod->filter.up.s1);
    if(OK != status)    
        goto leave;
    status = PskInitQuadratureFilter(interpolationFilter, interpolationN, mod->filter.up.s2);
    if(OK != status)    
        goto leave;
    
    *modUser = mod;

leave:
    if(OK != status)
        PskModemDestroy(mod);
    return status;
}

/**
 * @brief Generate PSK signal
 * @param *mod PSK modem instance
 * @param phase Phase shift (rad)
 * @return Modulated sample
 * @note Phase shifts may get accumulated or not depending on how the modulator was initialized
 */
static float PskModulate(struct PskModem *mod, float phase)
{
    /*
        PskModulate() is called at the target sampling rate. We need to decimate it to the sampling frequency at which
        we generate the modulation, which is RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE.

        The original implementation directly modulates a dummy 1400-Hz carrier and then brings it down to baseband,
        but I don't see the point of doing that.
    */
    float I = 0.f;
    float Q = 0.f;
    if(0 == (mod->decimationCounter % mod->initialDecimation))
    {
        if(mod->accumulating)
            mod->modAngle += phase;
        else
            mod->modAngle = phase;

        if(mod->modAngle > F_2PI)
            mod->modAngle -= F_2PI;
        else if(mod->modAngle < -F_2PI)
            mod->modAngle += F_2PI;

        /*
            At this point we are generating a quadrature baseband PSK modulation at RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE (2205 Hz).
            The -50 dB point of the RDFT modulation is at about 800 Hz, so this should be enough sampling.
        */
        I = cosf(mod->modAngle);
        Q = -sinf(mod->modAngle);

        /*
            Now do the RDFT_MODEM_FILTER_DECIMATION times decimation from RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE. This means 4x decimation
            from 2205 Hz to 551.25 Hz. Apply samples to the decimation filter, but skip calculation for the samples we won't use.
        */
        bool useThisSample = !(mod->decimationCounter % mod->decimation);

        I = FilterProcessA(mod->filter.down.s1[0], I, !useThisSample);
        Q = FilterProcessA(mod->filter.down.s1[1], Q, !useThisSample);
        //If useThisSample is true, I and Q contain output values. Otherwise it is 0.

        if(useThisSample)
        {
            /*
                Here we are already at 551.25 Hz. Do the final filtering with the sharpest filter to remove sidelobes.
            */
            I = FilterProcess(mod->filter.down.s2[0], I);
            Q = FilterProcess(mod->filter.down.s2[1], Q);
        }

        /*
            Here we are back at 2205 Hz. Samples are ready for filtering after interpolation, because we have
            3 zeros inserted per 1 filtered sample.
        */
        I = FilterProcess(mod->filter.up.s1[0], I);
        Q = FilterProcess(mod->filter.up.s1[1], Q);
    }

    /*
        Back at the nominal sample rate. The I and Q samples are set to 0 by default and every (sample rate / 2205) sample
        contains filtered value. Now do the interpolation filtering.
    */
    I = FilterProcess(mod->filter.up.s2[0], I);
    Q = FilterProcess(mod->filter.up.s2[1], Q);

    /*
        Modulate samples at the target subcarrier frequency.
    */
    float s = I * cosf(mod->carrierAngle) +  Q * sinf(mod->carrierAngle);

    mod->carrierAngle += mod->step;
    if(mod->carrierAngle > F_2PI)
        mod->carrierAngle -= F_2PI;
    
    //mod->step += mod->drift;

    ++mod->decimationCounter;

    return s;
}

/**
 * @brief Demodulate PSK signal
 * @param *mod PSK modem instance
 * @param sample Signal sample
 * @return Demodulated phase (rad)
 */
static float PskDemodulate(struct PskModem *mod, float sample)
{
    float I = 0.f;
    float Q = 0.f;

    /*
        This is basically the other way around from the modulator.
        Samples come in at full sample rate. Bring them down to baseband, then do the filtering and decimation,
        and then bring them back to the full sampling rate. This way the other subcarriers are filtered out.
    */
    I = sample * cosf(mod->carrierAngle);
    Q = sample * -sinf(mod->carrierAngle);
    
    /*
        Filter and decimate from the sampling frequency to RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE.
    */
    bool useThisSample = !(mod->decimationCounter % mod->initialDecimation);
    I = FilterProcessA(mod->filter.down.s0[0], I, !useThisSample);
    Q = FilterProcessA(mod->filter.down.s0[1], Q, !useThisSample);

    if(0 == (mod->decimationCounter % mod->initialDecimation))
    {
        /*
            Now do the RDFT_MODEM_FILTER_DECIMATION times decimation from RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE. This means 4x decimation
            from 2205 Hz to 551.25 Hz. Apply samples to the decimation filter, but skip calculation for the samples we won't use.
        */
        bool useThisSample = !(mod->decimationCounter % mod->decimation);

        I = FilterProcessA(mod->filter.down.s1[0], I, !useThisSample);
        Q = FilterProcessA(mod->filter.down.s1[1], Q, !useThisSample);
        //If useThisSample is true, I and Q contain output values. Otherwise it is 0.

        if(useThisSample)
        {
            /*
                Here we are already at 551.25 Hz. Do the final filtering with the sharpest filter to remove sidelobes.
            */
            I = FilterProcess(mod->filter.down.s2[0], I);
            Q = FilterProcess(mod->filter.down.s2[1], Q);
        }

        /*
            Here we are back at 2205 Hz. Samples are ready for filtering after interpolation, because we have
            3 zeros inserted per 1 filtered sample.
        */
        I = FilterProcess(mod->filter.up.s1[0], I);
        Q = FilterProcess(mod->filter.up.s1[1], Q);
    }

    /*
        Back at the nominal sample rate. The I and Q samples are set to 0 by default and every (sample rate / 2205) sample
        contains filtered value. Now do the interpolation filtering.
    */
    I = FilterProcess(mod->filter.up.s2[0], I);
    Q = FilterProcess(mod->filter.up.s2[1], Q);

    ++mod->decimationCounter;

    mod->carrierAngle += mod->step;
    if(mod->carrierAngle > F_2PI)
        mod->carrierAngle -= F_2PI;

    /*
        Calculate carrier angle and return to the caller.
    */
    return atan2f(Q, I);
}

/**
 * @brief Build pulse shaping table
 * @param *mod RDFT modulator instance
 * @return Pointer pointing to the memory following the pulse shaping table
 */
static void* RdftModBuildShapingTable(struct RdftModem *mod)
{
    size_t samplesPerSymbol = mod->samplesPerSymbol / mod->decimation;
    
    for(size_t i = 0; i < RDFT_PHASE_COUNT; i++)
    {
        if(OK != RdftGetModShapingTable(samplesPerSymbol, i, &mod->shape[i * samplesPerSymbol]))
            return nullptr;
    }

    return (void*)(&mod->shape[RDFT_PHASE_COUNT * samplesPerSymbol]);
}

Status RdftGetModShapingTable(size_t samples, size_t symbol, float *table)
{
    if((nullptr == table) || (0 == samples) || (symbol >= RDFT_PHASE_COUNT))
        return BAD_PARAMETER;

    /*
    Prepare pulse shaping table so we don't have to do this live.
    This is basically creating a consinusoidal edges, which is equivalent to a raised cosine shaping.
    RDFT creates the edge at the first 1/3 of the symbol, meaning the beta factor is 1/3.
    */
    size_t samplesPerEdge = roundf((float)samples * RDFT_MOD_BETA_FACTOR);
    size_t middle = RDFT_PHASE_COUNT / 2;
    float step = F_PI / (float)samplesPerEdge;
    if(0 == (RDFT_PHASE_COUNT & 1))
        middle -= 1;

    float range = 0.5f * ((float)symbol - (float)middle) * RDFT_PHASE_STEP;
    memset(table, 0, samples * sizeof(*table));
    if(symbol != middle)
    {
        /*
        A problem there is a phase step defined to construct these tables. The step chosen by the original designer
        works fine with 90 samples per symbol. If we do the decimation, we reduce the total (summed) phase shift a bit.
        So, calculate the total phase shift we get and normalize.
        */
        float current = 0.f, last = 0.f;
        float phi = 0.f;
        float normalization = 0.f;
        for(size_t i = 0; i < samplesPerEdge; i++)
        {
            current = range * (1.f - cosf(phi));
            phi += step;
            table[i] = current - last;
            normalization += (current - last);
            last = current;
        }
        normalization = (2.f * range) / normalization;
        for(size_t i = 0; i < samplesPerEdge; i++)
        {
            table[i] *= normalization;
        }
    }

    return OK;
}

void RdftModemDestroy(struct RdftModem *mod)
{
    for(size_t i = 0; i < RDFT_SC_COUNT; i++)
    {
        if(nullptr != mod->mod[i].psk)
            PskModemDestroy(mod->mod[i].psk);
    }
    free(mod);
}

Status RdftModemInit(uint32_t sampleRate, float slope, float offset, float drift, struct RdftModem **rdftMod)
{
    struct RdftModem *mod = nullptr;
    Status status = OK;
    
    size_t samplesPerSymbol = (float)sampleRate / RDFT_BAUD_RATE;
    size_t decimation = sampleRate / RDFT_MODEM_FIRST_STAGE_SAMPLE_RATE;
    size_t allocSize = sizeof(*mod) 
        + samplesPerSymbol / decimation * RDFT_PHASE_COUNT * sizeof(*mod->shape)
        + samplesPerSymbol * RDFT_SC_COUNT * sizeof(*mod->mod[0].buffer);
    mod = malloc(allocSize);
    if(nullptr == mod)
        return NO_RESOURCES;

    memset(mod, 0, allocSize);

    mod->samplesPerSymbol = samplesPerSymbol;
    mod->decimation = decimation;
    mod->shift = (float)samplesPerSymbol / (float)RDFT_SC_COUNT;

    float *circularBuffers = RdftModBuildShapingTable(mod);

    for(size_t i = 0; i < RDFT_SC_COUNT; i++)
    {
        //initialize PSK modulators with accumulating phase and initial carrier phase shift
        PskModemInit(slope * (RDFT_FIRST_SC + i * RDFT_SC_SHIFT) + offset, 
            sampleRate, true, drift, RDFT_INITIAL_PHASE[i], &mod->mod[i].psk);
        if(nullptr == mod->mod[i].psk)
        {
            status = NO_RESOURCES;
            goto leave;
        }
        //prepare circular buffers so that each subcarrier has different sample delay to spread phase changes in symbol time
        //this is hardcoded in the original RDFT code, but the delays are just linearly spread across the symbol time
        mod->mod[i].buffer = &circularBuffers[i * samplesPerSymbol];
        //read pointer always at the beginning
        mod->mod[i].tail = 0;
        //write pointer shifted accordingly to the subcarrier number
        mod->mod[i].head = (size_t)roundf((float)i * mod->shift);
    }

leave:
    if(OK != status)
        RdftModemDestroy(mod);
    else
        *rdftMod = mod;
    return status;
}

bool RdftModulate(struct RdftModem *mod, const size_t *symbol, float *s)
{
    float sample = 0.f;
    for(size_t k = 0; k < RDFT_SC_COUNT; k++)
    {
        mod->mod[k].buffer[mod->mod[k].head++] = 
            PskModulate(mod->mod[k].psk, mod->shape[(symbol[k] * mod->samplesPerSymbol + mod->sampleIndex) / mod->decimation]);
        sample += mod->mod[k].buffer[mod->mod[k].tail++];

        if(mod->mod[k].head == mod->samplesPerSymbol)
            mod->mod[k].head = 0;
        if(mod->mod[k].tail == mod->samplesPerSymbol)
            mod->mod[k].tail = 0;   
    }

    *s = sample * (float)mod->decimation;

    if(++mod->sampleIndex == mod->samplesPerSymbol)
    {
        mod->sampleIndex = 0;
        return true;
    }
    return false;
}

void RdftDemodulate(struct RdftModem *mod, float sample, float *phase)
{
    for(size_t i = 0; i < RDFT_SC_COUNT; i++)
    {
        phase[i] = PskDemodulate(mod->mod[i].psk, sample);
    }
}

bool RdftFinishModulation(struct RdftModem *mod, float *s)
{
    /*
    We start with samples shifted between each subcarrier.
    To make this compliant with RDFT, the last samples of the subcarriers that already produced their data
    must be filled with zeros. 
    */
    float sample = 0.f;
    for(size_t k = 0; k < RDFT_SC_COUNT; k++)
    {
        if(mod->mod[k].tail != mod->mod[k].head)
        {
            sample += mod->mod[k].buffer[mod->mod[k].tail++];
            if(mod->mod[k].tail == mod->samplesPerSymbol)
                mod->mod[k].tail = 0;  
        }
 
    }

    *s = sample * (float)mod->decimation;

    if(++mod->sampleIndex == (mod->samplesPerSymbol - (size_t)mod->shift))
    {
        mod->sampleIndex = 0;
        return true;
    }
    return false;    
}

size_t RdftModemDelay(const struct RdftModem *mod, bool tx)
{
    if(nullptr == mod)
        return 0;
    
    if(5 == mod->decimation)
        return PROCESSING_DELAY(tx, 11025);
    else if(10 == mod->decimation)
        return PROCESSING_DELAY(tx, 22050);
    else if(20 == mod->decimation)
        return PROCESSING_DELAY(tx, 44100);
    else
        return 0;
}

size_t RdftModemSamplesPerSymbol(const struct RdftModem *mod)
{
    if(nullptr == mod)
        return 0;
    return mod->samplesPerSymbol;
}