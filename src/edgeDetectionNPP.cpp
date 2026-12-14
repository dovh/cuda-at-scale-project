// Batch edge detection with NPP.
// For every image in the input folder: load as 8-bit gray (FreeImage),
// Gaussian blur 5x5 and Canny edge detection on the GPU (NPP) with our own
// hysteresis step, save the edge map as PNG.
//
// Usage: edgeDetectionNPP --input <dir> --output <dir> [--low N] [--high N]

#include <dirent.h>
#include <sys/stat.h>

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>
#include <vector>

#include <FreeImage.h>
#include <cuda_runtime.h>
#include <npp.h>

void checkCuda(cudaError_t err, const char *what)
{
    if (err != cudaSuccess)
    {
        printf("CUDA error in %s: %s\n", what, cudaGetErrorString(err));
        exit(EXIT_FAILURE);
    }
}

void checkNpp(NppStatus status, const char *what)
{
    if (status != NPP_SUCCESS)
    {
        printf("NPP error in %s: %d\n", what, (int)status);
        exit(EXIT_FAILURE);
    }
}

bool hasImageExtension(const std::string &name)
{
    const char *exts[] = {".tiff", ".tif", ".png", ".pgm", ".jpg", ".bmp"};
    for (const char *ext : exts)
    {
        size_t len = strlen(ext);
        if (name.size() > len && name.compare(name.size() - len, len, ext) == 0)
            return true;
    }
    return false;
}

std::vector<std::string> listImages(const std::string &dir)
{
    std::vector<std::string> files;
    DIR *d = opendir(dir.c_str());
    if (d == NULL)
        return files;
    struct dirent *entry;
    while ((entry = readdir(d)) != NULL)
    {
        std::string name = entry->d_name;
        if (hasImageExtension(name))
            files.push_back(name);
    }
    closedir(d);
    std::sort(files.begin(), files.end());
    return files;
}

// Max length (in pixels) a weak edge can be followed from a strong pixel.
const int kHysteresisSteps = 32;

// Runs blur + Canny on one image. Returns GPU time in ms, sets edgePercent.
float detectEdges(FIBITMAP *gray, FIBITMAP *edges, Npp16s low, Npp16s high,
                  float *edgePercent)
{
    int width = FreeImage_GetWidth(gray);
    int height = FreeImage_GetHeight(gray);
    NppiSize size = {width, height};
    NppiPoint offset = {0, 0};

    int step;
    Npp8u *dSrc = nppiMalloc_8u_C1(width, height, &step);
    Npp8u *dBlur = nppiMalloc_8u_C1(width, height, &step);
    Npp8u *dEdges = nppiMalloc_8u_C1(width, height, &step);
    Npp8u *dWeak = nppiMalloc_8u_C1(width, height, &step);
    Npp8u *dTmp = nppiMalloc_8u_C1(width, height, &step);

    int bufferSize = 0;
    checkNpp(nppiFilterCannyBorderGetBufferSize(size, &bufferSize),
             "nppiFilterCannyBorderGetBufferSize");
    Npp8u *dBuffer;
    checkCuda(cudaMalloc((void **)&dBuffer, bufferSize), "cudaMalloc");

    cudaEvent_t start, stop;
    cudaEventCreate(&start);
    cudaEventCreate(&stop);
    cudaEventRecord(start);

    // FreeImage rows are padded to its own pitch, NPP rows to step
    checkCuda(cudaMemcpy2D(dSrc, step, FreeImage_GetBits(gray),
                           FreeImage_GetPitch(gray), width, height,
                           cudaMemcpyHostToDevice),
              "upload");

    checkNpp(nppiFilterGaussBorder_8u_C1R(dSrc, step, size, offset, dBlur, step,
                                          size, NPP_MASK_SIZE_5_X_5,
                                          NPP_BORDER_REPLICATE),
             "nppiFilterGaussBorder_8u_C1R");

    // NPP Canny keeps almost no weak pixels (low < gradient < high), so edges
    // come out broken. Run it twice, as weak map (low/low) and strong seeds
    // (high/high), and do the hysteresis ourselves: grow the seeds along the
    // weak map with dilate 3x3 + AND.
    checkNpp(nppiFilterCannyBorder_8u_C1R(dBlur, step, size, offset, dWeak,
                                          step, size, NPP_FILTER_SOBEL,
                                          NPP_MASK_SIZE_3_X_3, low, low,
                                          nppiNormL2, NPP_BORDER_REPLICATE,
                                          dBuffer),
             "nppiFilterCannyBorder_8u_C1R weak");
    checkNpp(nppiFilterCannyBorder_8u_C1R(dBlur, step, size, offset, dEdges,
                                          step, size, NPP_FILTER_SOBEL,
                                          NPP_MASK_SIZE_3_X_3, high, high,
                                          nppiNormL2, NPP_BORDER_REPLICATE,
                                          dBuffer),
             "nppiFilterCannyBorder_8u_C1R strong");

    for (int i = 0; i < kHysteresisSteps; i++)
    {
        checkNpp(nppiDilate3x3Border_8u_C1R(dEdges, step, size, offset, dTmp,
                                            step, size, NPP_BORDER_REPLICATE),
                 "nppiDilate3x3Border_8u_C1R");
        checkNpp(nppiAnd_8u_C1R(dTmp, step, dWeak, step, dEdges, step, size),
                 "nppiAnd_8u_C1R");
    }

    checkCuda(cudaMemcpy2D(FreeImage_GetBits(edges), FreeImage_GetPitch(edges),
                           dEdges, step, width, height,
                           cudaMemcpyDeviceToHost),
              "download");

    cudaEventRecord(stop);
    cudaEventSynchronize(stop);
    float ms = 0;
    cudaEventElapsedTime(&ms, start, stop);

    long edgePixels = 0;
    for (int y = 0; y < height; y++)
    {
        BYTE *row = FreeImage_GetScanLine(edges, y);
        for (int x = 0; x < width; x++)
            if (row[x] != 0)
                edgePixels++;
    }
    *edgePercent = 100.0f * edgePixels / (width * height);

    cudaEventDestroy(start);
    cudaEventDestroy(stop);
    cudaFree(dBuffer);
    nppiFree(dSrc);
    nppiFree(dBlur);
    nppiFree(dEdges);
    nppiFree(dWeak);
    nppiFree(dTmp);
    return ms;
}

