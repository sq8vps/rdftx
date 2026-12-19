@rem  --------------------------------------------------------
@rem  %1 is received input filename
@rem  %2 is filename for stdout to be written to
@rem
@rem  output of this batch file is the file originally 
@rem  encoded by the transmit side programs
@rem  --------------------------------------------------------

@  IF "%1"=="" GOTO USEAGE
@  IF "%2"=="" GOTO USEAGE
@IF NOT EXIST %1 GOTO FNF
WAV2BIN %1 12 > %2

@DEL *.TMP
@TYPE %2
@GOTO END

:FNF
@ECHO Could not find file %1
:USEAGE
@  ECHO Two parameters are required.
@  ECHO  First is the data file name (the wav file to be demodulated
@  ECHO    and decoded)
@  ECHO  Second is the name of the file in which to put the text output
@  ECHO    from the demodulation and decoding operations
:END
