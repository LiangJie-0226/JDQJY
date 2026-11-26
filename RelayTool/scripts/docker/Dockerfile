# 香橙派 arm64 安装包构建镜像：在 Windows（Docker Desktop/WSL2）或任意 x86 机器上产出 arm64 .deb。
# --platform=linux/arm64 使容器运行在 qemu 用户态模拟下（Docker Desktop 自动启用 binfmt），
# 容器内的 apt/Qt/编译产物全部是 arm64，与真机环境一致，无需手工配置交叉工具链。
# 版本号经 --build-arg VER=1.0.0 传入（见 scripts/package-deb.ps1）。
# 基础镜像走 DaoCloud 国内镜像（Docker Hub 在国内常被 DNS 污染直连不可达；可按网络环境换回 debian:12）。
# 用 Debian 12（Qt 6.4）：qt6-quickcontrols2-dev / qt6-concurrent-dev 等包名齐全；
# Ubuntu 22.04 缺这两个包，勿用 jammy 做基础。
FROM --platform=linux/arm64 docker.m.daocloud.io/library/debian:13
ARG DEBIAN_FRONTEND=noninteractive
ARG VER=1.0.0
# apt 换阿里云源加速（qemu 模拟下下载慢）；bookworm 用 deb822 格式 sources，两个位置都替换；层缓存后重复构建秒级进入编译
# Debian 的 Qt6 拆包规则：QuickControls2/Concurrent 无独立 -dev 包（头文件分别在
# qt6-declarative-dev / qt6-base-dev 内），QML 运行模块按 qml6-module-* 单独装。
RUN set -e \
    && apt-get update \
    && apt-get install -y --no-install-recommends -o Acquire::Retries=8 \
        g++ make qt6-base-dev qt6-declarative-dev qt6-l10n-tools \
        qml6-module-qtquick-controls qml6-module-qtquick-templates \
        qml6-module-qtquick-layouts qml6-module-qtquick-window \
        qml6-module-qtqml-workerscript qml6-module-qt-labs-folderlistmodel \
        binutils dpkg-dev file findutils \
    && rm -rf /var/lib/apt/lists/*
ENV LANG=C.UTF-8 LC_ALL=C.UTF-8
WORKDIR /src
# 构建上下文为 RelayTool/（.dockerignore 控制内容）
COPY . /src
RUN chmod +x scripts/package-deb.sh && ./scripts/package-deb.sh "$VER"
