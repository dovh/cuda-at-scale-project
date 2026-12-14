#!/bin/bash
# build and run on data/images (210 SIPI images, committed in the repo).
# If the images are missing, download them from SIPI first.

if ! ls data/images/*.tiff > /dev/null 2>&1; then
    mkdir -p data/images
    for vol in textures misc aerials sequences; do
        curl -fL -o data/$vol.tar.gz https://sipi.usc.edu/database/$vol.tar.gz || exit 1
        tar -xzf data/$vol.tar.gz -C data/images --strip-components=1
        rm data/$vol.tar.gz
    done
fi

make
mkdir -p data/output
./bin/edgeDetectionNPP --input data/images --output data/output "$@" | tee data/output/log.txt
