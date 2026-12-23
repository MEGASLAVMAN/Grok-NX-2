// Reducao NV12 e JPEG completo (parte pura, testavel no PC).
#pragma once
#include <stdint.h>
#include <stddef.h>
#include "ounce/nv12_jpeg.h"

// bilinear em ponto fixo; ch = 1 (Y) ou 2 (UV intercalado); larguras em amostras
static void escalaPlano(const uint8_t* s, uint32_t sStride, uint32_t sw, uint32_t sh,
                        uint8_t* d, uint32_t dStride, uint32_t dw, uint32_t dh, uint32_t ch) {
    for (uint32_t y = 0; y < dh; y++) {
        uint32_t fy = static_cast<uint32_t>(((2ull * y + 1) * sh * 128) / dh) - 128;
        uint32_t y0 = fy >> 8, wy = fy & 255, y1 = y0 + 1 < sh ? y0 + 1 : y0;
        const uint8_t *a = s + static_cast<size_t>(y0) * sStride, *b = s + static_cast<size_t>(y1) * sStride;
        uint8_t* o = d + static_cast<size_t>(y) * dStride;
        for (uint32_t x = 0; x < dw; x++) {
            uint32_t fx = static_cast<uint32_t>(((2ull * x + 1) * sw * 128) / dw) - 128;
            uint32_t x0 = fx >> 8, wx = fx & 255, x1 = x0 + 1 < sw ? x0 + 1 : x0;
            for (uint32_t c = 0; c < ch; c++) {
                uint32_t top = a[x0 * ch + c] * (256 - wx) + a[x1 * ch + c] * wx;
                uint32_t bot = b[x0 * ch + c] * (256 - wx) + b[x1 * ch + c] * wx;
                o[x * ch + c] = static_cast<uint8_t>((top * (256 - wy) + bot * wy + 32768) >> 16);
            }
        }
    }
}

// devolve o tamanho do JPEG, 0 se nao couber
static size_t jpegNv12(const uint8_t* y, const uint8_t* uv, uint32_t stride, uint32_t w, uint32_t h,
                       int quality, uint8_t* out, size_t cap) {
    static Nv12JpegCtx ctx;
    nv12_jpeg_init(&ctx, quality);
    size_t head = nv12_jpeg_write_header(&ctx, w, h, 0, out, cap);
    if (!head) return 0;
    size_t body = nv12_jpeg_encode_band(&ctx, y, stride, uv, stride, w, h, 0, (h + 15) / 16, -1, out + head, cap - head);
    return body ? head + body : 0;
}
