@echo off
REM Builds the Summit Master VST3 for FL Studio (Windows, 64-bit).
REM Needs: Visual Studio 2022 or newer with "Desktop development with C++", CMake 3.22+, Git.
setlocal
cd /d "%~dp0"

cmake -B build -A x64 -DCMAKE_BUILD_TYPE=Release || goto :error
cmake --build build --config Release --target SummitMaster_VST3 --parallel || goto :error

echo.
echo Running DSP self-tests...
cmake --build build --config Release --target summit_dsp_tests --parallel || goto :error
build\Release\summit_dsp_tests.exe --fast || echo WARNING: some DSP tests failed - see output above

echo.
echo ===================================================================
echo  Built: build\SummitMaster_artefacts\Release\VST3\Summit Master.vst3
echo.
echo  Install: copy the whole "Summit Master.vst3" folder to
echo     C:\Program Files\Common Files\VST3\
echo  (run install_windows.bat as Administrator to do this for you)
echo ===================================================================
goto :eof

:error
echo Build failed.
exit /b 1
