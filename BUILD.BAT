@echo off
setlocal
cd /d "%~dp0"
rem SPDX-License-Identifier: GPL-3.0-or-later
if not defined VCPKG_ROOT (echo Run SETUP_AND_BUILD.BAT first. & exit /b 1)
if not defined ONNXRUNTIME_ROOT (echo ONNX SDK missing. Run SETUP_AND_BUILD.BAT. & exit /b 1)
if not defined PDFIUM_ROOT (echo PDFium SDK missing. Run SETUP_AND_BUILD.BAT. & exit /b 1)
if not defined TSK_ROOT (echo TSK is mandatory. Run SETUP_AND_BUILD.BAT. & exit /b 1)
if not exist "%TSK_ROOT%\lib\libtsk.lib" (echo TSK library missing. & exit /b 1)
if not exist "models\nsfw.onnx" (echo ONNX model missing. & exit /b 1)
if not exist "models\nsfw.provenance.txt" (echo Model provenance missing. & exit /b 1)
if exist portable-2.0.6\BUILD_COMPLETE.txt del /q portable-2.0.6\BUILD_COMPLETE.txt
"%VCPKG_ROOT%\vcpkg.exe" install libudfread:x64-windows libarchive:x64-windows sdl2:x64-windows "ffmpeg[core,avcodec,avformat,swscale,swresample]:x64-windows" || exit /b 1
cmake -S . -B build-discovering-secrets-2.0.6 -G "Visual Studio 17 2022" -A x64 -DCMAKE_TOOLCHAIN_FILE="%VCPKG_ROOT%/scripts/buildsystems/vcpkg.cmake" -DVCPKG_TARGET_TRIPLET=x64-windows -DONNXRUNTIME_ROOT="%ONNXRUNTIME_ROOT%" -DPDFIUM_ROOT="%PDFIUM_ROOT%" -DSTP_WITH_TSK=ON -DTSK_ROOT="%TSK_ROOT%" -DTSK_EXTRA_LIBRARIES="%TSK_EXTRA_LIBRARIES%" -DBUILD_TESTING=ON || exit /b 1
cmake --build build-discovering-secrets-2.0.6 --config Release || exit /b 1
ctest --test-dir build-discovering-secrets-2.0.6 -C Release --output-on-failure || exit /b 1
if not exist portable-2.0.6 mkdir portable-2.0.6
if not exist portable-2.0.6\models mkdir portable-2.0.6\models
copy /y build-discovering-secrets-2.0.6\Release\DiscoveringSecrets.exe portable-2.0.6\ || exit /b 1
copy /y build-discovering-secrets-2.0.6\Release\stp_rawprobe.exe portable-2.0.6\ || exit /b 1
copy /y build-discovering-secrets-2.0.6\Release\*.dll portable-2.0.6\ || exit /b 1
copy /y "%VCPKG_ROOT%\installed\x64-windows\bin\*.dll" portable-2.0.6\ || exit /b 1
for %%F in (LICENSE README.md PRIVACY.md THIRD_PARTY_NOTICES.md) do (copy /y "%%F" portable-2.0.6\ || exit /b 1)
copy /y tools\PrepareDestination.ps1 portable-2.0.6\ || exit /b 1
copy /y tools\ABRIR_DISCOVERING_SECRETS.bat portable-2.0.6\ || exit /b 1
copy /y tools\ZeroDestination.cs portable-2.0.6\ || exit /b 1
copy /y resources\DiscoveringSecrets.ico portable-2.0.6\ || exit /b 1
copy /y models\nsfw.onnx portable-2.0.6\models\ || exit /b 1
copy /y models\nsfw.provenance.txt portable-2.0.6\models\ || exit /b 1
if not exist portable-2.0.6\licenses mkdir portable-2.0.6\licenses
for /d %%D in ("%VCPKG_ROOT%\installed\x64-windows\share\*") do if exist "%%~fD\copyright" copy /y "%%~fD\copyright" "portable-2.0.6\licenses\%%~nxD.txt" >nul
for %%F in (LICENSE ThirdPartyNotices.txt) do if exist "%ONNXRUNTIME_ROOT%\%%F" copy /y "%ONNXRUNTIME_ROOT%\%%F" "portable-2.0.6\licenses\onnxruntime-%%F" >nul
if exist "%PDFIUM_ROOT%\LICENSE" copy /y "%PDFIUM_ROOT%\LICENSE" "portable-2.0.6\licenses\pdfium-LICENSE.txt" >nul
if exist "%PDFIUM_ROOT%\licenses" xcopy "%PDFIUM_ROOT%\licenses" "portable-2.0.6\licenses\pdfium\" /E /I /Y >nul
if exist "%TSK_ROOT%\licenses" xcopy "%TSK_ROOT%\licenses" "portable-2.0.6\licenses\tsk\" /E /I /Y >nul
 echo Compilation finished. SETUP_AND_BUILD.BAT adds the VC runtime and verifies the portable-2.0.6 package.

exit /b 0
