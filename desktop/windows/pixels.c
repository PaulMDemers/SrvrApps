#define COBJMACROS
#include "pixels.h"
#include "host.h"
#include <srvros/image_limits.h>
#include <limits.h>
#include <stdlib.h>
#include <wchar.h>
#include <wincodec.h>
#include <windows.h>

int win_pixels_load(const char *utf8, uint32_t **pixels, uint32_t *width, uint32_t *height) {
    wchar_t path[WIN_PATH];
    if (!win_wide(utf8, path, WIN_PATH))
        return 0;
    IWICImagingFactory *factory = NULL;
    IWICBitmapDecoder *decoder = NULL;
    IWICBitmapFrameDecode *frame = NULL;
    IWICFormatConverter *converter = NULL;
    UINT w = 0, h = 0;
    uint32_t *data = NULL;
    HRESULT hr;
    if (!pixels || !width || !height)
        return 0;
    *pixels = NULL;
    *width = *height = 0;
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&factory);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateDecoderFromFilename(factory, path, NULL, GENERIC_READ,
                                                          WICDecodeMetadataCacheOnLoad, &decoder);
    if (SUCCEEDED(hr))
        hr = IWICBitmapDecoder_GetFrame(decoder, 0, &frame);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameDecode_GetSize(frame, &w, &h);
    if (SUCCEEDED(hr) &&
        (!w || !h || w > SRV_IMAGE_MAX_DIMENSION || h > SRV_IMAGE_MAX_DIMENSION ||
         (uint64_t)w * h > SRV_IMAGE_MAX_PIXELS || w > UINT_MAX / 4 || h > UINT_MAX / (w * 4)))
        hr = E_INVALIDARG;
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateFormatConverter(factory, &converter);
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_Initialize(converter, (IWICBitmapSource *)frame,
                                            &GUID_WICPixelFormat32bppBGRA, WICBitmapDitherTypeNone, NULL,
                                            0, WICBitmapPaletteTypeCustom);
    if (SUCCEEDED(hr)) {
        data = (uint32_t *)malloc((size_t)w * h * 4);
        if (!data)
            hr = E_OUTOFMEMORY;
    }
    if (SUCCEEDED(hr))
        hr = IWICFormatConverter_CopyPixels(converter, NULL, w * 4, w * h * 4, (BYTE *)data);
    if (converter)
        IWICFormatConverter_Release(converter);
    if (frame)
        IWICBitmapFrameDecode_Release(frame);
    if (decoder)
        IWICBitmapDecoder_Release(decoder);
    if (factory)
        IWICImagingFactory_Release(factory);
    if (FAILED(hr)) {
        free(data);
        return 0;
    }
    *pixels = data;
    *width = w;
    *height = h;
    return 1;
}

int win_pixels_save_png(const char *utf8, const uint32_t *pixels, uint32_t width, uint32_t height) {
    wchar_t path[WIN_PATH];
    if (!win_wide(utf8, path, WIN_PATH))
        return 0;
    IWICImagingFactory *factory = NULL;
    IWICStream *stream = NULL;
    IWICBitmapEncoder *encoder = NULL;
    IWICBitmapFrameEncode *frame = NULL;
    WICPixelFormatGUID format = GUID_WICPixelFormat32bppBGRA;
    wchar_t full[32768], temporary[MAX_PATH], *name;
    DWORD length;
    HRESULT hr;
    if (!pixels || !width || !height || width > SRV_IMAGE_MAX_DIMENSION ||
        height > SRV_IMAGE_MAX_DIMENSION || (uint64_t)width * height > SRV_IMAGE_MAX_PIXELS ||
        width > UINT_MAX / 4 || height > UINT_MAX / (width * 4))
        return 0;
    length = GetFullPathNameW(path, 32768, full, &name);
    if (!length || length >= 32768 || !name || name == full)
        return 0;
    *name = L'\0';
    if (!GetTempFileNameW(full, L"sk", 0, temporary))
        return 0;
    hr = CoCreateInstance(&CLSID_WICImagingFactory, NULL, CLSCTX_INPROC_SERVER, &IID_IWICImagingFactory,
                          (void **)&factory);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateStream(factory, &stream);
    if (SUCCEEDED(hr))
        hr = IWICStream_InitializeFromFilename(stream, temporary, GENERIC_WRITE);
    if (SUCCEEDED(hr))
        hr = IWICImagingFactory_CreateEncoder(factory, &GUID_ContainerFormatPng, NULL, &encoder);
    if (SUCCEEDED(hr))
        hr = IWICBitmapEncoder_Initialize(encoder, (IStream *)stream, WICBitmapEncoderNoCache);
    if (SUCCEEDED(hr))
        hr = IWICBitmapEncoder_CreateNewFrame(encoder, &frame, NULL);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_Initialize(frame, NULL);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_SetSize(frame, width, height);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_SetPixelFormat(frame, &format);
    if (SUCCEEDED(hr) && !IsEqualGUID(&format, &GUID_WICPixelFormat32bppBGRA))
        hr = E_FAIL;
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_WritePixels(frame, height, width * 4, width * height * 4,
                                               (BYTE *)pixels);
    if (SUCCEEDED(hr))
        hr = IWICBitmapFrameEncode_Commit(frame);
    if (SUCCEEDED(hr))
        hr = IWICBitmapEncoder_Commit(encoder);
    if (frame)
        IWICBitmapFrameEncode_Release(frame);
    if (encoder)
        IWICBitmapEncoder_Release(encoder);
    if (stream)
        IWICStream_Release(stream);
    if (factory)
        IWICImagingFactory_Release(factory);
    if (SUCCEEDED(hr) &&
        MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
        return 1;
    DeleteFileW(temporary);
    return 0;
}
