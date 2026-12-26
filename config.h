#ifndef CONFIG_H_
#define CONFIG_H_

#include <stdint.h>
#include <stddef.h>

constexpr size_t RDFT_SC_COUNT = 8; /**< Number of subcarriers */
constexpr float RDFT_FIRST_SC = 575.f; /**< First subcarrier frequency (Hz) */
constexpr float RDFT_SC_SHIFT = 230.f; /**< Frequency shift between consecutive subcarriers (Hz) */
constexpr float RDFT_BAUD_RATE = 122.5f; /**< Baud rate (Bd) */
constexpr size_t RDFT_PHASE_COUNT = 9; /**< Number of phases in PSK */
constexpr float RDFT_PHASE_STEP = 0.73945418221f; /**< PSK phase step between adjacent constellation points (rad).
This was somehow chosen by the original designers. I don't know what it is not just 2*pi/RDFT_PHASE_COUNT. */
constexpr float RDFT_MOD_BETA_FACTOR = 1.f / 3.f; /**< Modulator raised cosine windowing beta factor */
constexpr float RDFT_INITIAL_PHASE[RDFT_SC_COUNT] = {0.f, 3.14159265359f, 0.f, 0.f, 1.57079632679f, 0.f, 3.14159265359f, 0.f}; /**< Initial phases for subcarriers */
constexpr size_t RDFT_OUTER_BLOCK_SIZE = 306; /**< Number of block symbols for the outer code */
constexpr size_t RDFT_OUTER_DATA_SIZE[4] = {274, 242, 178, 92}; /**< Number of data symbols in block depending on redundancy */
constexpr size_t RDFT_OUTER_FCR = 1; /**< Outer RS code first consecutive root. Found by trial and error */
constexpr size_t RDFT_OUTER_PRIMITIVE = 5; /**< Primitive element for outer RS code construction */
constexpr size_t RDFT_INNER_BLOCK_SIZE = 8; /** Number of block symbols for the inner code = total number of subcarriers */
constexpr size_t RDFT_INNER_DATA_SIZE = 4; /**< Number of data symbols for the inner coder = number of information subcarriers */
constexpr size_t RDFT_INNER_FCR = 4; /**< Inner RS code first consecutive root. Found by trial and error */
constexpr size_t RDFT_INNER_PRIMITIVE = 3; /**< Primitive element for inner RS code construction */

constexpr size_t RDFT_LEADER_LENGTH = 74; /**< Number of leader symbols */
constexpr size_t RDFT_TRAILER_LENGTH = 37; /**< Number of trailer symbols */
constexpr size_t RDFT_MODE_ID_PAIR_COUNT = 3; /**< Number of mode ID pairs in the frame */

constexpr size_t RDFT_MAX_FILE_NAME_LENGTH = 80; /**< Maximum file name length */

constexpr size_t SAMPLE_BUFFER_SIZE = 0x100000; /**< Sample buffer size */
constexpr uint32_t DEFAULT_SAMPLE_RATE = 11025; /**< Default sample rate (Hz) */
constexpr char DEFAULT_OUTPUT_NAME[] = "out.wav"; /**< Default encoded (output) file name */

constexpr float RDFT_FREQUENCY_SLOPE_LIMIT = 0.01f; /**< Maximum frequency slope - single sided */

extern int DebugLevel; /**< Global debug level */
extern bool AllowPartialDecoding; /**< Decode regardless of how many blocks are uncorrectable */

#endif