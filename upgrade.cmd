@echo off
setlocal
call "%~dp0board.cmd" dependencies %*
exit /b %errorlevel%
