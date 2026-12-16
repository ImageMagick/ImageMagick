@echo off

set "SCRIPT_DIR=%~dp0"
set "EXECUTION_DIR=%cd%"

call "%SCRIPT_DIR%find-bash.cmd"

call set "RELATIVE_PATH=%%SCRIPT_DIR:%EXECUTION_DIR%=%%"
call set "LINUX_PATH=%RELATIVE_PATH:\=/%"

%BASH% -c "./%LINUX_PATH%/../shared/download-dependencies.sh --dependencies-artifact %1"