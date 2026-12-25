@echo off
cd /d "%~dp0"
set "MODARG="
if exist mod\build\libs\godless-1.0.0.jar set "MODARG=-DGODLESS_MOD_JAR=mod/build/libs/godless-1.0.0.jar"
cmake -S . -B build -A x64 %MODARG% || goto :fail
cmake --build build --config Release || goto :fail
ctest --test-dir build -C Release --output-on-failure || goto :fail
echo.
echo Built: %~dp0build\Release\GodlessClient.exe
pause
exit /b 0
:fail
echo.
echo BUILD FAILED - copy the first "error" line above.
pause
exit /b 1
