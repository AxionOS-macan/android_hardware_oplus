package com.oplus.media;

import android.graphics.Bitmap;
import android.graphics.BitmapFactory;
import android.graphics.Gainmap;
import android.util.Log;

import java.io.FileDescriptor;
import java.io.FileInputStream;
import java.io.IOException;
import java.io.InputStream;
import java.io.OutputStream;

public class OplusImageHdrImpl {
    private static final int ANDROID_BITMAP_COMPRESS_FORMAT_JPEG = 0;
    private static final int ANDROID_BITMAP_COMPRESS_FORMAT_PNG = 1;
    private static final int ANDROID_BITMAP_COMPRESS_FORMAT_WEBP_LOSSLESS = 4;
    private static final int ANDROID_BITMAP_COMPRESS_FORMAT_WEBP_LOSSY = 3;
    private static final int DECODE_BUFFER_SIZE = 16384;
    // demuxFile only needs the metadata, so it decodes a small copy.
    private static final int DEMUX_SAMPLE_SIZE = 32;
    private static final int QUALITY_MAX = 100;
    private static final int QUALITY_MIN = 0;
    private static final String TAG = "OplusImageHdrImpl_Java";
    private static final int WORKING_COMPRESS_STORAGE = 4096;

    // liboplusImageHdrImpl comes with ColorOS and pulls in its private HEIF
    // stack, so it is not shipped. Without it, read Ultra HDR images with
    // BitmapFactory, which decodes their gainmap, instead of failing to load.
    private static final boolean sNativeLoaded;

    public static class GainmapInfo {
        public int mBaseImageType;
        public float mDisplayRatioHdr;
        public float mDisplayRatioSdr;
        public float[] mEpsilonHdr;
        public float[] mEpsilonSdr;
        public Bitmap mGainmap;
        public float[] mGainmapGamma;
        public float[] mGainmapRatioMax;
        public float[] mGainmapRatioMin;
        public float mHdrScale;
        public boolean mIsJpegR;
        public int mType;
    }

    private static native boolean nativeCompressAlpha8(
            Bitmap bitmap, int format, int quality, OutputStream stream, byte[] storage);

    private static native Bitmap nativeDecodeBaseJpeg(
            InputStream inputStream, byte[] storage, BitmapFactory.Options opts);

    private static native GainmapInfo nativeDecodeGainmapAndMetadata(
            InputStream inputStream, byte[] storage, int sampleSize);

    private static native GainmapInfo nativeDemuxFile(InputStream inputStream, byte[] storage);

    static {
        Log.v(TAG, "loadLibrary");
        boolean loaded = false;
        try {
            System.loadLibrary("oplusImageHdrImpl");
            loaded = true;
        } catch (UnsatisfiedLinkError e) {
            Log.w(TAG, "liboplusImageHdrImpl not available, using BitmapFactory");
        }
        sNativeLoaded = loaded;
    }

    private static Bitmap decodeWithoutGainmap(InputStream inputStream,
            BitmapFactory.Options opts) {
        Bitmap bitmap = BitmapFactory.decodeStream(inputStream, null, opts);
        if (bitmap != null && bitmap.hasGainmap()) {
            bitmap.setGainmap(null);
        }
        return bitmap;
    }

    // The gallery converts these fields to and from android.graphics.Gainmap
    // one to one. AOSP has no HDR scale, for which the gallery reads -1.
    private static GainmapInfo decodeGainmap(InputStream inputStream, int sampleSize,
            boolean withGainmap) {
        BitmapFactory.Options opts = new BitmapFactory.Options();
        opts.inSampleSize = Math.max(1, sampleSize);
        opts.inPreferredConfig = Bitmap.Config.RGB_565;
        opts.inScaled = false;
        Bitmap bitmap = BitmapFactory.decodeStream(inputStream, null, opts);
        if (bitmap == null) {
            return null;
        }
        try {
            Gainmap gainmap = bitmap.getGainmap();
            if (gainmap == null) {
                return null;
            }
            GainmapInfo info = new GainmapInfo();
            info.mIsJpegR = true;
            info.mGainmapRatioMin = gainmap.getRatioMin();
            info.mGainmapRatioMax = gainmap.getRatioMax();
            info.mGainmapGamma = gainmap.getGamma();
            info.mEpsilonSdr = gainmap.getEpsilonSdr();
            info.mEpsilonHdr = gainmap.getEpsilonHdr();
            info.mDisplayRatioSdr = gainmap.getMinDisplayRatioForHdrTransition();
            info.mDisplayRatioHdr = gainmap.getDisplayRatioForFullHdr();
            info.mHdrScale = -1f;
            info.mGainmap = withGainmap ? gainmap.getGainmapContents() : null;
            return info;
        } finally {
            bitmap.recycle();
        }
    }

