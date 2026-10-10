# Pin image digests for exact reproduction before long-running unattended batches.
FROM node:24.21.0-bookworm-slim AS node
FROM ubuntu:24.04@sha256:534baea6a22c03a63003dbc8dbe78fe34bc0d7e595d9a9dc9834884ff530eb55
COPY --from=node /usr/local/ /usr/local/
RUN dpkg --add-architecture i386 \
    && apt-get update && apt-get install -y --no-install-recommends \
    ca-certificates git python3 ripgrep cmake ninja-build curl \
    gcc-14 g++-14 gcc-14-multilib g++-14-multilib linux-libc-dev:i386 \
    && rm -rf /var/lib/apt/lists/*
RUN npm install -g --ignore-scripts @earendil-works/pi-coding-agent@1.0.0
RUN useradd --create-home --uid 1001 agent \
    && mkdir -p /workspace /home/agent/.pi/agent \
    && chown -R agent:agent /workspace /home/agent
USER agent
ENV CC=gcc-14 CXX=g++-14 HOME=/home/agent PI_OFFLINE=1
RUN git config --global safe.directory /workspace
WORKDIR /workspace
ENTRYPOINT []
