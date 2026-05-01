FROM ubuntu:22.04

ARG DEBIAN_FRONTEND=noninteractive
ARG PICO_SDK_VERSION=1.4.0

RUN apt-get update \
    && apt-get install -y --no-install-recommends \
        ca-certificates \
        cmake \
        g++ \
        gcc-arm-none-eabi \
        git \
        libnewlib-arm-none-eabi \
        libstdc++-arm-none-eabi-newlib \
        make \
        ninja-build \
        python3 \
    && rm -rf /var/lib/apt/lists/*

RUN git clone --depth 1 --branch ${PICO_SDK_VERSION} https://github.com/raspberrypi/pico-sdk.git /opt/pico-sdk \
    && git -C /opt/pico-sdk submodule update --init lib/tinyusb lib/lwip

ENV PICO_SDK_PATH=/opt/pico-sdk

WORKDIR /workspace

CMD ["bash", "scripts/build-firmware-docker.sh"]
