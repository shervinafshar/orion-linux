FROM fedora:latest
RUN dnf install -y sudo git curl shadow-utils gtk4 libadwaita webkitgtk6.0 libsoup3 libsecret vulkan-loader graphene weston xorg-x11-server-Xvfb dejavu-sans-fonts mesa-vulkan-drivers dbus-x11 procps-ng && dnf clean all
RUN useradd -m -u 1001 -s /bin/bash devbox \
    && echo "devbox ALL=(ALL:ALL) NOPASSWD:ALL" > /etc/sudoers.d/devbox \
    && chmod 0440 /etc/sudoers.d/devbox
USER devbox
