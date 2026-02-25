

#include <windows.h>
#include <cstdint>
#include <thread>
#include <vector>
#include <cmath>
#include <algorithm>

static void processRange(
    const unsigned char* src,
    unsigned char* dst,
    int width,
    int height,
    int channels,
    const int* color,
    int tolerance,
    int brightnessOffset,
    int y0,
    int y1)
{
    double Rt = (double)color[2];
    double Gt = (double)color[1];
    double Bt = (double)color[0];

    double toleranceSquared = (double)tolerance * (double)tolerance;

    for (int y = y0; y < y1; y++)
    {
        for (int x = 0; x < width; x++)
        {
            int idx = y * width * channels + x * channels;

            // kopiowanie
            double B = (double)src[idx + 0];
            double G = (double)src[idx + 1];
            double R = (double)src[idx + 2];

            // różnice kolorów
            double dB = B - Bt;
            double dG = G - Gt;
            double dR = R - Rt;

            //euklides
            double distance = dB * dB + dG * dG + dR * dR;

            if (distance <= toleranceSquared)
            {
                // bezpośrednie przypisanie
                dst[idx + 0] = (unsigned char)B;
                dst[idx + 1] = (unsigned char)G;
                dst[idx + 2] = (unsigned char)R;
            }
            else
            {
                // klasyczny sposób operatorski
                double gray = (R * 299.0 + G * 587.0 + B * 114.0) / 1000.0;

                // Zastosuj brightness offset
                gray += (double)brightnessOffset;

                // Ogranicz do zakresu 0-255
                if (gray < 0.0)
                    gray = 0.0;
                else if (gray > 255.0)
                    gray = 255.0;

                unsigned char g = (unsigned char)gray;
                dst[idx + 0] = g;
                dst[idx + 1] = g;
                dst[idx + 2] = g;
            }

            // prosty warunek dla alfa
            if (channels == 4)
            {
                dst[idx + 3] = src[idx + 3];
            }
        }
    }
}

extern "C" __declspec(dllexport)
void processImage(
    const unsigned char* src,
    unsigned char* dst,
    int width,
    int height,
    int channels,
    const int* color,
    int tolerance,
    int brightnessOffset, 
    int numThreads)
{
    if (!src || !dst)
        return;

    if (width <= 0 || height <= 0)
        return;

    if (channels < 3)
        return;

    if (numThreads < 1)
        numThreads = 1;

    if (numThreads > height)
        numThreads = height;


    if (numThreads == 1)
    {
        processRange(src, dst, width, height, channels,
            color, tolerance, brightnessOffset, 0, height); 
        return;
    }

    std::vector<std::thread> threads;

    int rowsPerThread = height / numThreads;
    int extra = height % numThreads;

    int yStart = 0;

    for (int i = 0; i < numThreads; i++)
    {
        int yEnd = yStart + rowsPerThread;
        if (i < extra)
            yEnd++;

        threads.emplace_back(
            [=]() {
                processRange(src, dst, width, height, channels,
                    color, tolerance, brightnessOffset, yStart, yEnd);  // DODANO brightnessOffset
            }
        );

        yStart = yEnd;
    }

    for (auto& th : threads)
        th.join();
}

BOOL APIENTRY DllMain(HMODULE, DWORD, LPVOID)
{
    return TRUE;
}