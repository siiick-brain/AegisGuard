FROM debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e AS build

RUN apt-get update \
    && apt-get install --no-install-recommends -y \
        ca-certificates \
        cmake \
        g++ \
        libasio-dev \
        libssl-dev \
        ninja-build \
    && rm -rf /var/lib/apt/lists/*

WORKDIR /src
COPY . .

RUN cmake -S . -B /build -G Ninja \
        -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_TESTING=OFF \
        -DAG_BUILD_BENCHMARKS=OFF \
    && cmake --build /build --target aegisguard_server --parallel 2

FROM debian:bookworm-slim@sha256:e67eeead736ff7bbe258ef088bff683635c561b1fcfefad0806c1df4ab49ce0e AS runtime

RUN apt-get update \
    && apt-get install --no-install-recommends -y libssl3 \
    && rm -rf /var/lib/apt/lists/*

COPY --from=build --chown=65532:65532 \
    /build/server/aegisguard_server /usr/local/bin/aegisguard_server

USER 65532:65532
WORKDIR /

EXPOSE 18443/tcp 18444/tcp
STOPSIGNAL SIGTERM

HEALTHCHECK --interval=30s --timeout=3s --start-period=5s --retries=3 \
    CMD ["/usr/local/bin/aegisguard_server", "--config", "/etc/aegisguard/server.json", "--healthcheck"]

ENTRYPOINT ["/usr/local/bin/aegisguard_server"]
CMD ["--config", "/etc/aegisguard/server.json"]
