#include "sigutils.h"
#include <math.h>
#include <stdlib.h>
#include <string.h>

struct Fft
{
    size_t K; //K=log2(N)
    size_t N; //N=2^K

    float *twiddleR;
    float *twiddleI;

    float data[];
};

static size_t ReverseBits(size_t n, size_t K)
{
    size_t out = 0;
    for(size_t i = 0; i < K; i++)
    {
        out = (out << 1) | (n & 1);
        n >>= 1;
    }
    return out;
}

Status FftInit(size_t K, struct Fft **fft)
{
    struct Fft *f = nullptr;
    size_t N = (size_t)1 << K;

    if((0 == K) || (K >= (sizeof(size_t) * 8 - 1)))
        return BAD_PARAMETER;

    f = malloc(sizeof(*f) + 2 * (N - 1) * sizeof(*f->twiddleR));
    if(nullptr == f)
        return NO_RESOURCES;

    f->N = N;
    f->K = K;
    f->twiddleR = f->data;
    f->twiddleI = &f->twiddleR[N - 1];

    for(size_t i = 0; i < K; i++)
    {
        size_t m = (size_t)1 << (i + 1);

        for(size_t n = 0; n < m / 2; n++)
        {
            size_t index = ((size_t)1 << i) - 1 + n;

            float angle = F_2PI * (float)n / (float)m;
            f->twiddleR[index] = cosf(angle);
            f->twiddleI[index] = -sinf(angle);
        }
    }

    *fft = f;
    return OK;
}

Status FftForward(const struct Fft *fft, const float *restrict in, float *restrict outR, float *restrict outI, enum Window window)
{
    if(nullptr == fft)
        return BAD_PARAMETER;

    for(size_t i = 0; i < fft->N; i++)
    {
        size_t k = ReverseBits(i, fft->K);
        float s = in[i];
        switch(window)
        {
            case HAMMING:
                s *= (0.54f - 0.46f * cosf((float)i * F_2PI / (float)(fft->N - 1)));
                break;
            case NO_WINDOW:
            default:
                break;
        }       

        outR[k] = s;
        outI[k] = 0;
    }

    for(size_t i = 0; i < fft->K; i++)
    {
        size_t m = (size_t)1 << (i + 1);
        for(size_t k = 0; k < fft->N; k += m)
        {
            for(size_t n = 0; n < m / 2; n++)
            {
                float tR, tI, uR, uI;
                float wR = fft->twiddleR[(((size_t)1 << i) - 1) + n];
                float wI = fft->twiddleI[(((size_t)1 << i) - 1) + n];

                tR = wR * outR[k + n + m / 2] - wI * outI[k + n + m / 2];
                tI = wR * outI[k + n + m / 2] + wI * outR[k + n + m / 2];
                uR = outR[k + n];
                uI = outI[k + n];
                outR[k + n] = uR + tR;
                outI[k + n] = uI + tI;
                outR[k + n + m / 2] = uR - tR;
                outI[k + n + m / 2] = uI - tI;
            }
        }
    }

    return OK;
}

void Magnitude(const float *real, const float *imag, size_t size, float *out)
{
    for(size_t i = 0; i < size; i++)
        out[i] = sqrtf(real[i] * real[i] + imag[i] * imag[i]);
}

void DftForward(const float *restrict in, float *restrict outR, float *restrict outI, size_t inSize, size_t outSize, enum Window window)
{
    for(size_t k = 0; k < outSize; k++)
    {
        outR[k] = 0.f;
        outI[k] = 0.f;
        for(size_t n = 0; n < inSize; n++)
        {
            float s = in[n];
            switch(window)
            {
                case HAMMING:
                    s *= (0.54f - 0.46f * cosf((float)n * F_2PI / (float)(inSize - 1)));
                    break;
                case NO_WINDOW:
                default:
                    break;
            }
            outR[k] += s * cosf(F_2PI * (float)k * (float)n / (float)inSize);
            outI[k] += s * -sinf(F_2PI * (float)k * (float)n / (float)inSize);
        }
    }
}

