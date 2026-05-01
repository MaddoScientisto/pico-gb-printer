@echo off
setlocal

set IMAGE_NAME=pico-gb-serial-build
set SCRIPT_DIR=%~dp0

pushd "%SCRIPT_DIR%" || exit /b 1

docker build -t %IMAGE_NAME% -f docker\Dockerfile . || exit /b 1
docker run --rm -v "%CD%:/workspace" -w /workspace %IMAGE_NAME% bash -lc "tr -d '\r' < scripts/build-firmware-docker.sh > /tmp/build-firmware-docker.sh && bash /tmp/build-firmware-docker.sh" || exit /b 1

popd
endlocal
