#include <jni.h>
#include <cstdint>
#include "interop.hh"
#include "SkPixmap.h"
#include "SkColorSpace.h"

static void deletePixmap(SkPixmap *pixmap) {
    delete pixmap;
}

// Reading a premultiplied pixmap into a straight-alpha (unpremul) buffer otherwise goes through the
// generic SkRasterPipeline, which is an order of magnitude slower than a straight copy. When
// un-premultiplication is the only difference (same 32-bit color type, no color-space change), read
// the pixels premultiplied (a memcpy) and un-premultiply them here. Matches Skia's SkUnPreMultiply
// (24.8 fixed point); fully opaque/transparent pixels are skipped. Returns -1 if not applicable,
// otherwise the readPixels result (0/1).
static const uint32_t* skija_unpremul_scale() {
    static const uint32_t* table = [] {
        static uint32_t t[256];
        t[0] = 0;
        for (int a = 1; a < 256; ++a)
            t[a] = (255u << 24) / (uint32_t)a;
        return t;
    }();
    return table;
}

static int skija_tryFastUnpremulRead(SkPixmap* pixmap, const SkImageInfo& dst, void* pixels, size_t rowBytes, int srcX, int srcY) {
    const SkImageInfo& src = pixmap->info();
    SkColorType ct = dst.colorType();
    if (src.alphaType() != kPremul_SkAlphaType ||
        dst.alphaType() != kUnpremul_SkAlphaType ||
        src.colorType() != ct ||
        (ct != kBGRA_8888_SkColorType && ct != kRGBA_8888_SkColorType) ||
        (rowBytes & 3) != 0 || srcX < 0 || srcY < 0 ||
        !SkColorSpace::Equals(src.colorSpace(), dst.colorSpace())) {
        return -1;
    }
    if (!pixmap->readPixels(dst.makeAlphaType(kPremul_SkAlphaType), pixels, rowBytes, srcX, srcY))
        return 0;
    const uint32_t* scale = skija_unpremul_scale();
    uint32_t* base = static_cast<uint32_t*>(pixels);
    const int w = dst.width(), h = dst.height();
    const size_t stride = rowBytes >> 2;
    for (int y = 0; y < h; ++y) {
        uint32_t* row = base + (size_t)y * stride;
        for (int x = 0; x < w; ++x) {
            uint32_t px = row[x];
            uint32_t a = px >> 24;
            if (a == 255 || a == 0)
                continue; // opaque: identical; fully transparent: stays 0
            uint32_t s = scale[a];
            uint32_t c0 = (((px      ) & 0xff) * s + (1u << 23)) >> 24;
            uint32_t c1 = (((px >>  8) & 0xff) * s + (1u << 23)) >> 24;
            uint32_t c2 = (((px >> 16) & 0xff) * s + (1u << 23)) >> 24;
            row[x] = (a << 24) | (c2 << 16) | (c1 << 8) | c0;
        }
    }
    return 1;
}

