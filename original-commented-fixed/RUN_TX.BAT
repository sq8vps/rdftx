rem  --------------------------------------------------------
rem  %1 is transmit filename (saved in file 'b2s_in.sav')
rem  %2 is number of redundancy symbols used in bin2sym
rem
rem  output of this batch file is 'f2w_out.wav'
rem  --------------------------------------------------------

del b2s_in.sav
del f2w_out.wav

copy %1 b2s_in.sav

call b2s.bat %1 %2

modpm b2s_out.sym mod_out.flt

flt2wav mod_out.flt f2w_out.wav

call cln_tx.bat
