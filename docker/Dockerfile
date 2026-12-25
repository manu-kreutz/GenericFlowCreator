# GenericFlowCreator runtime image: gfc-cli on a slim Debian (DEV-013).
#
# The build context is the unpacked archive of tools/package.sh (directory gfc/), not the repository:
# the binary is built and tested once in the dev container (.github/workflows/package.yml) and copied
# in unchanged. The image for each processor is built on a computer with that processor, from its archive. Debian trixie matches the glibc of the dev container (gcc image, Debian trixie).
#
#   docker run --rm -v "$PWD:/data" ghcr.io/manu-kreutz/gfc validate .
FROM debian:trixie-slim

COPY gfc/ /opt/gfc/

RUN ln -s /opt/gfc/bin/gfc-cli /usr/local/bin/gfc-cli \
    && useradd --create-home --uid 1000 gfc

# Log files go to a directory that is writable for every user the container may run as.
ENV GFC_LOG_PATH=/tmp/gfc-log/

USER gfc
WORKDIR /data
ENTRYPOINT ["gfc-cli"]
CMD ["--help"]
