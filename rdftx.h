#ifndef RDFTX_H_
#define RDFTX_H_

#include <stddef.h>
#include <stdint.h>
#include <math.h>

typedef enum Status
{
    OK = 0, /**< Operation successful */
    BAD_PARAMETER = 1, /**< Function call parameter is incorrect */
    NO_RESOURCES = 2, /**< Not enough resources available (e.g., out of memory) */
    LIBC_ERROR = 3, /**< C library function call returned an error */
    CFEC_ERROR = 4, /**< CFEC library call returned an error */
    BAD_FORMAT = 5, /**< File has bad format or is corrupted */
    RX_FAILED = 6, /**< RDFT reception failed */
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