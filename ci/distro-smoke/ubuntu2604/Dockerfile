FROM ubuntu:26.04
RUN apt-get update && DEBIAN_FRONTEND=noninteractive apt-get install -y --no-install-recommends sudo git curl ca-certificates libgtk-4-1 libadwaita-1-0 libwebkitgtk-6.0-4 libsoup-3.0-0 libsecret-1-0 libcurl4t64 libvulkan1 libgraphene-1.0-0 weston xvfb fonts-dejavu-core mesa-vulkan-drivers dbus-x11 procps && rm -rf /var/lib/apt/lists/*
RUN useradd -m -u 1001 -s /bin/bash devbox \
    && echo "devbox ALL=(ALL:ALL) NOPASSWD:ALL" > /etc/sudoers.d/devbox \
    && chmod 0440 /etc/sudoers.d/devbox
USER devbox
