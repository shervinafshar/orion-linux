FROM archlinux:latest
RUN pacman -Syu --noconfirm sudo git curl gtk4 libadwaita webkitgtk-6.0 libsoup3 libsecret vulkan-icd-loader graphene weston xorg-server-xvfb ttf-dejavu vulkan-swrast dbus procps-ng && pacman -Scc --noconfirm
RUN useradd -m -u 1001 -s /bin/bash devbox \
    && echo "devbox ALL=(ALL:ALL) NOPASSWD:ALL" > /etc/sudoers.d/devbox \
    && chmod 0440 /etc/sudoers.d/devbox
USER devbox