float CrossCorrelation(const float *restrict x, const float *restrict y, size_t size, size_t range, size_t *best)
{
    //calculate Pearson coefficient
    float sumx = 0.f, sumy = 0.f, sumx2 = 0.f, sumy2 = 0.f, sumxy = 0.f;
    float n = (float)size;

    float maxc = 0.f;

    for(size_t i = 0; i < size; i++)
    {
        sumy += y[i];
        sumy2 += (y[i] * y[i]);
    }

    for(size_t k = 0; k < range; k++)
    {
        sumx = 0.f;
        sumx2 = 0.f;
        sumxy = 0.f;

        for(size_t i = 0; i < size; i++)
        {
            sumxy += x[k + i] * y[i];
            sumx += x[k + i];
            sumx2 += (x[k + i] * x[k + i]);
        }

        float pearson = (n * sumxy - sumx * sumy) 
            / sqrtf((n * sumx2 - sumx * sumx) * (n * sumy2 - sumy * sumy));

        if(fabsf(pearson) > fabsf(maxc))
        {
            maxc = pearson;
            if(nullptr != best)
                *best = k;
        }
    }

    return maxc;
}

size_t FindLocalMaxima(const float *in, const size_t *ref, size_t count, size_t range, size_t *inIdx, size_t *refIdx)
{
    size_t maxima = 0;
    for(size_t i = 0; i < count; i++)
    {
        float bestMag = -1e10f;
        size_t bestIdx = 0;
        bool found = false;
        for(intptr_t k = -(intptr_t)range; k <= (intptr_t)range; k++)
        {
            intptr_t r = (intptr_t)ref[i];
            if((in[r + k - 2] < in[r + k - 1])
                && (in[r + k - 1] < in[r + k])
                && (in[r + k + 1] < in[r + k])
                && (in[r + k + 2] < in[r + k + 1])
            )
            {
                if(in[r + k] > bestMag)
                {
                    bestMag = in[r + k];
                    bestIdx = r + k;
                    found = true;
                }
            }
        }

        if(found)
        {
            refIdx[maxima] = i;
            inIdx[maxima++] = bestIdx;
        }
    }

    return maxima;
}

void FindLinearFit(const float *restrict x, const float *restrict y, size_t size, float *a, float *b)
{
    //use least square approximation
    float sumx = 0.f, sumy = 0.f, sumx2 = 0.f, sumxy = 0.f;
    float n = (float)size;

    for(size_t i = 0; i < size; i++)
    {
        sumx += x[i];
        sumy += y[i];
        sumxy += (x[i] * y[i]);
        sumx2 += (x[i] * x[i]);
    }

    *a = (n * sumxy - sumx * sumy) / (n * sumx2 - sumx * sumx);
    *b = sumy / n - *a * sumx / n;
}

float MeanSquaredError(const float *restrict observed, const float *restrict target, size_t size, bool normalized)
{
    float sum = 0.f;
    float avg = 0.f;
    for(size_t i = 0; i < size; i++)
    {
        sum += (observed[i] - target[i]) * (observed[i] - target[i]);
        avg += target[i];
    }

    avg /= (float)size;

    if(normalized)
    {
        float scale = 0.f;
        for(size_t i = 0; i < size; i++)
        {
            scale += (target[i] - avg) * (target[i] - avg);
        }
        return sum / scale;
    }
    else
    {
        return sum / (float)size;
    }
}

float AverageAndStandardDeviation(const float *restrict x, size_t size, float *stdDev)
{
    float average = 0.f;
    for(size_t i = 0; i < size; i++)
    {
        average += x[i];
    }

    average *= 1.f / (float)size;

    if(nullptr != stdDev)
    {
        float sum = 0.f;
        for(size_t i = 0; i < size; i++)
        {
            sum += (x[i] - average) * (x[i] - average);
        }
        *stdDev = sqrtf(sum / (float)(size - 1));
    }

    return average;
}