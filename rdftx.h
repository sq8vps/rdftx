#ifndef RDFTX_H_
#define RDFTX_H_

#include <stddef.h>
#include <stdint.h>
#include <math.h>

typedef enum Status
{
    OK = 0,
    BAD_PARAMETER = 1,
    NO_RESOURCES = 2,
    LIBC_ERROR = 3,
    CFEC_ERROR = 4,
} Status;

enum RdftRedundancy
{
    RDFT_REDUNDANCY_10 = 0, /**< 10% redundancy */
    RDFT_REDUNDANCY_20 = 1, /**< 20% redundancy */
    RDFT_REDUNDANCY_40 = 2, /**< 40% redundancy */
    RDFT_REDUNDANCY_70 = 3, /**< 70% redundancy */
};

constexpr float F_PI = ((float)M_PI);
constexpr float F_2PI = ((float)(M_PI + M_PI));

#endif