extern "C" {
    JNIEXPORT jlong JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetFinalizer
      (JNIEnv *env, jclass klass) {
        return ptrToJlong(&deletePixmap);
    }

    JNIEXPORT jlong JNICALL Java_io_github_humbleui_skija_Pixmap__1nMakeNull
      (JNIEnv *env, jclass klass) {
        return ptrToJlong(new SkPixmap());
    }

    JNIEXPORT jlong JNICALL Java_io_github_humbleui_skija_Pixmap__1nMake
      (JNIEnv *env, jclass klass,
      jint width, jint height, jint colorType, jint alphaType, jlong colorSpacePtr, jlong pixelsPtr, jint rowBytes) {
        SkColorSpace* colorSpace = jlongToPtr<SkColorSpace*>(colorSpacePtr);
        SkImageInfo imageInfo = SkImageInfo::Make(width,
                                              height,
                                              static_cast<SkColorType>(colorType),
                                              static_cast<SkAlphaType>(alphaType),
                                              sk_ref_sp<SkColorSpace>(colorSpace));
        return ptrToJlong(new SkPixmap(
            imageInfo, jlongToPtr<void*>(pixelsPtr), rowBytes));
    }

    JNIEXPORT void JNICALL Java_io_github_humbleui_skija_Pixmap__1nReset
      (JNIEnv *env, jclass klass, jlong ptr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        pixmap->reset();
    }

    JNIEXPORT void JNICALL Java_io_github_humbleui_skija_Pixmap__1nResetWithInfo
      (JNIEnv *env, jclass klass, jlong ptr,
      jint width, jint height, jint colorType, jint alphaType, jlong colorSpacePtr, jlong pixelsPtr, jint rowBytes) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkColorSpace* colorSpace = jlongToPtr<SkColorSpace*>(colorSpacePtr);
        SkImageInfo imageInfo = SkImageInfo::Make(width,
                                              height,
                                              static_cast<SkColorType>(colorType),
                                              static_cast<SkAlphaType>(alphaType),
                                              sk_ref_sp<SkColorSpace>(colorSpace));
        pixmap->reset(imageInfo, jlongToPtr<void*>(pixelsPtr), rowBytes);
    }

    JNIEXPORT void JNICALL Java_io_github_humbleui_skija_Pixmap__1nSetColorSpace
      (JNIEnv *env, jclass klass, jlong ptr, jlong colorSpacePtr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkColorSpace* colorSpace = jlongToPtr<SkColorSpace*>(colorSpacePtr);
        pixmap->setColorSpace(sk_ref_sp<SkColorSpace>(colorSpace));
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nExtractSubset
      (JNIEnv *env, jclass klass, jlong ptr,
      jlong subsetPtr, jint l, jint t, jint w, jint h) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkPixmap* dst = jlongToPtr<SkPixmap*>(subsetPtr);
        return pixmap->extractSubset(dst, { l, t, w, h });
    }

    JNIEXPORT jobject JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetInfo
      (JNIEnv *env, jclass klass, jlong ptr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        const SkImageInfo& imageInfo = pixmap->info();
        return skija::ImageInfo::toJava(env, imageInfo);
    }

    JNIEXPORT jint JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetRowBytes
      (JNIEnv *env, jclass klass, jlong ptr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return static_cast<jint>(pixmap->rowBytes());
    }

    JNIEXPORT jlong JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetAddr
      (JNIEnv *env, jclass klass, jlong ptr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return ptrToJlong(pixmap->addr());
    }

    JNIEXPORT jint JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetRowBytesAsPixels
      (JNIEnv *env, jclass klass, jlong ptr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return static_cast<jint>(pixmap->rowBytesAsPixels());
    }

    JNIEXPORT jint JNICALL Java_io_github_humbleui_skija_Pixmap__1nComputeByteSize
      (JNIEnv *env, jclass klass, jlong ptr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return static_cast<jint>(pixmap->computeByteSize());
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nComputeIsOpaque
      (JNIEnv *env, jclass klass, jlong ptr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return static_cast<jboolean>(pixmap->computeIsOpaque());
    }

    JNIEXPORT jint JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetColor
      (JNIEnv *env, jclass klass, jlong ptr, jint x, jint y) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return static_cast<jint>(pixmap->getColor(x, y));
    }

    JNIEXPORT jobject JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetColor4f
      (JNIEnv *env, jclass klass, jlong ptr, jint x, jint y) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkColor4f color = pixmap->getColor4f(x, y);
        return env->NewObject(skija::Color4f::cls, skija::Color4f::ctor, color.fR, color.fG, color.fB, color.fA);
    }

    JNIEXPORT jfloat JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetAlphaF
      (JNIEnv *env, jclass klass, jlong ptr, jint x, jint y) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return static_cast<jfloat>(pixmap->getAlphaf(x, y));
    }

    JNIEXPORT jlong JNICALL Java_io_github_humbleui_skija_Pixmap__1nGetAddrAt
      (JNIEnv *env, jclass klass, jlong ptr, jint x, jint y) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return reinterpret_cast<jlong>(pixmap->addr(x, y));
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nReadPixels
      (JNIEnv *env, jclass klass, jlong ptr,
      jint width, jint height, jint colorType, jint alphaType, jlong colorSpacePtr, jlong pixelsPtr, jint rowBytes) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkColorSpace* colorSpace = jlongToPtr<SkColorSpace*>(colorSpacePtr);
        SkImageInfo imageInfo = SkImageInfo::Make(width,
                                              height,
                                              static_cast<SkColorType>(colorType),
                                              static_cast<SkAlphaType>(alphaType),
                                              sk_ref_sp<SkColorSpace>(colorSpace));
        int fast = skija_tryFastUnpremulRead(pixmap, imageInfo, jlongToPtr<void*>(pixelsPtr), rowBytes, 0, 0);
        if (fast >= 0)
            return static_cast<jboolean>(fast);
        return static_cast<jboolean>(pixmap->readPixels(imageInfo, jlongToPtr<void*>(pixelsPtr), rowBytes));
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nReadPixelsFromPoint
      (JNIEnv *env, jclass klass, jlong ptr,
      jint width, jint height, jint colorType, jint alphaType, jlong colorSpacePtr, jlong pixelsPtr, jint rowBytes,
      jint srcX, jint srcY) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkColorSpace* colorSpace = jlongToPtr<SkColorSpace*>(colorSpacePtr);
        SkImageInfo imageInfo = SkImageInfo::Make(width,
                                              height,
                                              static_cast<SkColorType>(colorType),
                                              static_cast<SkAlphaType>(alphaType),
                                              sk_ref_sp<SkColorSpace>(colorSpace));
        int fast = skija_tryFastUnpremulRead(pixmap, imageInfo, jlongToPtr<void*>(pixelsPtr), rowBytes, srcX, srcY);
        if (fast >= 0)
            return static_cast<jboolean>(fast);
        return static_cast<jboolean>(pixmap->readPixels(imageInfo, jlongToPtr<void*>(pixelsPtr), rowBytes, srcX, srcY));
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nReadPixelsToPixmap
      (JNIEnv *env, jclass klass, jlong ptr, jlong dstPixmapPtr) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkPixmap* dstPixmap = jlongToPtr<SkPixmap*>(dstPixmapPtr);
        return static_cast<jboolean>(pixmap->readPixels(*dstPixmap));
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nReadPixelsToPixmapFromPoint
      (JNIEnv *env, jclass klass, jlong ptr, jlong dstPixmapPtr, jint srcX, jint srcY) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkPixmap* dstPixmap = jlongToPtr<SkPixmap*>(dstPixmapPtr);
        return static_cast<jboolean>(pixmap->readPixels(*dstPixmap, srcX, srcY));
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nScalePixels
      (JNIEnv *env, jclass klass, jlong ptr, jlong dstPixmapPtr, jlong samplingOptions) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        SkPixmap* dstPixmap = jlongToPtr<SkPixmap*>(dstPixmapPtr);
        return static_cast<jboolean>(pixmap->scalePixels(*dstPixmap, skija::SamplingMode::unpack(samplingOptions)));
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nErase
      (JNIEnv *env, jclass klass, jlong ptr, jint color) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return static_cast<jboolean>(pixmap->erase(color));
    }

    JNIEXPORT jboolean JNICALL Java_io_github_humbleui_skija_Pixmap__1nEraseSubset
      (JNIEnv *env, jclass klass, jlong ptr, jint color, jint l, jint t, jint w, jint h) {
        SkPixmap* pixmap = jlongToPtr<SkPixmap*>(ptr);
        return static_cast<jboolean>(pixmap->erase(color, { l, t, w, h }));
    }
}
