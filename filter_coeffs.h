#ifndef FILTER_COEFFS_H_
#define FILTER_COEFFS_H_

#define FILTER_DELAY(coeffs) ((sizeof(coeffs) / sizeof(coeffs[0]) - 1) / 2)

/**
 * @brief 4x decimation filter for 2205->551.25 Hz
 * 
 * This filter is copied from the original RDFT code. It probably does not influence the signal that much, but why not to use it.
 * It has the -3 dB point at around 204 Hz and the -50 dB point around 410 Hz.
 */
static const float RdftDownFilter2205_551[19] = 
{
    -1.07396241e-05f,
    -6.10050026e-03f,
    -1.44957371e-02f,
    -2.03427727e-02f,
    -1.22707396e-02f,
    1.97573754e-02f,
    7.64718177e-02f,
    1.44678367e-01f,
    2.00931225e-01f,
    2.22763409e-01f,
    2.00931225e-01f,
    1.44678367e-01f,
    7.64718177e-02f,
    1.97573754e-02f,
    -1.22707396e-02f,
    -2.03427727e-02f,
    -1.44957371e-02f,
    -6.10050026e-03f,
    -1.07396241e-05f,
};


/**
 * @brief Final subcarrier filter coefficients
 * 
 * This filter is also taken from the RDFT code. It influences the signal very much. This is a very sharp filter with
 * extremely high stop band attenuation. In RDFT it is used before 2x decimation, but we don't do the decimation here.
 * Apparently it alone has the -3 dB point around 101 Hz. Assuming that the pulse shape is a raised cosine
 * with beta factor = 1/3, the single-side bandwidth should be 81.67 Hz. The RDFT code says it passes "0-85.546 Hz" though.
 * Probably the author wanted to pass the entire main lobe unattenuated and attenuate everyting else as much as possible.
 */
static const float RdftFilter551[29] = 
{
    -2.21853419e-03f,
    -3.77976820e-03f,
    3.19065740e-03f,
    8.81985816e-03f,
    1.98192350e-03f,
    -1.53877143e-02f,
    -1.52902974e-02f,
    1.48003218e-02f,
    3.79857957e-02f,
    3.86646550e-03f,
    -6.48198904e-02f,
    -6.15186847e-02f,
    8.68976493e-02f,
    3.02493176e-01f,
    4.05958084e-01f,
    3.02493176e-01f,
    8.68976493e-02f,
    -6.15186847e-02f,
    -6.48198904e-02f,
    3.86646550e-03f,
    3.79857957e-02f,
    1.48003218e-02f,
    -1.52902974e-02f,
    -1.53877143e-02f,
    1.98192350e-03f,
    8.81985816e-03f,
    3.19065740e-03f,
    -3.77976820e-03f,
    -2.21853419e-03f,
};

/**
 * @brief 4x interpolation filter for 551.25->2205 Hz
 * 
 * This is a rectangular filter with fc=150 Hz, N=29, Hamming window.
 */
static const float RdftUpFilter551_2205[29] = 
{
    -0.000585166f,
    -0.001606941f,
    -0.003217505f,
    -0.005418670f,
    -0.007489395f,
    -0.007948650f,
    -0.004840751f,
    0.003697594f,
    0.018739792f,
    0.039989637f,
    0.065512278f,
    0.091934407f,
    0.115084681f,
    0.130933973f,
    0.136570948f,
    0.130933973f,
    0.115084681f,
    0.091934407f,
    0.065512278f,
    0.039989637f,
    0.018739792f,
    0.003697594f,
    -0.004840751f,
    -0.007948650f,
    -0.007489395f,
    -0.005418670f,
    -0.003217505f,
    -0.001606941f,
    -0.000585166f
};

/**
 * @brief 20x interpolation filter for 2205->44100 Hz
 * 
 * This is a rectangular filter with fc=200 Hz, N=59, Hamming window.
 * It's -3 dB point is around 147 Hz.
 */
