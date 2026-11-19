//---------------------------------------------------------------------------
//
//    definitions used by Wyman digital communications programs
//
//    Copyright (C) 2002  Barry D. Sanderson
//    Copyright (C) 2002  Carl A. Harcourt
//
//    This program is free software; you can redistribute it and/or modify
//    it under the terms of the GNU General Public License as published by
//    the Free Software Foundation; either version 2 of the License, or
//    (at your option) any later version.
//
//    This program is distributed in the hope that it will be useful,
//    but WITHOUT ANY WARRANTY; without even the implied warranty of
//    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.
//
//---------------------------------------------------------------------------


#ifndef MAP_H_
#define MAP_H_

#include "config.h"

/**
 * @brief Outer code-encoded symbols to modulation symbols mapping
 * @note This is strictly coupled with the outer code properties, the inner code properties, and the number of subcarriers
 * @note I don't know how this was derived. This comes straight from the original source.
 */
static const size_t RdftOuterToSymbol[RDFT_OUTER_BLOCK_SIZE + 1][RDFT_INNER_DATA_SIZE] =
{
    {0, 0, 0, 0},  {0, 0, 0, 8},  {0, 0, 8, 0},  {0, 0, 8, 8},  // this entry is for symbol #     0
    {0, 8, 0, 0},  {0, 8, 0, 8},  {0, 8, 8, 0},  {0, 8, 8, 8},
    {8, 0, 0, 0},  {8, 0, 0, 8},  {8, 0, 8, 0},  {8, 0, 8, 8},
    {8, 8, 0, 0},  {8, 8, 0, 8},  {8, 8, 8, 0},  {8, 8, 8, 8},

    {0, 0, 0, 4},  {0, 0, 4, 0},  {0, 0, 4, 8},  {0, 0, 8, 4},  // this entry is for symbol #    16
    {0, 4, 0, 0},  {0, 4, 0, 8},  {0, 4, 8, 0},  {0, 4, 8, 8},
    {0, 8, 0, 4},  {0, 8, 4, 0},  {0, 8, 4, 8},  {0, 8, 8, 4},
    {4, 0, 0, 0},  {4, 0, 0, 8},  {4, 0, 8, 0},  {4, 0, 8, 8},

    {4, 8, 0, 0},  {4, 8, 0, 8},  {4, 8, 8, 0},  {4, 8, 8, 8},  // this entry is for symbol #    32
    {8, 0, 0, 4},  {8, 0, 4, 0},  {8, 0, 4, 8},  {8, 0, 8, 4},
    {8, 4, 0, 0},  {8, 4, 0, 8},  {8, 4, 8, 0},  {8, 4, 8, 8},
    {8, 8, 0, 4},  {8, 8, 4, 0},  {8, 8, 4, 8},  {8, 8, 8, 4},

    {2, 2, 0, 0},  {2, 2, 0, 8},  {2, 2, 8, 0},  {2, 2, 8, 8},  // this entry is for symbol #    48
    {2, 0, 2, 0},  {2, 0, 2, 8},  {2, 0, 0, 2},  {2, 0, 0, 6},
    {2, 0, 6, 0},  {2, 0, 6, 8},  {2, 0, 8, 2},  {2, 0, 8, 6},
    {2, 6, 0, 0},  {2, 6, 0, 8},  {2, 6, 8, 0},  {2, 6, 8, 8},

    {2, 8, 2, 0},  {2, 8, 2, 8},  {2, 8, 0, 2},  {2, 8, 0, 6},  // this entry is for symbol #    64
    {2, 8, 6, 0},  {2, 8, 6, 8},  {2, 8, 8, 2},  {2, 8, 8, 6},
    {0, 2, 2, 0},  {0, 2, 2, 8},  {0, 2, 0, 2},  {0, 2, 0, 6},
    {0, 2, 6, 0},  {0, 2, 6, 8},  {0, 2, 8, 2},  {0, 2, 8, 6},

    {0, 0, 2, 2},  {0, 0, 2, 6},  {0, 0, 4, 4},  {0, 0, 6, 2},  // this entry is for symbol #    80
    {0, 0, 6, 6},  {0, 4, 0, 4},  {0, 4, 4, 0},  {0, 4, 4, 4},
    {0, 4, 4, 8},  {0, 4, 8, 4},  {0, 6, 2, 0},  {0, 6, 2, 8},
    {0, 6, 0, 2},  {0, 6, 0, 6},  {0, 6, 6, 0},  {0, 6, 6, 8},

    {0, 6, 8, 2},  {0, 6, 8, 6},  {0, 8, 2, 2},  {0, 8, 2, 6},  // this entry is for symbol #    96
    {0, 8, 4, 4},  {0, 8, 6, 2},  {0, 8, 6, 6},  {4, 0, 0, 4},
    {4, 0, 4, 0},  {4, 0, 4, 4},  {4, 0, 4, 8},  {4, 0, 8, 4},
    {4, 4, 0, 0},  {4, 4, 0, 4},  {4, 4, 0, 8},  {4, 4, 4, 0},

    {4, 4, 4, 8},  {4, 4, 8, 0},  {4, 4, 8, 4},  {4, 4, 8, 8},  // this entry is for symbol #   112
    {4, 8, 0, 4},  {4, 8, 4, 0},  {4, 8, 4, 4},  {4, 8, 4, 8},
    {4, 8, 8, 4},  {6, 2, 0, 0},  {6, 2, 0, 8},  {6, 2, 8, 0},
    {6, 2, 8, 8},  {6, 0, 2, 0},  {6, 0, 2, 8},  {6, 0, 0, 2},

    {6, 0, 0, 6},  {6, 0, 6, 0},  {6, 0, 6, 8},  {6, 0, 8, 2},  // this entry is for symbol #   128
    {6, 0, 8, 6},  {6, 6, 0, 0},  {6, 6, 0, 8},  {6, 6, 8, 0},
    {6, 6, 8, 8},  {6, 8, 2, 0},  {6, 8, 2, 8},  {6, 8, 0, 2},
    {6, 8, 0, 6},  {6, 8, 6, 0},  {6, 8, 6, 8},  {6, 8, 8, 2},

    {6, 8, 8, 6},  {8, 2, 2, 0},  {8, 2, 2, 8},  {8, 2, 0, 2},  // this entry is for symbol #   144
    {8, 2, 0, 6},  {8, 2, 6, 0},  {8, 2, 6, 8},  {8, 2, 8, 2},
    {8, 2, 8, 6},  {8, 0, 2, 2},  {8, 0, 2, 6},  {8, 0, 4, 4},
    {8, 0, 6, 2},  {8, 0, 6, 6},  {8, 4, 0, 4},  {8, 4, 4, 0},

    {8, 4, 4, 4},  {8, 4, 4, 8},  {8, 4, 8, 4},  {8, 6, 2, 0},  // this entry is for symbol #   160
    {8, 6, 2, 8},  {8, 6, 0, 2},  {8, 6, 0, 6},  {8, 6, 6, 0},
    {8, 6, 6, 8},  {8, 6, 8, 2},  {8, 6, 8, 6},  {8, 8, 2, 2},
    {8, 8, 2, 6},  {8, 8, 4, 4},  {8, 8, 6, 2},  {8, 8, 6, 6},

    {2, 2, 4, 0},  {2, 2, 4, 8},  {2, 2, 8, 4},  {2, 0, 2, 4},  // this entry is for symbol #   176
    {2, 0, 4, 2},  {2, 0, 6, 4},  {2, 4, 2, 0},  {2, 4, 2, 8},
    {2, 4, 0, 2},  {2, 4, 0, 6},  {2, 4, 6, 8},  {2, 4, 8, 2},
    {2, 4, 8, 6},  {2, 6, 0, 4},  {2, 6, 4, 0},  {2, 6, 8, 4},

    {2, 8, 2, 4},  {2, 8, 4, 2},  {2, 8, 4, 6},  {2, 8, 6, 4},  // this entry is for symbol #   192
    {0, 2, 4, 2},  {0, 2, 4, 6},  {0, 2, 6, 4},  {0, 4, 2, 2},
    {0, 4, 2, 6},  {0, 4, 6, 6},  {0, 6, 2, 4},  {0, 6, 4, 2},
    {0, 6, 4, 6},  {0, 6, 6, 4},  {4, 2, 2, 8},  {4, 2, 0, 2},

    {4, 2, 0, 6},  {4, 2, 6, 0},  {4, 2, 6, 8},  {4, 2, 8, 6},  // this entry is for symbol #   208
    {4, 0, 2, 2},  {4, 0, 2, 6},  {4, 0, 6, 2},  {4, 0, 6, 6},
    {4, 6, 2, 8},  {4, 6, 0, 2},  {4, 6, 0, 6},  {4, 6, 6, 0},
    {4, 6, 6, 8},  {4, 6, 8, 6},  {4, 8, 2, 2},  {4, 8, 2, 6},

    {4, 8, 6, 2},  {4, 8, 6, 6},  {6, 2, 4, 0},  {6, 2, 4, 8},  // this entry is for symbol #   224
    {6, 2, 8, 4},  {6, 0, 2, 4},  {6, 0, 4, 2},  {6, 0, 6, 4},
    {6, 4, 2, 0},  {6, 4, 2, 8},  {6, 4, 0, 2},  {6, 4, 0, 6},
    {6, 4, 6, 8},  {6, 4, 8, 2},  {6, 4, 8, 6},  {6, 6, 0, 4},

    {6, 6, 4, 0},  {6, 6, 8, 4},  {6, 8, 2, 4},  {6, 8, 4, 2},  // this entry is for symbol #   240
    {6, 8, 4, 6},  {6, 8, 6, 4},  {8, 2, 4, 2},  {8, 2, 4, 6},
    {8, 2, 6, 4},  {8, 4, 2, 2},  {8, 4, 2, 6},  {8, 4, 6, 6},
    {8, 6, 2, 4},  {8, 6, 4, 2},  {8, 6, 4, 6},  {8, 6, 6, 4},

    {2, 2, 2, 6},  {2, 2, 6, 2},  {2, 2, 6, 6},  {2, 6, 2, 2},  // this entry is for symbol #   256
    {2, 6, 2, 6},  {2, 6, 6, 2},  {2, 6, 6, 6},  {6, 2, 2, 2},
    {6, 2, 2, 6},  {6, 2, 6, 2},  {6, 2, 6, 6},  {6, 6, 2, 2},
    {6, 6, 2, 6},  {6, 6, 6, 2},  {2, 2, 4, 4},  {2, 4, 2, 4},

    {2, 4, 4, 2},  {2, 4, 4, 6},  {2, 4, 6, 4},  {2, 6, 4, 4},  // this entry is for symbol #   272
    {4, 2, 2, 4},  {4, 2, 4, 2},  {4, 2, 6, 4},  {4, 4, 2, 2},
    {4, 4, 2, 6},  {4, 4, 6, 2},  {4, 4, 6, 6},  {4, 6, 2, 4},
    {4, 6, 4, 6},  {4, 6, 6, 4},  {6, 2, 4, 4},  {6, 4, 4, 2},

    {6, 4, 4, 6},  {6, 4, 6, 4},  {6, 6, 4, 4},  {2, 2, 0, 4},  // this entry is for symbol #   288
    {2, 0, 4, 6},  {2, 4, 6, 0},  {2, 6, 4, 8},  {0, 2, 2, 4},
    {0, 4, 6, 2},  {4, 2, 2, 0},  {4, 2, 8, 2},  {4, 6, 2, 0},
    {4, 6, 8, 2},  {6, 2, 0, 4},  {6, 0, 4, 6},  {6, 4, 6, 0},

    {6, 6, 4, 8},  {8, 2, 2, 4},  {8, 4, 6, 2}, 
};

