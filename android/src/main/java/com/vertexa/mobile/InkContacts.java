package com.vertexa.mobile;

import android.view.InputDevice;
import android.view.MotionEvent;

/** Tracks one ink pointer and arbitrates it against the fingers that navigate. */
final class InkContacts {
    interface Handler {
        boolean begin(float x, float y, boolean eraser);
        void sample(float x, float y, float pressure);
        void finish(boolean commit);
        void navigate(float x, float y, float dx, float dy, float factor);
    }
    private final Handler h;
    private static final int NONE = -1;
    private int owner = NONE, a = NONE, b = NONE;
    private boolean pen, nav, blockFinger;
    private float oldX, oldY, oldSpan, lastPressure;
    boolean penOnly;
    InkContacts(Handler h) { this.h = h; }

    private static boolean pen(MotionEvent e, int i) {
        int type=e.getToolType(i);
        return type==MotionEvent.TOOL_TYPE_STYLUS || type==MotionEvent.TOOL_TYPE_ERASER;
    }
    private static boolean finger(MotionEvent e,int i) {
        int type=e.getToolType(i);
        return type==MotionEvent.TOOL_TYPE_FINGER || type==MotionEvent.TOOL_TYPE_UNKNOWN;
    }
    void cancel() {
        end(false);
        a=b=NONE;
        nav=blockFinger=false;
    }
    private void end(boolean commit) {
        if (owner!=NONE) h.finish(commit);
        owner=NONE;
        pen=false;
    }
    static float normalized(float raw,float min,float max,boolean range,boolean lifting,float last) {
        if (lifting && raw<=0) return last;
        if (!Float.isFinite(raw)) return 1f;
        if (range&&Float.isFinite(min)&&Float.isFinite(max)&&max>min)
            return Math.max(0,Math.min(1,(raw-min)/(max-min)));
        // A non-pressure stylus normally reports 0 or the default 1. Some
        // OEM drivers report useful values without advertising a range.
        return raw>0?Math.min(raw,1f):1f;
    }
    private float force(MotionEvent e,int i,int history,boolean lifting) {
        if (!pen) return 1f;
        float raw=history<0?e.getAxisValue(MotionEvent.AXIS_PRESSURE,i)
                :e.getHistoricalAxisValue(MotionEvent.AXIS_PRESSURE,i,history);
        InputDevice device=e.getDevice();
        InputDevice.MotionRange range=device==null?null:device.getMotionRange(MotionEvent.AXIS_PRESSURE,e.getSource());
        lastPressure=normalized(raw,range==null?0:range.getMin(),range==null?1:range.getMax(),range!=null,lifting,lastPressure);
        return lastPressure;
    }
    private void samples(MotionEvent e,int i,boolean lifting) {
        for(int p=0;p<e.getHistorySize();p++)
            h.sample(e.getHistoricalX(i,p),e.getHistoricalY(i,p),force(e,i,p,false));
        h.sample(e.getX(i),e.getY(i),force(e,i,-1,lifting));
    }
    private void begin(MotionEvent e,int i) {
        boolean eraser=e.getToolType(i)==MotionEvent.TOOL_TYPE_ERASER;
        if (!h.begin(e.getX(i),e.getY(i),eraser)) return;
        owner=e.getPointerId(i);
        pen=pen(e,i);
        lastPressure=1;
        samples(e,i,false);
    }
    private void rebase(MotionEvent e,int excluded) {
        a=b=NONE;int ia=NONE,ib=NONE;
        for(int i=0;i<e.getPointerCount();i++) if(i!=excluded&&finger(e,i)) {
            if(ia==NONE) ia=i;
            else { ib=i; break; }
        }
        if(ia==NONE) { nav=false; return; }
        a=e.getPointerId(ia);
        if(ib!=NONE) b=e.getPointerId(ib);
        oldX=ib==NONE?e.getX(ia):(e.getX(ia)+e.getX(ib))*.5f;
        oldY=ib==NONE?e.getY(ia):(e.getY(ia)+e.getY(ib))*.5f;
        oldSpan=ib==NONE?1f:Math.max(1f,(float)Math.hypot(e.getX(ia)-e.getX(ib),e.getY(ia)-e.getY(ib)));
        nav=true;
    }
    private void moveNavigation(MotionEvent e) {
        int i=e.findPointerIndex(a),j=b==NONE?NONE:e.findPointerIndex(b);
        if(i==NONE || (b!=NONE && j==NONE)) { rebase(e,NONE); return; }
        float x=j==NONE?e.getX(i):(e.getX(i)+e.getX(j))*.5f;
        float y=j==NONE?e.getY(i):(e.getY(i)+e.getY(j))*.5f;
        float span=j==NONE?1f:Math.max(1f,(float)Math.hypot(e.getX(i)-e.getX(j),e.getY(i)-e.getY(j)));
        h.navigate(x,y,x-oldX,y-oldY,span/oldSpan);
        oldX=x;oldY=y;oldSpan=span;
    }
    boolean touch(MotionEvent e) {
        int action=e.getActionMasked(),i=e.getActionIndex();
        if(action==MotionEvent.ACTION_CANCEL) { cancel(); return true; }
        if(action==MotionEvent.ACTION_DOWN) cancel();
        if(action==MotionEvent.ACTION_DOWN||action==MotionEvent.ACTION_POINTER_DOWN) {
            if(pen(e,i)) {
                if(owner!=NONE&&pen) return true;
                end(false);nav=false;blockFinger=true;
                begin(e,i);
            } else if(!pen&&!blockFinger) {
                if(e.getPointerCount()>1||penOnly) { end(false);rebase(e,NONE); }
                else begin(e,i);
            }
            return true;
        }
        if(action==MotionEvent.ACTION_MOVE) {
            if(owner!=NONE) {
                int index=e.findPointerIndex(owner);
                if(index==NONE) end(false);else samples(e,index,false);
            } else if(nav&&!blockFinger) moveNavigation(e);
            return true;
        }
        if(action==MotionEvent.ACTION_UP||action==MotionEvent.ACTION_POINTER_UP) {
            int id=e.getPointerId(i);
            if(id==owner) {
                boolean valid=(e.getFlags()&MotionEvent.FLAG_CANCELED)==0;
                if(valid) samples(e,i,true);
                end(valid);
            }
            if(nav&&(id==a||id==b)) rebase(e,i);
            if(action==MotionEvent.ACTION_UP) cancel();
            return true;
        }
        // Hover/scroll are not contacts (and do not start a mark).
        return false;
    }
}