static const float RdftUpFilter2205_44100[59] = 
{
    0.002494495f,
    0.002593251f,
    0.002845627f,
    0.003255280f,
    0.003820382f,
    0.004535446f,
    0.005396815f,
    0.006397173f,
    0.007523720f,
    0.008767310f,
    0.010115142f,
    0.011548928f,
    0.013057695f,
    0.014619498f,
    0.016217877f,
    0.017834544f,
    0.019447553f,
    0.021040446f,
    0.022591276f,
    0.024083584f,
    0.025495424f,
    0.026812167f,
    0.028015523f,
    0.029092691f,
    0.030027213f,
    0.030808114f,
    0.031426251f,
    0.031874310f,
    0.032144973f,
    0.032234585f,
    0.032144973f,
    0.031874310f,
    0.031426251f,
    0.030808114f,
    0.030027213f,
    0.029092691f,
    0.028015523f,
    0.026812167f,
    0.025495424f,
    0.024083584f,
    0.022591276f,
    0.021040446f,
    0.019447553f,
    0.017834544f,
    0.016217877f,
    0.014619498f,
    0.013057695f,
    0.011548928f,
    0.010115142f,
    0.008767310f,
    0.007523720f,
    0.006397173f,
    0.005396815f,
    0.004535446f,
    0.003820382f,
    0.003255280f,
    0.002845627f,
    0.002593251f,
    0.002494495f
};

/**
 * @brief 10x interpolation filter for 2205->22050 Hz
 * 
 * This is a rectangular filter with fc=500 Hz, N=59, Hamming window.
 * It's -3 dB point is around 378 Hz.
 */
static const float RdftUpFilter2205_22050[59] = 
{
    -0.000839975f,
    -0.000804305f,
    -0.000784744f,
    -0.000761731f,
    -0.000706500f,
    -0.000583380f,
    -0.000353250f,
    0.000023013f,
    0.000589133f,
    0.001385384f,
    0.002446285f,
    0.003801752f,
    0.005470196f,
    0.007463125f,
    0.009774783f,
    0.012390213f,
    0.015279499f,
    0.018397764f,
    0.021692079f,
    0.025094555f,
    0.028528098f,
    0.031913315f,
    0.035163905f,
    0.038194720f,
    0.040921764f,
    0.043270243f,
    0.045172270f,
    0.046572612f,
    0.047429848f,
    0.047718661f,
    0.047429848f,
    0.046572612f,
    0.045172270f,
    0.043270243f,
    0.040921764f,
    0.038194720f,
    0.035163905f,
    0.031913315f,
    0.028528098f,
    0.025094555f,
    0.021692079f,
    0.018397764f,
    0.015279499f,
    0.012390213f,
    0.009774783f,
    0.007463125f,
    0.005470196f,
    0.003801752f,
    0.002446285f,
    0.001385384f,
    0.000589133f,
    0.000023013f,
    -0.000353250f,
    -0.000583380f,
    -0.000706500f,
    -0.000761731f,
    -0.000784744f,
    -0.000804305f,
    -0.000839975f
};

/**
 * @brief 10x interpolation filter for 2205->11025 Hz
 * 
 * This is a rectangular filter with fc=400 Hz, N=29, Hamming window.
 * It's -3 dB point is around 325 Hz.
 */
static const float RdftUpFilter2205_11025[29] = 
{
    -0.000115773f,
    0.000500307f,
    0.001622206f,
    0.003746098f,
    0.007325427f,
    0.012685461f,
    0.019937841f,
    0.028936469f,
    0.039258223f,
    0.050236026f,
    0.061025008f,
    0.070696226f,
    0.078363460f,
    0.083289344f,
    0.084987355f,
    0.083289344f,
    0.078363460f,
    0.070696226f,
    0.061025008f,
    0.050236026f,
    0.039258223f,
    0.028936469f,
    0.019937841f,
    0.012685461f,
    0.007325427f,
    0.003746098f,
    0.001622206f,
    0.000500307f,
    -0.000115773f
};

constexpr size_t RDFT_FILTER_DELAY_11025 = 5 * FILTER_DELAY(RdftDownFilter2205_551) + 20 * FILTER_DELAY(RdftFilter551) + 5 * FILTER_DELAY(RdftUpFilter551_2205) + FILTER_DELAY(RdftUpFilter2205_11025);
constexpr size_t RDFT_FILTER_DELAY_22050 = 10 * FILTER_DELAY(RdftDownFilter2205_551) + 40 * FILTER_DELAY(RdftFilter551) + 10 * FILTER_DELAY(RdftUpFilter551_2205) + FILTER_DELAY(RdftUpFilter2205_22050);
constexpr size_t RDFT_FILTER_DELAY_44100 = 20 * FILTER_DELAY(RdftDownFilter2205_551) + 80 * FILTER_DELAY(RdftFilter551) + 20 * FILTER_DELAY(RdftUpFilter551_2205) + FILTER_DELAY(RdftUpFilter2205_44100);

#endif