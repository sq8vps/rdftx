rem  --------------------------------------------------------
rem  %1 is received input filename
rem
rem  output of this batch file is the file originally 
rem  produced by the run_tx.bat file
rem  --------------------------------------------------------

wav2bin %1

call cln_rx.bat
