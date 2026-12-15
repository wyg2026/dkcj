#pragma once

// All surface textures are generated on the CPU at runtime (value noise,
// periodic stripes, grid lines, stains). No image file is loaded anywhere.
struct Textures
{
    unsigned int wall = 0;
    unsigned int carpet = 0;
    unsigned int ceiling = 0;
    unsigned int lamp = 0;
    unsigned int trim = 0;
};

Textures createTextures();
