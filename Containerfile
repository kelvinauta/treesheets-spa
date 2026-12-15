# Base image with build tools and wxWidgets dependencies
FROM ubuntu:24.04

# Avoid interactive dialogs
ENV DEBIAN_FRONTEND=noninteractive

# Install build dependencies for TreeSheets and wxWidgets
RUN apt-get update && apt-get install -y \
    build-essential \
    cmake \
    git \
    libgtk-3-dev \
    libglu1-mesa-dev \
    libgl1-mesa-dev \
    libnotify-dev \
    libsecret-1-dev \
    libsdl2-dev \
    libjpeg-dev \
    libtiff-dev \
    libpng-dev \
    && rm -rf /var/lib/apt/lists/*

# Set working directory
WORKDIR /src
