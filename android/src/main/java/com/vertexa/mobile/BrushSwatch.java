package com.vertexa.mobile;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Paint;
import android.view.View;

final class BrushSwatch extends View {
    private static final float WIDTH=240, HEIGHT=56;
    private final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);
    private final InkPath ink=new InkPath();
    private final int[] stroke;

    BrushSwatch(Context c,int preset) {
        super(c);
        stroke=NativeDoc.nBrushPreview(preset);
        setImportantForAccessibility(IMPORTANT_FOR_ACCESSIBILITY_NO); // row announces name and selection
    }
    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        if(stroke.length==0) return;
        float scale=Math.min(getWidth()/WIDTH,getHeight()/HEIGHT);
        int start=c.save();
        c.translate((getWidth()-WIDTH*scale)*.5f,(getHeight()-HEIGHT*scale)*.5f);
        c.scale(scale,scale);
        ink.draw(c,p,stroke[0],stroke,1);
        c.restoreToCount(start);
    }
}
