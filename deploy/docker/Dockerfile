FROM ubuntu:24.04 AS build
RUN apt-get update && apt-get install -y --no-install-recommends \
    g++ cmake make libgrpc++-dev libprotobuf-dev protobuf-compiler protobuf-compiler-grpc
WORKDIR /src
COPY . .
RUN cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DTICKSTORE_WITH_GRPC=ON \
    && cmake --build build -j"$(nproc)"

FROM ubuntu:24.04
RUN apt-get update && apt-get install -y --no-install-recommends libgrpc++1.51t64 libprotobuf32t64 \
    && useradd --uid 10001 tickstore
COPY --from=build /src/build/tsctl /src/build/tsnode /usr/local/bin/
USER 10001
ENTRYPOINT ["tsnode"]
