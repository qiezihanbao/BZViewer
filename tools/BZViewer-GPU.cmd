@echo off
setlocal
set "FLUXENT_FORCE_WARP=0"
set "BZ_DIRECT_GPU=1"
start "" "%~dp0BZViewer.exe" %*
endlocal