int main(int argc, char *argv[])
{
    std::string inputDir = "data/images";
    std::string outputDir = "data/output";
    int low = 30;   // tuned on the SIPI images (NVIDIA sample uses 72 / 256)
    int high = 90;

    for (int i = 1; i + 1 < argc; i += 2)
    {
        std::string arg = argv[i];
        if (arg == "--input")
            inputDir = argv[i + 1];
        else if (arg == "--output")
            outputDir = argv[i + 1];
        else if (arg == "--low")
            low = atoi(argv[i + 1]);
        else if (arg == "--high")
            high = atoi(argv[i + 1]);
        else
        {
            printf("Unknown option %s\n", argv[i]);
            printf("Usage: %s --input <dir> --output <dir> [--low N] [--high N]\n",
                   argv[0]);
            return EXIT_FAILURE;
        }
    }

    const NppLibraryVersion *ver = nppGetLibVersion();
    cudaDeviceProp prop;
    checkCuda(cudaGetDeviceProperties(&prop, 0), "cudaGetDeviceProperties");
    printf("GPU: %s, NPP %d.%d.%d\n", prop.name, ver->major, ver->minor,
           ver->build);

    std::vector<std::string> files = listImages(inputDir);
    if (files.empty())
    {
        printf("No images found in %s\n", inputDir.c_str());
        return EXIT_FAILURE;
    }
    mkdir(outputDir.c_str(), 0755);
    printf("Processing %zu images from %s (Canny low=%d high=%d)\n\n",
           files.size(), inputDir.c_str(), low, high);

    FreeImage_Initialise();

    // warm-up: the first CUDA/NPP calls pay a one-time setup cost (about
    // 420 ms on the L4 vs 0.12 ms for the same image afterwards), so run the
    // first image once untimed before the real loop
    {
        std::string path = inputDir + "/" + files[0];
        FIBITMAP *bitmap = FreeImage_Load(FreeImage_GetFileType(path.c_str(), 0),
                                          path.c_str(), 0);
        if (bitmap != NULL)
        {
            FIBITMAP *gray = FreeImage_ConvertToGreyscale(bitmap);
            FIBITMAP *edges = FreeImage_Allocate(FreeImage_GetWidth(gray),
                                                 FreeImage_GetHeight(gray), 8);
            float edgePercent = 0;
            float ms = detectEdges(gray, edges, (Npp16s)low, (Npp16s)high,
                                   &edgePercent);
            printf("Warm-up on %s: %.3f ms (not counted)\n\n", files[0].c_str(), ms);
            FreeImage_Unload(edges);
            FreeImage_Unload(gray);
            FreeImage_Unload(bitmap);
        }
    }

    float totalMs = 0;
    long totalPixels = 0;
    int done = 0;

    for (size_t i = 0; i < files.size(); i++)
    {
        std::string inPath = inputDir + "/" + files[i];
        FREE_IMAGE_FORMAT fif = FreeImage_GetFileType(inPath.c_str(), 0);
        FIBITMAP *bitmap = FreeImage_Load(fif, inPath.c_str(), 0);
        if (bitmap == NULL)
        {
            printf("[%3zu] %s: could not load, skipped\n", i + 1, files[i].c_str());
            continue;
        }
        FIBITMAP *gray = FreeImage_ConvertToGreyscale(bitmap);
        int width = FreeImage_GetWidth(gray);
        int height = FreeImage_GetHeight(gray);
        FIBITMAP *edges = FreeImage_Allocate(width, height, 8);

        float edgePercent = 0;
        float ms = detectEdges(gray, edges, (Npp16s)low, (Npp16s)high,
                               &edgePercent);

        std::string name = files[i].substr(0, files[i].rfind('.'));
        std::string outPath = outputDir + "/" + name + "_edges.png";
        FreeImage_Save(FIF_PNG, edges, outPath.c_str(), 0);

        printf("[%3zu] %-16s %4dx%-4d  gpu %7.3f ms  edges %5.2f%%\n", i + 1,
               files[i].c_str(), width, height, ms, edgePercent);

        totalMs += ms;
        totalPixels += (long)width * height;
        done++;
        FreeImage_Unload(edges);
        FreeImage_Unload(gray);
        FreeImage_Unload(bitmap);
    }
    FreeImage_DeInitialise();

    printf("\nDone: %d images, %.1f megapixels, total GPU time %.2f ms "
           "(%.3f ms per image)\n",
           done, totalPixels / 1e6, totalMs, done > 0 ? totalMs / done : 0);
    printf("Edge maps saved to %s\n", outputDir.c_str());
    return 0;
}
