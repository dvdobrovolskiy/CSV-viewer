@echo off
setlocal
if not exist build mkdir build
rc /nologo /fo build\app.res app.rc
cl /nologo /O1 /GL /W4 /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE main.c build\app.res /link /LTCG /OPT:REF /OPT:ICF /OUT:build\csv_viewer.exe comdlg32.lib shell32.lib user32.lib gdi32.lib

