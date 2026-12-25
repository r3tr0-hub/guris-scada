@echo off
setlocal
chcp 65001 >nul
pushd "%~dp0" || exit /b 1
echo Проверка установки SCADA 0.1.43 на этом компьютере.
echo Проверяются ZBC2, чтение XML и локальный файл AUTO.
echo Связь с принтером и печать не используются.
if not exist "workflows\labels\Label.exe" goto failed
workflows\videojet\Videojet.exe verifytest >nul
if errorlevel 1 goto failed
echo.
echo CHECK OK
echo Локальная проверка прошла. Файл на принтере проверяется в SCADA.
popd
pause
exit /b 0
:failed
echo.
echo CHECK FAILED
echo Проверьте комплектность папок workflows\labels, workflows\videojet и local\cdek\jobs.
popd
pause
exit /b 1
