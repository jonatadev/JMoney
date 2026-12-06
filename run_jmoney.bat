@echo off
title JMONEY // JMONEY BANK S.A. [ULTRA-LEDGER ^& SISBACEN v2.10.04]
chcp 65001 >nul
if exist "build\jmoney.exe" (
    "build\jmoney.exe" %*
) else (
    echo [JMONEY] Compiling C++23 binary...
    set "PATH=C:\msys64\ucrt64\bin;%PATH%"
    cmake -B build -G "MinGW Makefiles"
    cmake --build build
    "build\jmoney.exe" %*
)

