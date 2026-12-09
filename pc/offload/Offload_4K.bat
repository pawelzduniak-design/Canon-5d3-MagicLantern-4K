@echo off
rem Offloads the 4K RAW clips from the camera's cards and converts them to CinemaDNG (DaVinci Resolve): offload.py
rem Without parameters: waits for cards, copies, converts, waits for the next ones (Ctrl+C ends).
rem Parameters as offload.py, e.g. --list (only list the clips), --mlv (also an MLV for MLV App), --dest D:\Films
chcp 65001 > nul
title Offload 4K RAW
python "%~dp0offload.py" %*
echo.
pause
