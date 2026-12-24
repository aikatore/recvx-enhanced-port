# recvx-hub in a container (docs/HUB.md 2.1). From the repository root:
#   docker build -f pc/hub/Dockerfile -t recvx-hub .
#   docker run -d --name recvx-hub --restart unless-stopped -p 48400:48400/udp --read-only --cap-drop ALL \
#       -v recvx-hub-data:/data recvx-hub
# The hub keeps its key (made at the first start) and its ban file in /data: a volume, so they survive the
# container. The image carries the example config (the defaults) as /etc/recvx-hub.conf with key_file and
# ban_file in /data; mount your own config over it (read-only) or append flags after the image name. Reload:
# docker kill -s HUP recvx-hub. A static musl binary in an empty image, run as nobody.
FROM alpine:3.20 AS build
RUN apk add --no-cache build-base cmake ninja git linux-headers
COPY CMakeLists.txt /src/
COPY cmake/version.cmake cmake/hardening.cmake cmake/licenses.cmake /src/cmake/
COPY pc/licenses /src/pc/licenses
COPY pc/hub /src/pc/hub
COPY pc/tests/test_hub.c pc/tests/test_hub_server.c pc/tests/fuzz_hub.c /src/pc/tests/
COPY pc/src/net/hub_proto.c pc/src/net/hub_proto.h pc/src/net/hub_hall.h pc/src/net/rdv_proto.c pc/src/net/rdv_proto.h /src/pc/src/net/
RUN cmake -S /src/pc/hub -B /b -G Ninja -DCMAKE_BUILD_TYPE=Release && cmake --build /b --target recvx-hub recvx-hub-client \
    && strip /b/recvx-hub /b/recvx-hub-client && mkdir -p /data && chown 65534:65534 /data \
    && sed -e 's|^# key_file = key|key_file = /data/key|' -e 's|^# ban_file = bans|ban_file = /data/bans|' /src/pc/hub/recvx-hub.conf.example > /recvx-hub.conf

FROM scratch
COPY --from=build /b/recvx-hub /b/recvx-hub-client /
COPY --from=build /recvx-hub.conf /etc/recvx-hub.conf
COPY --from=build --chown=65534:65534 /data /data
USER 65534:65534
VOLUME /data
EXPOSE 48400/udp
ENTRYPOINT ["/recvx-hub", "--config", "/etc/recvx-hub.conf"]
