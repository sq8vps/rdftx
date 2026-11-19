#include "filter.h"
#include <stdlib.h>
#include <math.h>
#include <string.h>

struct Filter
{
    union
    {
        struct Fir
        {
            size_t N; /**< Number of taps */
            const float *coeffs; /**< Filter coefficients */
            float *samples; /**< Previous samples */
            bool external; /**< Externally stored coefficients? */
        } fir;
    };

    float data[];
};

Status FilterInitFir(uint32_t fs, float fc, size_t N, struct Filter **filter)
{
    struct Filter *f = nullptr;
    
    if((0 == N) || (fc >= 0.5f * (float)fs) || (fc <= 0.f) || (nullptr == filter))
        return BAD_PARAMETER;

    f = malloc(sizeof(*f) + 2 * N * sizeof(f->fir.coeffs));
    if(nullptr == f)
        return NO_RESOURCES;

    float *coeffs = f->data;

    f->fir.coeffs = coeffs;
    f->fir.samples = &f->data[N];
    f->fir.N = N;

    float fn = fc / (float)fs;

    for(size_t k = 0; k < (N / 2); k++)
    {
        //classic windowing method by truncating the impulse response of an ideal "brick-wall" filter, which is the sinc function
        coeffs[k] = sinf(2.f * F_PI * fn * (float)(N / 2 - k)) / (2.f * F_PI * fn * (float)(N / 2 - k));
        //make the response symmetrical
        coeffs[N - 1 - k] = coeffs[k];
    }

    if(N & 1)
        coeffs[N / 2] = 1.f; //additional value that does not have a pair

    //Calculate filter gain. Normally we get filter gain for a given frequency by doing the Fourier transform,
    //but this is an LPF which we normalize at DC, so everything simplifies to summing up the coefficients.
    float gain = 0.f;
    for(size_t i = 0; i < N; i++)
    {
        gain += coeffs[i];
    }
    for(size_t i = 0; i < N; i++) 
    {
        coeffs[i] /= gain;
    }

    *filter = f;
    f->fir.external = false;

    return OK;
}

Status FilterInitFirEx(const float *coeffs, size_t N, struct Filter **filter)
{
    struct Filter *f = nullptr;
    
    if((0 == N) || (nullptr == coeffs) || (nullptr == filter))
        return BAD_PARAMETER;

    f = malloc(sizeof(*f) + N * sizeof(f->fir.coeffs));
    if(nullptr == f)
        return NO_RESOURCES;

    f->fir.samples = f->data;
    f->fir.N = N;
    f->fir.external = true;
    f->fir.coeffs = coeffs;

    *filter = f;

    return OK;
}

Status FilterDeinit(struct Filter *f)
{
    if(nullptr == f)
        return BAD_PARAMETER;

    free(f);
    return OK;
}

float FilterProcess(struct Filter *f, float in)
{
    if(nullptr == f)
        return 0.f;

    float out = 0; 
    size_t n = 0;

    for(n = f->fir.N - 1; n > 0; n--)
       f->fir.samples[n] = f->fir.samples[n - 1];

    f->fir.samples[0] = in;
    for(n = 0; n < f->fir.N; n++)
        out += f->fir.coeffs[n] * f->fir.samples[n];

    return out;
}

float FilterProcessA(struct Filter *f, float in, bool skip)
{
    if(nullptr == f)
        return 0.f;

    float out = 0.f;
    size_t n = 0;

    for(n = f->fir.N - 1; n > 0; n--)
       f->fir.samples[n] = f->fir.samples[n - 1];

    f->fir.samples[0] = in;

    if(!skip)
    {
        for(n = 0; n < f->fir.N; n++)
            out += f->fir.coeffs[n] * f->fir.samples[n];
    }

    return out;
}