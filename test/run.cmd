@echo off
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
cd /d "%~dp0"
set R=0
cl /nologo /utf-8 /std:c11 /W3 test_chgbal.c /Fe:test_chgbal.exe /Fo:test_chgbal.obj && .\test_chgbal.exe || set R=1
cl /nologo /utf-8 /std:c11 /W3 test_ack.c ..\src\health.c /Fe:test_ack.exe && .\test_ack.exe || set R=1
del *.obj *.exe 2>nul
exit /b %R%
