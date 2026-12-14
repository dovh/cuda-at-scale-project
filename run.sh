#!/bin/bash
# download SIPI images (textures, misc, aerials, sequences) if not there yet, build and run

if [ ! -d data/images ]; then
    mkdir -p data/images
    for vol in textures misc aerials sequences; do
        curl -L -o data/$vol.tar.gz https://sipi.usc.edu/database/$vol.tar.gz
        tar -xzf data/$vol.tar.gz -C data/images --strip-components=1
        rm data/$vol.tar.gz
    done
fi

make
mkdir -p data/output
./bin/edgeDetectionNPP --input data/images --output data/output "$@" | tee data/output/log.txt
