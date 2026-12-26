#ifndef MOD_H_
#define MOD_H_

#include "rdftx.h"

struct RdftModem;
struct RdftDemod;

/**
 * @brief Initialize RDFT modem
 * @param sampleRate Sample rate (Hz)
 * @param slope Frequency slope/scaling: generally 1, might be other than 1 in the demodulator
 * @param offset Frequency offset (Hz): generally 0, might be other than 0 in the demodulator
 * @param drift Frequency drift (Hz/s): generally 0, might be other than 0 in the demodulator
 * @param **mod Pointer to where the RDFT modem instance will be returned
 * @return Status code
 */
Status RdftModemInit(uint32_t sampleRate, float slope, float offset, float drift, struct RdftModem **rdftMod);

/**
 * @brief Destroy RDFT modem
 * @param *mod RDFT modem instance
 */
void RdftModemDestroy(struct RdftModem *mod);

/**
 * @brief Modulate RDFT signal
 * @param *mod RDFT modem instance
 * @param *symbol Table of \a RDFT_SC_COUNT symbols with values from 0 to \a RDFT_PHASE_COUNT-1
 * @param *s Pointer to where the resulting sample will be returned
 * @return \a true if \a *symbol table needs to be updated before the next call, that is, a symbol duration passed
 */
bool RdftModulate(struct RdftModem *mod, const size_t *symbol, float *s);

/**
 * @brief Finish RDFT signal modulation
 * @param *mod RDFT modem instance
 * @param *s Pointer to where the resulting sample will be returned
 * @return \a true if all samples were transmitted and the transmission should be concluded
 */
bool RdftFinishModulation(struct RdftModem *mod, float *s);

/**
 * @brief Demodulate RDFT signal
 * @param *mod RDFT modem instance
 * @param sample Input signal sample
 * @param *phase Table of \a RDFT_SC_COUNT elements to be filled with the demodulated phases (rad)
 * @note This function performs a raw demodulation, sample by sample
 */
void RdftDemodulate(struct RdftModem *mod, float sample, float *phase);

/**
 * @brief Get RDFT modem delay
 * @param *mod RDFT modem instance
 * @param tx \a true for transmission (modulation), \a false for reception (demodulation)
 * @return Delay in output samples due to internal processing
 */
size_t RdftModemDelay(const struct RdftModem *mod, bool tx);

/**
 * @brief Get RDFT modem samples per symbol
 * @param *mod RDFT modem instance
 * @return Number of output samples per symbol
 */
size_t RdftModemSamplesPerSymbol(const struct RdftModem *mod);

/**
 * @brief Get RDFT modulator symbol shaping (windowing) table
 * @param samples Number of samples per symbol
 * @param symbol Symbol number
 * @param *table Target table with \a samples elements
 * @return Status code
 */
Status RdftGetModShapingTable(size_t samples, size_t symbol, float *table);

#endif