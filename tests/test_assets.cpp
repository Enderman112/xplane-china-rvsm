#define STB_IMAGE_IMPLEMENTATION
#include "../src/stb_image.h"
#include "../src/assets_embedded.h"

#include <cstdio>

int main() {
    int failures = 0;
    struct Case { const char* name; const unsigned char* data; unsigned int size; int w; int h; };
    const Case cases[] = {
        {"table", kTablePng, kTablePngSize, 2280, 2070},
        {"ascii", kAsciiPng, kAsciiPngSize, 960, 960},
        {"settings", kSettingsPng, kSettingsPngSize, 2280, 2070},
    };
    for (const Case& c : cases) {
        int w = 0, h = 0, n = 0;
        unsigned char* px = stbi_load_from_memory(c.data, (int)c.size, &w, &h, &n, 4);
        if (!px) {
            std::printf("FAIL %s: %s\n", c.name, stbi_failure_reason());
            ++failures;
            continue;
        }
        std::printf("%s: %dx%d (%d channels)\n", c.name, w, h, n);
        if (w != c.w || h != c.h) ++failures;
        stbi_image_free(px);
    }
    return failures ? 1 : 0;
}