    private static int nativeCompressFormat(Bitmap.CompressFormat format) {
        if (format == Bitmap.CompressFormat.JPEG) {
            return ANDROID_BITMAP_COMPRESS_FORMAT_JPEG;
        }
        if (format == Bitmap.CompressFormat.PNG) {
            return ANDROID_BITMAP_COMPRESS_FORMAT_PNG;
        }
        if (format == Bitmap.CompressFormat.WEBP_LOSSY) {
            return ANDROID_BITMAP_COMPRESS_FORMAT_WEBP_LOSSY;
        }
        if (format == Bitmap.CompressFormat.WEBP_LOSSLESS) {
            return ANDROID_BITMAP_COMPRESS_FORMAT_WEBP_LOSSLESS;
        }
        Log.e(TAG, "format " + format + " has no corresponding native compress format!");
        return -1;
    }

    public static GainmapInfo demuxFile(FileDescriptor fd) throws IOException {
        try (FileInputStream inputStream = new FileInputStream(fd)) {
            if (!sNativeLoaded) {
                return decodeGainmap(inputStream, DEMUX_SAMPLE_SIZE, false);
            }
            return nativeDemuxFile(inputStream, new byte[DECODE_BUFFER_SIZE]);
        } catch (Exception e) {
            Log.e(TAG, "Unable to parse this file: " + e);
            return null;
        }
    }

    public static GainmapInfo demuxFile(InputStream inputStream) {
        try {
            if (!sNativeLoaded) {
                return decodeGainmap(inputStream, DEMUX_SAMPLE_SIZE, false);
            }
            return nativeDemuxFile(inputStream, new byte[DECODE_BUFFER_SIZE]);
        } catch (Exception e) {
            Log.e(TAG, "Unable to parse this file: " + e);
            return null;
        }
    }

    public static Bitmap decodeBaseJpeg(FileDescriptor fd, BitmapFactory.Options opts)
            throws IOException {
        try (FileInputStream inputStream = new FileInputStream(fd)) {
            if (!sNativeLoaded) {
                return decodeWithoutGainmap(inputStream, opts);
            }
            return nativeDecodeBaseJpeg(inputStream, new byte[DECODE_BUFFER_SIZE], opts);
        } catch (Exception e) {
            Log.e(TAG, "Unable to parse this file: " + e);
            return null;
        }
    }

    public static Bitmap decodeBaseJpeg(InputStream inputStream, BitmapFactory.Options opts) {
        try {
            if (!sNativeLoaded) {
                return decodeWithoutGainmap(inputStream, opts);
            }
            return nativeDecodeBaseJpeg(inputStream, new byte[DECODE_BUFFER_SIZE], opts);
        } catch (Exception e) {
            Log.e(TAG, "Unable to parse this file: " + e);
            return null;
        }
    }

    public static GainmapInfo decodeGainmapAndMetadata(FileDescriptor fd, int sampleSize)
            throws IOException {
        try (FileInputStream inputStream = new FileInputStream(fd)) {
            if (!sNativeLoaded) {
                return decodeGainmap(inputStream, sampleSize, true);
            }
            return nativeDecodeGainmapAndMetadata(
                    inputStream, new byte[DECODE_BUFFER_SIZE], sampleSize);
        } catch (Exception e) {
            Log.e(TAG, "Unable to parse this file: " + e);
            return null;
        }
    }

    public static GainmapInfo decodeGainmapAndMetadata(InputStream inputStream, int sampleSize) {
        try {
            if (!sNativeLoaded) {
                return decodeGainmap(inputStream, sampleSize, true);
            }
            return nativeDecodeGainmapAndMetadata(
                    inputStream, new byte[DECODE_BUFFER_SIZE], sampleSize);
        } catch (Exception e) {
            Log.e(TAG, "Unable to parse this file: " + e);
            return null;
        }
    }

    public static boolean compressAlpha8(
            Bitmap bitmap, Bitmap.CompressFormat format, int quality, OutputStream stream) {
        if (bitmap == null || stream == null) {
            Log.e(TAG, "bitmap or stream is null");
            return false;
        }
        int nativeFormat = nativeCompressFormat(format);
        if (nativeFormat != ANDROID_BITMAP_COMPRESS_FORMAT_JPEG
                && nativeFormat != ANDROID_BITMAP_COMPRESS_FORMAT_PNG) {
            Log.e(TAG, "illegal format");
            return false;
        }
        if (quality < 0 || quality > 100) {
            Log.e(TAG, "quality must be 0..100");
            return false;
        }
        if (!sNativeLoaded) {
            return false;
        }
        try {
            return nativeCompressAlpha8(
                    bitmap, nativeFormat, quality, stream, new byte[WORKING_COMPRESS_STORAGE]);
        } catch (Exception e) {
            Log.e(TAG, "Unable to compress this bitmap: " + e);
            return false;
        }
    }
}
