@cd /d "%~dp0"
@if     "%1"=="tidy"    for /D /R %%i in (.trash;.saves;.history) do @if exist "%%i" rd /q /s "%%i"
@if     "%1"=="tidy"    for /R %%i in (saves\*.sav;*.output.txt;*.workspace.lua;*.preferences.lua;*.network.lua;*.thumbnails.lua) do del /q "%%i"
@if     "%1"=="tidy"    del /Q *.exe *.obj *.pdb *.ilk *.dll >nul 2>nul & exit /b
@if     "%1"=="release" %0 /Ox /Oy /MT /DNDEBUG /GL /GF

@rem Detect platform target (x86, x64 or arm64). We'll use the Developer Prompt's if we're in one, else this machine's
@set ARCH=%VSCMD_ARG_TGT_ARCH%
@if "%ARCH%"=="" set ARCH=%PROCESSOR_ARCHITECTURE%
@if defined PROCESSOR_ARCHITEW6432 if "%VSCMD_ARG_TGT_ARCH%"=="" set ARCH=%PROCESSOR_ARCHITEW6432%
@if /i "%ARCH%"=="AMD64" set ARCH=x64
@if /i "%ARCH%"=="ARM64" set ARCH=arm64

@rem Find Visual Studio (via vswhere, which is shipped with it) and set it up for that target
@where cl >nul 2>nul || (
  for /f "usebackq delims=" %%v in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -prerelease -property installationPath`) do @call "%%v\VC\Auxiliary\Build\vcvarsall.bat" %ARCH% >nul
  @where cl >nul 2>nul || (echo no Visual Studio C++ tools found & pause & exit /b 1)
)

@rem @todo: clang and gcc
@rem @todo: x64 should use /arch:AVX to improve legacy compatibility
@if /i "%ARCH%"=="x64" set FLAGS=/arch:AVX

@if not exist "SDL3.dll"       copy editor\3rd\SDL3\%ARCH%\*.dll /y >nul
@if not exist "SDL3_ttf.dll"   copy editor\3rd\SDL3_ttf\%ARCH%\*.dll /y >nul
@rem shrink binary
@set OPTSIZE=/Gy /Gw && set OPTLINK=/OPT:REF /OPT:ICF
@rem C²'s flags (editor\3rd\c2: its Make.bat): an 8 MB stack (its compiler recurses deep; Windows gives 1 MB); MIR's NDEBUG is in editor\c2_mir.c, c2_gen.c
cl %OPTSIZE% %* replay.c editor\editor.c editor\c2_mir.c editor\c2_gen.c editor\c2_lua.c %FLAGS% -I. -Ieditor\3rd editor\3rd\SDL3\%ARCH%\SDL3.lib editor\3rd\SDL3_ttf\%ARCH%\SDL3_ttf.lib /nologo /MP /link /STACK:8388608 %OPTLINK%
