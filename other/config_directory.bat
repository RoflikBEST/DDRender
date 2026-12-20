@echo off

if exist "%APPDATA%\DDRender\" (
	start explorer "%APPDATA%\DDRender\"
	exit /b
)

echo No configuration directory was found.
pause
