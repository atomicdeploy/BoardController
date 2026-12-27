@echo off
setlocal
call "%~dp0board.cmd" build %*
exit /b %errorlevel%
