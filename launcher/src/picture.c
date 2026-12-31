#define COBJMACROS
#include "picture.h"
#include "util.h"

#include <initguid.h>
#include <wincodec.h>

#include <stdlib.h>

#define MAX_SIDE 16384u

static HBITMAP to_bitmap(IWICBitmapSource *source, UINT width, UINT height)
{
    BITMAPINFO info = {.bmiHeader = {.biSize = sizeof info.bmiHeader, .biWidth = (LONG)width, .biHeight = -(LONG)height,
                                     .biPlanes = 1, .biBitCount = 32, .biCompression = BI_RGB}};
    void *pixels = NULL;
    HBITMAP bitmap = CreateDIBSection(NULL, &info, DIB_RGB_COLORS, &pixels, NULL, 0);
    if (bitmap && FAILED(IWICBitmapSource_CopyPixels(source, NULL, width * 4, width * height * 4, pixels))) {
        DeleteObject(bitmap);
        bitmap = NULL;
    }
    return bitmap;
}

HBITMAP picture_load(const char *path, int max_width)
{
    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICBitmapScaler *scaler = NULL;
    IWICFormatConverter *converter = NULL;
    HBITMAP bitmap = NULL;
    UINT w = 0, h = 0;
    wchar_t *wide = to_wide(path);
    if (SUCCEEDED(CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory, (void **)&factory))
        && SUCCEEDED(IWICImagingFactory_CreateDecoderFromFilename(factory, wide, NULL, GENERIC_READ, WICDecodeMetadataCacheOnDemand, &decoder))
        && SUCCEEDED(IWICBitmapDecoder_GetFrame(decoder, 0, &frame))
        && SUCCEEDED(IWICBitmapFrameDecode_GetSize(frame, &w, &h)) && w && h && w <= MAX_SIDE && h <= MAX_SIDE) {
        UINT width = w < (UINT)max_width ? w : (UINT)max_width, height = h * width / w;
        /* Colours first: what the game leaves in the alpha channel must not affect scaling. */
        if (height
            && SUCCEEDED(IWICImagingFactory_CreateFormatConverter(factory, &converter))
            && SUCCEEDED(IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)frame, &GUID_WICPixelFormat32bppBGR,
                                                        WICBitmapDitherTypeNone, NULL, 0, WICBitmapPaletteTypeCustom))
            && SUCCEEDED(IWICImagingFactory_CreateBitmapScaler(factory, &scaler))
            && SUCCEEDED(IWICBitmapScaler_Initialize(scaler, (IWICBitmapSource *)converter, width, height, WICBitmapInterpolationModeFant)))
            bitmap = to_bitmap((IWICBitmapSource *)scaler, width, height);
    }
    if (scaler) IWICBitmapScaler_Release(scaler);
    if (converter) IWICFormatConverter_Release(converter);
    if (frame) IWICBitmapFrameDecode_Release(frame);
    if (decoder) IWICBitmapDecoder_Release(decoder);
    if (factory) IWICImagingFactory_Release(factory);
    free(wide);
    return bitmap;
}
