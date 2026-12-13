#!/usr/bin/env bash
# Build the native Windows settings launcher (no Developer Command Prompt needed).
set -e
cd "$(dirname "$0")/.."
VS="C:/Program Files (x86)/Microsoft Visual Studio/18/BuildTools"
MSVC="$VS/VC/Tools/MSVC/14.52.37025"
SDK="C:/Program Files (x86)/Windows Kits/10"
SDKV="10.0.26100.0"
export INCLUDE="$MSVC/include;$SDK/Include/$SDKV/ucrt;$SDK/Include/$SDKV/um;$SDK/Include/$SDKV/shared;$SDK/Include/$SDKV/winrt"
export LIB="$MSVC/lib/x64;$SDK/Lib/$SDKV/ucrt/x64;$SDK/Lib/$SDKV/um/x64"
export PATH="$MSVC/bin/Hostx64/x64:$SDK/bin/$SDKV/x64:$PATH"
# Git Bash (MSYS) rewrites /xxx arguments as paths; disable that so MSVC flags pass through.
export MSYS2_ARG_CONV_EXCL='*'
CL="$MSVC/bin/Hostx64/x64/cl.exe"
mkdir -p build/bin
"$CL" /nologo /std:c++17 /utf-8 /EHsc /DUNICODE /D_UNICODE /W3 \
    tools/launcher/launcher.cpp \
    /Fo:build/launcher.obj /Fe:build/bin/d2k-settings.exe \
    /link user32.lib gdi32.lib comctl32.lib shell32.lib shlwapi.lib /SUBSYSTEM:WINDOWS
echo "built: build/bin/d2k-settings.exe"
