@echo off
setlocal
set "FLUXENT_FORCE_WARP=1"
start "" "%~dp0BZViewer.exe" %*
endlocal
