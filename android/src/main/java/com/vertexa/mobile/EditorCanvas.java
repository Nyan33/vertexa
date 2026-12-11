package com.vertexa.mobile;

import android.content.Context;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Matrix;
import android.graphics.Paint;
import android.graphics.Path;
import android.graphics.PorterDuff;
import android.graphics.PorterDuffXfermode;
import android.view.MotionEvent;
import android.view.View;
import android.util.LruCache;

final class EditorCanvas extends View implements InkContacts.Handler {
    interface Events { void committed(); void rejected(); boolean playing(); }
    private final NativeDoc doc;
    private final Events events;
    final InkContacts contacts;
    private final Paint p=new Paint(Paint.ANTI_ALIAS_FLAG|Paint.FILTER_BITMAP_FLAG);
    private final Matrix bitmapMatrix=new Matrix();
    private final Path path=new Path();
    private final float[] matrixValues={0,0,0,0,0,0,0,0,1};
    private final PorterDuffXfermode clear=new PorterDuffXfermode(PorterDuff.Mode.CLEAR);
    private final LruCache<Integer,Bitmap> bitmaps=new LruCache<Integer,Bitmap>(32*1024*1024) {
        @Override protected int sizeOf(Integer id,Bitmap b) { return b.getByteCount(); }
    };
    private int[] scene=new int[0], onion=new int[0];
    private int w=1280,h=720,bg=Color.WHITE,frame=1;
    private float startX,startY,panX,panY,scale=1,zoom=1,inkX,inkY;
    private int tint=0xff252035;
    private float width=16;
    boolean eraser, showOnion;
    private boolean marking, temporaryErase;

