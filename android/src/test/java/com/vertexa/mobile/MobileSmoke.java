package com.vertexa.mobile;

import android.app.Instrumentation;
import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ScrollView;

import java.io.File;
import java.util.concurrent.atomic.AtomicReference;

/** Runs in the signed preview process; tests isolated model/Canvas instances. */
public final class MobileSmoke extends Instrumentation {
    private static void require(boolean valid,String detail) {
        if(!valid) throw new AssertionError(detail);
    }
    private static MotionEvent event(int action,int flags,int[] ids,int[] types,float[] x,float[] y,float[] p) {
        MotionEvent.PointerProperties[] props=new MotionEvent.PointerProperties[ids.length];
        MotionEvent.PointerCoords[] pos=new MotionEvent.PointerCoords[ids.length];
        for(int i=0;i<ids.length;i++) {
            props[i]=new MotionEvent.PointerProperties();props[i].id=ids[i];props[i].toolType=types[i];
            pos[i]=new MotionEvent.PointerCoords();pos[i].x=x[i];pos[i].y=y[i];pos[i].pressure=p[i];
        }
        long now=SystemClock.uptimeMillis();
        return MotionEvent.obtain(now-20,now,action,ids.length,props,pos,0,0,1,1,-1,0,
            types[0]==MotionEvent.TOOL_TYPE_FINGER?InputDevice.SOURCE_TOUCHSCREEN:InputDevice.SOURCE_STYLUS,flags);
    }
    private static void dispatch(EditorCanvas canvas,MotionEvent e) {
        canvas.dispatchTouchEvent(e);e.recycle();
    }
    private static void one(EditorCanvas c,int action,int flags,int kind,float x,float y,float p) {
        dispatch(c,event(action,flags,new int[]{7},new int[]{kind},new float[]{x},new float[]{y},new float[]{p}));
    }
    private static boolean empty(NativeDoc d) { return NativeDoc.nScene(d.h,1,false).length==0; }
    private static void ink(Context context) {
        final int pen=MotionEvent.TOOL_TYPE_STYLUS,finger=MotionEvent.TOOL_TYPE_FINGER;
        try(NativeDoc doc=new NativeDoc()) {
            EditorCanvas c=new EditorCanvas(context,doc,new EditorCanvas.Events() {
                public void committed() {}
                public void rejected() { throw new AssertionError("Unexpected drawing-layer rejection"); }
                public boolean playing() { return false; }
            });
            c.measure(View.MeasureSpec.makeMeasureSpec(640,View.MeasureSpec.EXACTLY),
                      View.MeasureSpec.makeMeasureSpec(400,View.MeasureSpec.EXACTLY));
            c.layout(0,0,640,400);c.refresh(NativeDoc.nInfo(doc.h));c.brush(0xff302342,24,false,false);

            one(c,MotionEvent.ACTION_DOWN,0,pen,130,160,.12f);
            require(empty(doc),"Down mutates the document before commit");
            require(NativeDoc.nScene(doc.h,1,true).length>=7,"No ink preview until mouse click or movement");
            dispatch(c,event(MotionEvent.ACTION_POINTER_DOWN|(1<<MotionEvent.ACTION_POINTER_INDEX_SHIFT),0,
                new int[]{7,8},new int[]{pen,finger},new float[]{135,220},new float[]{165,190},new float[]{.12f,1}));
            dispatch(c,event(MotionEvent.ACTION_POINTER_UP|(1<<MotionEvent.ACTION_POINTER_INDEX_SHIFT),
                MotionEvent.FLAG_CANCELED,new int[]{7,8},new int[]{pen,finger},new float[]{140,220},
                new float[]{169,190},new float[]{.15f,1}));
            require(NativeDoc.nScene(doc.h,1,true).length>=7,"Rejected palm killed the stylus preview");

            MotionEvent motion=event(MotionEvent.ACTION_MOVE,0,new int[]{7},new int[]{pen},
                new float[]{190},new float[]{172},new float[]{.32f});
            long now=SystemClock.uptimeMillis()+3;
            motion.addBatch(now,250,176,.68f,1,0);
            motion.addBatch(now+3,315,180,.95f,1,0);
            require(motion.getHistorySize()>=2,"Failed to prepare historical pen samples");
            dispatch(c,motion);
            one(c,MotionEvent.ACTION_UP,0,pen,372,183,0f);
            int[] view=NativeDoc.nScene(doc.h,1,false);
            require(view.length>15 && view[0]==3,"No single pressure stroke after lift");
            require(Float.intBitsToFloat(view[view.length-1])>2*Float.intBitsToFloat(view[6]),"Pressure not reflected in the stroke diameter");

            File path=new File(context.getCacheDir(),"mobile-smoke.vxa");
            require(NativeDoc.nSave(doc.h,path.toString()),"VXA save failed");
            try(NativeDoc reopened=new NativeDoc()) {
                require(NativeDoc.nLoad(reopened.h,path.toString())==null,"VXA reopen failed");
                require(java.util.Arrays.equals(view,NativeDoc.nScene(reopened.h,1,false)),"VXA roundtrip changed the stroke");
            } finally { path.delete(); }

            require(NativeDoc.nFrame(doc.h,true),"Append copy failed");
            require(java.util.Arrays.equals(view,NativeDoc.nScene(doc.h,2,false)),"Append copy changed the drawing");
            require(NativeDoc.nFrame(doc.h,false),"Append blank failed");
            require(NativeDoc.nScene(doc.h,3,false).length==0,"Blank third frame contains a copy");
            require(NativeDoc.nUndo(doc.h,false)&&NativeDoc.nUndo(doc.h,false),"Could not Undo both new frames");
            require(NativeDoc.nInfo(doc.h)[3]==1,"Undo did not restore frame count");
            require(NativeDoc.nUndo(doc.h,false)&&empty(doc),"One Undo did not remove the whole stroke");
            require(NativeDoc.nUndo(doc.h,true)&&!empty(doc),"Redo did not restore the pressure stroke");
            require(NativeDoc.nUndo(doc.h,false)&&empty(doc),"Redo/Undo inconsistency");

            one(c,MotionEvent.ACTION_HOVER_MOVE,0,pen,135,160,.6f);
            require(NativeDoc.nScene(doc.h,1,true).length==0,"Hover created ink");
            one(c,MotionEvent.ACTION_DOWN,0,pen,135,160,.4f);
            one(c,MotionEvent.ACTION_UP,MotionEvent.FLAG_CANCELED,pen,140,165,0f);
            require(empty(doc),"Canceled stylus committed ink");
            one(c,MotionEvent.ACTION_DOWN,0,pen,135,160,.4f);
            one(c,MotionEvent.ACTION_CANCEL,0,pen,140,165,.9f);
            require(empty(doc),"ACTION_CANCEL committed ink");

            one(c,MotionEvent.ACTION_DOWN,0,finger,140,160,1);
            dispatch(c,event(MotionEvent.ACTION_POINTER_DOWN|(1<<MotionEvent.ACTION_POINTER_INDEX_SHIFT),0,
                new int[]{7,8},new int[]{finger,finger},new float[]{140,220},new float[]{160,190},new float[]{1,1}));
            dispatch(c,event(MotionEvent.ACTION_MOVE,0,new int[]{7,8},new int[]{finger,finger},
                new float[]{120,250},new float[]{160,200},new float[]{1,1}));
            one(c,MotionEvent.ACTION_UP,0,finger,140,160,1);
            require(empty(doc),"Pinch left a phantom pen mark");

            c.resetCamera();c.brush(0xff302342,24,false,true);
            one(c,MotionEvent.ACTION_DOWN,0,finger,140,160,1);
            one(c,MotionEvent.ACTION_UP,0,finger,140,160,1);
            require(empty(doc),"Finger drew in Pen only mode");
            c.resetCamera();
            one(c,MotionEvent.ACTION_DOWN,0,pen,180,160,0);
            one(c,MotionEvent.ACTION_UP,0,pen,180,160,0);
            int[] tap=NativeDoc.nScene(doc.h,1,false);
            require(tap.length==7 && Float.intBitsToFloat(tap[6])>10,"Unknown-pressure pen tap did not fall back to full width");
            one(c,MotionEvent.ACTION_DOWN,0,MotionEvent.TOOL_TYPE_ERASER,180,160,1);
            one(c,MotionEvent.ACTION_UP,0,MotionEvent.TOOL_TYPE_ERASER,180,160,0);
            int[] after=NativeDoc.nScene(doc.h,1,false);
            require(after[0]==1 && after[9]==3 && after[11]==1,"Physical eraser tip did not create an isolated erase stroke");
        }
    }
    private static void demo() {
        try(NativeDoc doc=new NativeDoc()) {
            NativeDoc.nReset(doc.h,true);
            int[] info=NativeDoc.nInfo(doc.h);
            require(info[10]>0 && info[3]==48,"Built-in rig demo missing");
            require(!java.util.Arrays.equals(NativeDoc.nScene(doc.h,24,false),NativeDoc.nScene(doc.h,35,false)),
                "Demo pose/corrective preview does not animate");
            int layer=0;int[] rows=NativeDoc.nLayers(doc.h);
            for(int i=0;i<rows.length;i+=4)
                if(NativeDoc.nLayerName(doc.h,rows[i]).startsWith("Eyes -")) layer=rows[i];
            require(layer>0&&NativeDoc.nLayer(doc.h,layer,0),"Eye layer missing");
            require(NativeDoc.nSeek(doc.h,20),"Cannot scrub to Blink exposure");
            int[] p=NativeDoc.nPickers(doc.h);
            require(p.length>=4&&p[2]==2&&NativeDoc.nVariant(doc.h,p[1],2).equals("Blink"),"Wrong pose in Frame Picker");
            require(NativeDoc.nPick(doc.h,p[0],1),"Android Frame Picker couldn't change the exposure");
            require(NativeDoc.nPickers(doc.h)[2]==1,"Frame Picker did not display new drawing");
            NativeDoc.nSeek(doc.h,19);
            require(NativeDoc.nPickers(doc.h)[2]==2,"Frame Picker changed an earlier drawing");
            require(NativeDoc.nAssets(doc.h).length>=3,"Separate symbol library missing");
        }
    }
    private static View findControl(View root,String label) {
        if(label.contentEquals(root.getContentDescription()==null?"":root.getContentDescription())) return root;
        if(root instanceof ViewGroup) {
            ViewGroup group=(ViewGroup)root;
            for(int i=0;i<group.getChildCount();i++) {
                View found=findControl(group.getChildAt(i),label);
                if(found!=null) return found;
            }
        }
        return null;
    }
    private static View phoneBounds(MainActivity app,int width,int height,int orientation) {
        Configuration c=new Configuration(app.getResources().getConfiguration());
        c.orientation=orientation;c.screenWidthDp=width;c.screenHeightDp=height;
        app.configureLayout(c);
        View content=((ViewGroup)app.findViewById(android.R.id.content)).getChildAt(0);
        measure(content,width,height);
        return content;
    }
    private static void measure(View view,int width,int height) {
        float d=view.getResources().getDisplayMetrics().density;
        int w=Math.round(d*width),h=Math.round(d*height);
        view.measure(View.MeasureSpec.makeMeasureSpec(w,View.MeasureSpec.EXACTLY),
                     View.MeasureSpec.makeMeasureSpec(h,View.MeasureSpec.EXACTLY));
        view.layout(0,0,w,h);
    }
    private static void smallWorkspace(MainActivity app) {
        View p=phoneBounds(app,240,500,Configuration.ORIENTATION_PORTRAIT);
        View library=findControl(p,"Asset library");
        require(library!=null&&library.getWidth()>0&&library.getRight()<=((View)library.getParent()).getWidth(),
                "The Asset library is clipped in a 240dp header");
        require(findControl(p,"Undo")==null&&findControl(p,"Project file menu")!=null,
                "Narrow header failed to leave room for file commands");
        View collapse=findControl(p,"Hide timeline");
        if(collapse!=null) collapse.performClick();
        measure(p,240,500);
        View prev=findControl(p,"Previous frame"),next=findControl(p,"Next frame");
        require(prev!=null&&next!=null&&next.getRight()<=((View)next.getParent()).getWidth(),
                "Collapsed timeline cannot step frames in a narrow window");
        findControl(p,"Show timeline").performClick();
        View wide=phoneBounds(app,640,300,Configuration.ORIENTATION_LANDSCAPE);
        View fit=findControl(wide,"Fit canvas");
        require(fit!=null&&fit.getParent().getParent() instanceof ScrollView,
                "Landscape dock has clipped controls instead of scrolling");
        ScrollView dock=(ScrollView)fit.getParent().getParent();
        require(dock.getChildAt(0).getHeight()>dock.getHeight(),"Short landscape did not exercise dock overflow");
        dock.scrollTo(0,fit.getBottom());
        require(dock.getScrollY()>0 && fit.getBottom()-dock.getScrollY()<=dock.getHeight(),
                "Cannot scroll far enough to reach Fit");
    }
    @Override public void onCreate(Bundle arg) { super.onCreate(arg);start(); }
    @Override public void onStart() {
        AtomicReference<Throwable> error=new AtomicReference<>();
        MainActivity app=null;
        try {
            app=(MainActivity)startActivitySync(new Intent(getTargetContext(),MainActivity.class)
                    .addFlags(Intent.FLAG_ACTIVITY_NEW_TASK));
            MainActivity editor=app;
            runOnMainSync(()->{
                try { ink(getTargetContext());demo();smallWorkspace(editor); }
                catch(Throwable failure) { error.set(failure); }
            });
        } catch(Throwable failure) {
            error.set(failure);
        } finally {
            if(app!=null) {
                MainActivity editor=app;
                runOnMainSync(editor::finish);
            }
        }
        Bundle result=new Bundle();
        if(error.get()==null) {
            result.putString("stream","\nPASS: stylus down, history, pressure, palm/Cancel, eraser, Pen only, pinch, Undo/Redo, frames, VXA save/reopen, animated rig, Frame Picker, 240dp header, collapsed stepping, 300dp landscape dock\n");
            finish(android.app.Activity.RESULT_OK,result);
        } else {
            result.putString("stream","\nFAIL: "+android.util.Log.getStackTraceString(error.get())+"\n");
            finish(android.app.Activity.RESULT_CANCELED,result);
        }
    }
}
