# Example README.md file for Coursera Projects

## Overview

Edge detection on a batch of images using the NPP library.
The program goes over all images in a folder and for each one runs on the GPU:

1. Gaussian blur 5x5 (`nppiFilterGaussBorder_8u_C1R`) to remove noise
2. Canny edge detection (`nppiFilterCannyBorder_8u_C1R`, Sobel 3x3, L2 norm)

Images are loaded and saved with FreeImage (converted to 8-bit gray first).
The edge map of each image is saved as `<name>_edges.png`.

Data: 210 images from the USC-SIPI database (https://sipi.usc.edu/database/):
textures (64), misc (39), aerials (38, up to 2250x2250) and sequences (69 video frames).
They are stored in `data/images` (TIFF, read directly by FreeImage).

## How to run

```
./run.sh
```

This downloads the data if needed, builds with `make` and runs:

```
./bin/edgeDetectionNPP --input data/images --output data/output [--low 20] [--high 60]
```

- `--input` folder with the images
- `--output` folder for the edge maps
- `--low`, `--high` Canny thresholds (default 20 / 60; the NVIDIA cannyEdgeDetectorNPP sample uses 72 / 256, which misses most edges on these photos)

The console output is saved to `data/output/log.txt`, one line per image with GPU time and % of edge pixels, and a total at the end.

Before the loop the first image is processed once as a warm-up and not counted:
the first CUDA/NPP calls have a one-time setup cost (422 ms for the first 512x512
image on the L4, 0.12 ms for the next one of the same size).

## Results

TODO: GPU, number of images, total time from `data/output/log.txt`, and a couple of example images.

## Lessons learned

TODO

## Code Organization

```bin/```
This folder should hold all binary/executable code that is built automatically or manually. Executable code should have use the .exe extension or programming language-specific extension.

```data/```
This folder should hold all example data in any format. If the original data is rather large or can be brought in via scripts, this can be left blank in the respository, so that it doesn't require major downloads when all that is desired is the code/structure.

```lib/```
Any libraries that are not installed via the Operating System-specific package manager should be placed here, so that it is easier for inclusion/linking.

```src/```
The source code should be placed here in a hierarchical fashion, as appropriate.

```README.md```
This file should hold the description of the project so that anyone cloning or deciding if they want to clone this repository can understand its purpose to help with their decision.

```INSTALL```
This file should hold the human-readable set of instructions for installing the code so that it can be executed. If possible it should be organized around different operating systems, so that it can be done by as many people as possible with different constraints.

```Makefile or CMAkeLists.txt or build.sh```
There should be some rudimentary scripts for building your project's code in an automatic fashion.

```run.sh```
An optional script used to run your executable code, either with or without command-line arguments.

