#pragma once

#include <cstddef>

namespace Resources
{
    struct Blob
    {
        const unsigned char* data;
        size_t size;
    };

    extern const Blob FontAwesome;
}