    EditorCanvas(Context c,NativeDoc doc,Events events) {
        super(c);
        this.doc=doc;this.events=events;
        contacts=new InkContacts(this);
        setFocusable(true);setContentDescription("Drawing canvas");
        setBackgroundColor(0xff171923);
    }
    void brush(int color,float size,boolean erase,boolean stylusOnly) {
        tint=color;width=size;eraser=erase;contacts.penOnly=stylusOnly;
    }
    void resetCamera() { zoom=1;panX=panY=0;updateCamera();invalidate(); }
    void refresh(int[] info) {
        boolean reshape=w!=info[0]||h!=info[1];
        w=Math.max(1,info[0]);h=Math.max(1,info[1]);frame=info[2];bg=info[6];
        if(reshape) resetCamera();
        scene=NativeDoc.nScene(doc.h,frame,false);
        onion=showOnion&&frame>1?NativeDoc.nScene(doc.h,frame-1,false):new int[0];
        invalidate();
    }
    void clearCache() { bitmaps.evictAll(); }
    private void updateCamera() {
        float pad=16*getResources().getDisplayMetrics().density;
        scale=Math.max(.001f,Math.min((getWidth()-pad)/w,(getHeight()-pad)/h))*zoom;
        startX=(getWidth()-w*scale)*.5f+panX;
        startY=(getHeight()-h*scale)*.5f+panY;
    }
    @Override protected void onSizeChanged(int x,int y,int oldX,int oldY) { updateCamera(); }
    private Bitmap bitmap(int id) {
        Bitmap b=bitmaps.get(id);
        if(b==null) {
            int[] r=NativeDoc.nBitmap(id);
            if(r==null||r.length<3) return null;
            b=Bitmap.createBitmap(r,2,r[0],r[0],r[1],Bitmap.Config.ARGB_8888);
            bitmaps.put(id,b);
        }
        return b;
    }
    private static float f(int raw) { return Float.intBitsToFloat(raw); }
    private void paint(Canvas c,int[] packet) {
        int i=0,base=c.save();
        while(i<packet.length) {
            int op=packet[i++];
            if(op==1) c.saveLayerAlpha(0,0,w,h,packet[i++]);
            else if(op==2) c.restore();
            else if(op==5) {
                Bitmap b=bitmap(packet[i++]);int alpha=packet[i++];
                float a=f(packet[i++]), y=f(packet[i++]), x=f(packet[i++]),d=f(packet[i++]),tx=f(packet[i++]),ty=f(packet[i++]);
                if(b!=null) {
                    matrixValues[0]=a;matrixValues[1]=x;matrixValues[2]=tx;
                    matrixValues[3]=y;matrixValues[4]=d;matrixValues[5]=ty;
                    bitmapMatrix.setValues(matrixValues);p.setAlpha(alpha);c.drawBitmap(b,bitmapMatrix,p);p.setAlpha(255);
                }
            } else if(op==3||op==4) {
                p.setColor(packet[i++]);boolean erase=packet[i++]!=0;int n=packet[i++];
                if(erase) p.setXfermode(clear);
                path.rewind();
                if(op==4) {
                    path.setFillType(Path.FillType.EVEN_ODD);
                    for(int j=0;j<n;j++) {
                        float x=f(packet[i++]),y=f(packet[i++]);
                        if(packet[i++]!=0) { if(j>0) path.close();path.moveTo(x,y); }
                        else path.lineTo(x,y);
                    }
                    if(n>0) path.close();
                } else {
                    path.setFillType(Path.FillType.WINDING);
                    float px=0,py=0,pr=0;
                    for(int j=0;j<n;j++) {
                        float x=f(packet[i++]),y=f(packet[i++]),r=f(packet[i++]);
                        if(j>0) {
                            float dx=x-px,dy=y-py,len=(float)Math.hypot(dx,dy);
                            if(len>.001f) {
                                float nx=-dy/len,ny=dx/len;
                                path.moveTo(px+nx*pr,py+ny*pr);path.lineTo(px-nx*pr,py-ny*pr);
                                path.lineTo(x-nx*r,y-ny*r);path.lineTo(x+nx*r,y+ny*r);path.close();
                            }
                        }
                        path.addCircle(x,y,r,Path.Direction.CW);
                        px=x;py=y;pr=r;
                    }
                }
                c.drawPath(path,p);p.setXfermode(null);
            } else break;
        }
        c.restoreToCount(base);
    }
    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        int start=c.save();
        c.translate(startX,startY);c.scale(scale,scale);
        p.setColor(0xff0f1117);
        c.drawRect(3,4,w+3,h+4,p);
        p.setColor(bg);c.drawRect(0,0,w,h,p);
        c.clipRect(0,0,w,h);
        if(onion.length>0 && !events.playing()) {
            int layer=c.saveLayerAlpha(0,0,w,h,45);paint(c,onion);c.restoreToCount(layer);
        }
        paint(c,scene);
        if(marking) {
            if(temporaryErase||eraser) {
                p.setColor(0xff8a66dc);p.setStyle(Paint.Style.STROKE);p.setStrokeWidth(1.25f/scale);
                c.drawCircle(inkX,inkY,width*.5f,p);p.setStyle(Paint.Style.FILL);
            } else paint(c,NativeDoc.nScene(doc.h,frame,true));
        }
        c.restoreToCount(start);
    }
    @Override public boolean onTouchEvent(MotionEvent e) { return contacts.touch(e); }
    @Override public boolean begin(float x,float y,boolean eraserTip) {
        if(events.playing()) return false;
        float xx=(x-startX)/scale,yy=(y-startY)/scale;
        if(xx<0||yy<0||xx>w||yy>h) return false;
        temporaryErase=eraserTip;
        marking=NativeDoc.nStart(doc.h,width,tint,eraser||eraserTip);
        if(!marking) events.rejected();
        return marking;
    }
    @Override public void sample(float x,float y,float pressure) {
        inkX=Math.max(0,Math.min(w,(x-startX)/scale));inkY=Math.max(0,Math.min(h,(y-startY)/scale));
        NativeDoc.nSample(doc.h,inkX,inkY,pressure);
        postInvalidateOnAnimation();
    }
    @Override public void finish(boolean commit) {
        boolean changed=NativeDoc.nFinish(doc.h,commit);
        marking=false;
        if(changed) events.committed();
        else invalidate();
    }
    @Override public void navigate(float x,float y,float dx,float dy,float factor) {
        float sx=(x-dx-startX)/scale,sy=(y-dy-startY)/scale;
        zoom=Math.max(.5f,Math.min(12f,zoom*factor));
        updateCamera();
        panX+=x-(startX+sx*scale);panY+=y-(startY+sy*scale);
        updateCamera();invalidate();
    }
}
