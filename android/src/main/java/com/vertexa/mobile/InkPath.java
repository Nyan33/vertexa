package com.vertexa.mobile;

import android.graphics.Canvas;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;

/** The native BrushBuilder emits the same ink packet for stage and picker. */
final class InkPath {
    static final int STROKE=3, FILL=4, NIB=6;
    private final Path path=new Path();
    private final Matrix transform=new Matrix();
    private final float[] matrixValues={0,0,0,0,0,0,0,0,1};
    private final PorterDuffXfermode clear=new PorterDuffXfermode(PorterDuff.Mode.CLEAR);

    private static float f(int raw) { return Float.intBitsToFloat(raw); }

    int draw(Canvas c,Paint p,int op,int[] packet,int i) {
        p.setColor(packet[i++]);
        boolean erase=packet[i++]!=0;int n=packet[i++];
        if(erase) p.setXfermode(clear);
        path.rewind();
        if(op==FILL) {
            path.setFillType(Path.FillType.EVEN_ODD);
            for(int j=0;j<n;j++) {
                float x=f(packet[i++]), y=f(packet[i++]);
                if(packet[i++]!=0) { if(j>0) path.close();path.moveTo(x,y); }
                else path.lineTo(x,y);
            }
            if(n>0) path.close();
        } else {
            path.setFillType(Path.FillType.WINDING);
            boolean square=false;
            if(op==NIB) {
                square=packet[i++]!=0;
                matrixValues[0]=f(packet[i++]);matrixValues[3]=f(packet[i++]);
                matrixValues[1]=f(packet[i++]);matrixValues[4]=f(packet[i++]);
                transform.setValues(matrixValues);
            }
            float px=0,py=0,pr=0;
            for(int j=0;j<n;j++) {
                float x=f(packet[i++]),y=f(packet[i++]),r=f(packet[i++]);
                if(j>0) {
                    float dx=x-px,dy=y-py,len=(float)Math.hypot(dx,dy);
                    if(len>.001f) {
                        // Side of the swept circle, ellipse or square on this segment.
                        float nx=square?-Math.signum(dy):-dy/len;
                        float ny=square?Math.signum(dx):dx/len;
                        path.moveTo(px+nx*pr,py+ny*pr);path.lineTo(px-nx*pr,py-ny*pr);
                        path.lineTo(x-nx*r,y-ny*r);path.lineTo(x+nx*r,y+ny*r);path.close();
                    }
                }
                if(square) path.addRect(x-r,y-r,x+r,y+r,Path.Direction.CW);
                else path.addCircle(x,y,r,Path.Direction.CW);
                px=x;py=y;pr=r;
            }
            if(op==NIB) path.transform(transform);
        }
        c.drawPath(path,p);
        p.setXfermode(null);
        return i;
    }
}
