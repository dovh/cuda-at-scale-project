#!/bin/bash
# build and run on data/images (13 SIPI 4.* images, committed in the repo).
# If the images are missing, download the SIPI misc volume and keep the 4.* images.

if ! ls data/images/*.tiff > /dev/null 2>&1; then
    mkdir -p data/images
    curl -fL -o data/misc.tar.gz https://sipi.usc.edu/database/misc.tar.gz || exit 1
    tar -xzf data/misc.tar.gz -C data/images --strip-components=1 --wildcards '*/4.*'
    rm data/misc.tar.gz
fi

make
mkdir -p data/output
./bin/edgeDetectionNPP --input data/images --output data/output "$@" | tee data/output/log.txt
