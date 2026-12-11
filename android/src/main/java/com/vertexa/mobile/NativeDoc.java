package com.vertexa.mobile;

/** One instance owns a shared Vertexa Doc and its C history. Call on the UI thread. */
final class NativeDoc implements AutoCloseable {
    static { System.loadLibrary("vertexa_mobile"); }
    final long h = nCreate();
    @Override public void close() { nFree(h); }
    static native long nCreate();
    static native void nFree(long h);
    static native void nReset(long h, boolean demo);
    static native String nLoad(long h, String path);
    static native boolean nSave(long h, String path);
    static native int[] nInfo(long h);
    static native int[] nKeys(long h);
    static native boolean nSeek(long h, int frame);
    static native boolean nUndo(long h, boolean redo);
    static native boolean nFrame(long h, boolean copy);
    static native int nBrushCount();
    static native int nBrushGroup(int id);
    static native String nBrushName(int id, boolean detail);
    static native int[] nBrushPreview(int id);
    static native boolean nStart(long h, int preset, float width, int color, boolean erase, boolean smart, float unit, long now);
    static native boolean nSample(long h, float x, float y, float pressure, long now);
    static native int nSmartTick(long h, long now);
    static native boolean nFinish(long h, boolean commit, long now);
    static native int[] nScene(long h, int frame, boolean live);
    static native int[] nLayers(long h);
    static native String nLayerName(long h, int id);
    static native boolean nLayer(long h, int id, int action);
    static native int[] nAssets(long h);
    static native String nAssetName(long h, int id);
    static native int nImportImage(long h, byte[] encoded);
    static native boolean nPlace(long h, int id, float x, float y);
    static native int[] nBitmap(int id);
    static native int[] nPickers(long h);
    static native String nVariant(long h, int sym, int frame);
    static native boolean nPick(long h, int item, int frame);
}