/**
 * @brief Constant frame identification symbols
 * @note These are modulated directly, without RS encoding
 * @attention In RDFT, the redundancy subcarriers are at the bottom and the information ones are at the top.
 * Here it doesn't matter because all symbols have the same phase shift.
 */
static const size_t RdftFrameSymbol[4][RDFT_SC_COUNT] = 
{
    {4, 4, 4, 4, 4, 4, 4, 4},       // frame1
    {7, 7, 7, 7, 7, 7, 7, 7},       // frame2
    {7, 7, 7, 7, 7, 7, 7, 7},       // frame3
    {4, 4, 4, 4, 4, 4, 4, 4},       // frame4
};

/**
 * @brief Mode identification symbols
 * @note These need to be RS encoded using the inner encoder
 * @note There is a pair of symbol sets for each mode
 */
static const size_t RdftIdSymbol[4][2][4] =
{
    {{8, 8, 0, 0},       // id1x05
    {0, 8, 8, 0}},       // id2x05
    {{0, 8, 8, 0},       // id1x10
    {0, 8, 0, 8}},       // id2x10
    {{8, 0, 8, 0},       // id1x20
    {8, 0, 0, 8}},       // id2x20
    {{0, 0, 8, 8},       // id1x40
    {8, 0, 8, 0}},       // id2x40
};

/**
 * @brief RDFT leader/trailer symbol
 * @note This is modulated directly, without RS encoding
 * @attention In RDFT, the redundancy subcarriers are at the bottom and the information ones are at the top.
 * The original software swaps this in code, but here just swap it statically.
 */
static const size_t RdftLeaderSymbol[RDFT_SC_COUNT] = {4, 4, 2, 2, 6, 6, 4, 4};

constexpr size_t RdftStartOfHeader = 0x100; /**< Start of header symbol - to be used in the code block */
constexpr size_t RdftStartOfData = 0x101; /**< Start of data symbol - to be used in the code block */
constexpr size_t RdftFiller = 0x102; /**< Filler/dummy symbol - to be used in the code block */

#endif