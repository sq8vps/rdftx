#ifndef MOD_H_
#define MOD_H_

#include "rdftx.h"

struct RdftMod;

/**
 * @brief Initialize RDFT modulator
 * @param sampleRate Sample rate (Hz)
 * @param **mod Pointer to where the RDFT modulator instance will be returned
 * @return Status code
 */
Status RdftModInit(uint32_t sampleRate, struct RdftMod **mod);

/**
 * @brief Destroy RDFT modulator
 * @param *mod RDFT modulator instance
 */
void RdftModDestroy(struct RdftMod *mod);

/**
 * @brief Modulate RDFT signal
 * @param *mod RDFT modulator instance
 * @param *symbol Table of \a RDFT_SC_COUNT symbols with values from 0 to \a RDFT_PHASE_COUNT-1
 * @param *s Pointer to where the resulting sample will be returned
 * @return \a true if \a *symbol table needs to be updated before the next call, that is, a symbol duration passed
 */
bool RdftModulate(struct RdftMod *mod, const size_t *symbol, float *s);

/**
 * @brief Finish RDFT signal modulation
 * @param *mod RDFT modulator instance
 * @param *s Pointer to where the resulting sample will be returned
 * @return \a true if all samples were transmitted and the transmission should be concluded
 */
bool RdftFinishModulation(struct RdftMod *mod, float *s);

/**
 * @brief Get RDFT modulator delay
 * @param *mod RDFT modulator instance
 * @return Delay in output samples due to internal processing
 */
size_t RdftModDelay(const struct RdftMod *mod);

/**
 * @brief Get RDFT modulator samples per symbol
 * @param *mod RDFT modulator instance
 * @return Number of output samples per symbol
 */
size_t RdftModSamplesPerSymbol(const struct RdftMod *mod);

#endif