@echo off
setlocal

set IMAGE_NAME=pico-gb-serial-build
set SCRIPT_DIR=%~dp0

pushd "%SCRIPT_DIR%" || exit /b 1

docker build -t %IMAGE_NAME% -f docker\Dockerfile . || exit /b 1
docker run --rm -v "%CD%:/workspace" -w /workspace %IMAGE_NAME% || exit /b 1

popd
endlocal
