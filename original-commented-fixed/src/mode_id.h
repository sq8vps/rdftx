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

//---------------------------------------------------------------------------
//
//    Mailing addresses for the authors:
//
//    Barry D. Sanderson
//    1725 N. Bolton Ave.
//    Indianapolis, IN 46218  USA
//
//    Carl A. Harcourt
//    4937 W. 900 S.
//    Milroy, IN 46156  USA
//
//---------------------------------------------------------------------------

//---------------------------------------------------------------------------
//
//    Rev 30 Aug 2002 (CAH) - version 2.0, for initial PC/DOS release
//                            Developed using MS Visual C++ 6.0
//                            as a 'Win32 Console Application', ie a DOS .exe program
//                            Requires a Win32 environment for proper DOS execution
//                            This version will also build and execute unmodified on a Linux system
//
//    Rev 25 Nov 2001 (BDS) - version 1.1.0, for initial public release
//    rev 31 May 2001 (BDS) - (for pm8a case)
//
//---------------------------------------------------------------------------

//---------------------------------------------------------------------------
// application include files

#include "Wcommon.h"

//---------------------------------------------------------------------------
// variable declarations

// table of vectors used as mode id codewords

ftype    modeid1_vectors [num_ec_lvls] [NUM_TOTAL_SC] =
{
    { 3., 4.,-2.,-3., 4., 4.,-4.,-4.,},
    { 1., 4.,-3., 3.,-4., 4., 4.,-4.,},
    {-3., 4., 1.,-2., 4.,-4., 4.,-4.,},
    {-3.,-4., 2., 3.,-4.,-4., 4., 4.,}
};

ftype    modeid2_vectors [num_ec_lvls] [NUM_TOTAL_SC] =
{
    { 1., 4.,-3., 3.,-4., 4., 4.,-4.,},
    { 3.,-4.,-1., 2.,-4., 4.,-4., 4.,},
    {-1.,-4., 3.,-3., 4.,-4.,-4., 4.,},
    {-3., 4., 1.,-2., 4.,-4., 4.,-4.,}
};

