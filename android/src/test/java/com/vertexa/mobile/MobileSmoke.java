package com.vertexa.mobile;

import android.app.Dialog;
import android.app.Instrumentation;
import android.content.Context;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Bitmap;
import android.graphics.Canvas;
import android.os.Bundle;
import android.os.SystemClock;
import android.view.Gravity;
import android.view.InputDevice;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewGroup;
import android.widget.ScrollView;

import java.io.File;
import java.lang.reflect.Field;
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
            c.layout(0,0,640,400);c.refresh(NativeDoc.nInfo(doc.h));c.brush(0,0xff302342,24,false,false);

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

            c.resetCamera();c.brush(0,0xff302342,24,false,true);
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
    private static View findWithPrefix(View view,String prefix) {
        CharSequence text=view.getContentDescription();
        if(text!=null&&text.toString().startsWith(prefix)) return view;
        if(view instanceof ViewGroup) {
            ViewGroup group=(ViewGroup)view;
            for(int i=0;i<group.getChildCount();i++) {
                View found=findWithPrefix(group.getChildAt(i),prefix);
                if(found!=null) return found;
            }
        }
        return null;
    }
    private static Dialog picker(MainActivity app) throws Exception {
        Field f=MainActivity.class.getDeclaredField("brushPicker");
        f.setAccessible(true);
        return (Dialog)f.get(app);
    }
    private static void brushPicker(MainActivity app) throws Exception {
        android.content.SharedPreferences prefs=app.getPreferences(0);
        int previous=prefs.getInt("lastBrush",-1);
        try {
            View root=phoneBounds(app,360,600,Configuration.ORIENTATION_PORTRAIT);
            findControl(root,"Eraser").performClick();
            require(findWithPrefix(root,"Draw with ")!=null,"Eraser does not offer a return to the last brush");
            findWithPrefix(root,"Draw with ").performClick();
            require(picker(app)==null,"Returning from eraser unexpectedly opened the picker");
            require(findWithPrefix(root,"Draw brush: ").performClick(),"Active Draw did not open the picker");
            Dialog sheet=picker(app);
            require(sheet!=null&&sheet.isShowing()&&sheet.getWindow().getAttributes().gravity==Gravity.BOTTOM,
                    "Brush picker did not become a portrait bottom sheet");
            View dialog=sheet.getWindow().getDecorView();
            require(findControl(dialog,"Brush category: Markers").performClick(),"Marker filter tap failed");
            require(findWithPrefix(dialog,"Flex Nib,")==null,"Marker filter did not change the actual rows");
            findControl(dialog,"Brush category: Ink").performClick();
            require(findWithPrefix(dialog,"Flex Nib,").performClick(),"Could not select the Flex Nib on the real list");
            require(prefs.getInt("lastBrush",-1)==3&&findWithPrefix(root,"Draw brush: Flex Nib")!=null,
                    "Picker did not activate and remember the selected preset");
            findControl(root,"Eraser").performClick();
            findWithPrefix(root,"Draw with Flex Nib").performClick();
            require(findWithPrefix(root,"Draw brush: Flex Nib")!=null,"Eraser replaced the chosen ink");
            root=phoneBounds(app,640,300,Configuration.ORIENTATION_LANDSCAPE);
            findWithPrefix(root,"Draw brush: Flex Nib").performClick();
            Dialog side=picker(app);
            require(side!=null&&side.isShowing()&&
                    side.getWindow().getAttributes().gravity==(Gravity.RIGHT|Gravity.CENTER_VERTICAL),
                    "Brush picker did not become a landscape side panel");
            findControl(side.getWindow().getDecorView(),"Close brushes").performClick();
            require(prefs.getInt("lastBrush",-1)==3,"Cancel changed the last brush");
            selectedInk(app,prefs.getInt("lastBrush",0));
        } finally {
            if(picker(app)!=null) picker(app).dismiss();
            if(previous<0) prefs.edit().remove("lastBrush").commit();
            else prefs.edit().putInt("lastBrush",previous).commit();
        }
    }
    private static void selectedInk(Context context,int chosen) {
        try(NativeDoc doc=new NativeDoc()) {
            EditorCanvas c=new EditorCanvas(context,doc,new EditorCanvas.Events() {
                public void committed() {}
                public void rejected() { throw new AssertionError("Chosen nib could not draw"); }
                public boolean playing() { return false; }
            });
            measure(c,320,220);c.refresh(NativeDoc.nInfo(doc.h));c.brush(chosen,0xff603455,30,false,true);
            float x=c.getWidth()*.30f,y=c.getHeight()*.50f,end=c.getWidth()*.70f;
            int pen=MotionEvent.TOOL_TYPE_STYLUS;
            one(c,MotionEvent.ACTION_DOWN,0,pen,x,y,.16f);
            require(NativeDoc.nScene(doc.h,1,true)[0]==InkPath.NIB,"Live stroke ignored the selected nib");
            one(c,MotionEvent.ACTION_CANCEL,0,pen,x,y,0);
            require(empty(doc),"Cancel committed a picked brush");
            one(c,MotionEvent.ACTION_DOWN,0,pen,x,y,.16f);
            for(int i=1;i<12;i++)
                one(c,MotionEvent.ACTION_MOVE,0,pen,x+(end-x)*i/12,y,.16f+.065f*i);
            one(c,MotionEvent.ACTION_UP,0,pen,end,y,0);
            int[] packet=NativeDoc.nScene(doc.h,1,false);
            require(packet[0]==InkPath.NIB&&packet[4]==0&&packet[1]==0xff603455,"Commit changed the chosen tip or ink color");
            float min=Float.MAX_VALUE,max=0;
            for(int i=11;i<packet.length;i+=3) {
                float r=Float.intBitsToFloat(packet[i]);min=Math.min(r,min);max=Math.max(r,max);
            }
            require(max>min*1.5f,"Pressure didn't change the selected nib width");
            File path=new File(context.getCacheDir(),"mobile-brush-smoke.vxa");
            require(NativeDoc.nSave(doc.h,path.toString()),"Could not save chosen nib");
            try(NativeDoc again=new NativeDoc()) {
                require(NativeDoc.nLoad(again.h,path.toString())==null&&
                        java.util.Arrays.equals(packet,NativeDoc.nScene(again.h,1,false)),
                        "VXA reopen lost nib shape or color");
            } finally { path.delete(); }
            require(NativeDoc.nUndo(doc.h,false)&&empty(doc),"Chosen nib wasn't one undoable stroke");
        }
        // Prove the preview emits visible pixels with the real Canvas ink path.
        BrushSwatch sample=new BrushSwatch(context,chosen);measure(sample,240,54);
        Bitmap bmp=Bitmap.createBitmap(sample.getWidth(),sample.getHeight(),Bitmap.Config.ARGB_8888);
        sample.draw(new Canvas(bmp));
        int painted=0;
        for(int x=0;x<bmp.getWidth();x++) for(int y=0;y<bmp.getHeight();y++)
            if((bmp.getPixel(x,y)>>>24)>0) painted++;
        bmp.recycle();
        require(painted>100,"Nib preview was blank");
    }
    private static float lineError(int[] packet) {
        require(packet.length>12&&packet[0]==InkPath.STROKE,"Expected an ordinary round brush");
        float a=Float.intBitsToFloat(packet[4]),b=Float.intBitsToFloat(packet[5]);
        float endX=Float.intBitsToFloat(packet[packet.length-3]),endY=Float.intBitsToFloat(packet[packet.length-2]);
        float dx=endX-a,dy=endY-b,len=(float)Math.hypot(dx,dy),max=0;
        for(int i=4;i<packet.length;i+=3) {
            float x=Float.intBitsToFloat(packet[i]),y=Float.intBitsToFloat(packet[i+1]);
            max=Math.max(max,Math.abs((y-b)*dx-(x-a)*dy)/len);
        }
        return max;
    }
    private void smartDwell(MainActivity app) throws Exception {
        AtomicReference<NativeDoc> doc=new AtomicReference<>();
        AtomicReference<EditorCanvas> canvas=new AtomicReference<>();
        AtomicReference<Throwable> fail=new AtomicReference<>();
        float[] end=new float[2];
        final int pen=MotionEvent.TOOL_TYPE_STYLUS;
        try {
            runOnMainSync(()->{
                try {
                    NativeDoc m=new NativeDoc();doc.set(m);
                    EditorCanvas c=new EditorCanvas(app,m,new EditorCanvas.Events() {
                        public void committed() {}
                        public void rejected() { throw new AssertionError("Smart Shape ink rejected"); }
                        public boolean playing() { return false; }
                    });canvas.set(c);
                    app.addContentView(c,new ViewGroup.LayoutParams(600,320)); // attached so View.post can fire
                    c.measure(View.MeasureSpec.makeMeasureSpec(600,View.MeasureSpec.EXACTLY),
                                View.MeasureSpec.makeMeasureSpec(320,View.MeasureSpec.EXACTLY));
                    c.layout(0,0,600,320);c.refresh(NativeDoc.nInfo(m.h));
                    c.brush(0,0xff603455,22,false,true);c.smartShape(true);
                    float d=app.getResources().getDisplayMetrics().density;
                    one(c,MotionEvent.ACTION_DOWN,0,pen,100,155,.13f);
                    for(int i=1;i<=26;i++) {
                        end[0]=100+9*i;end[1]=155+1.30f*d*(float)Math.sin(.41*i);
                        one(c,MotionEvent.ACTION_MOVE,0,pen,end[0],end[1],.13f+.03f*i);
                    }
                    require(lineError(NativeDoc.nScene(m.h,1,true))>1,"Preview snapped without dwell");
                    require(empty(m),"Snap must not create a key before UP");
                } catch(Throwable t) { fail.set(t); }
            });
            if(fail.get()!=null) throw new AssertionError(fail.get());
            SystemClock.sleep(800); // instrumentation thread only; no extra touch packets
            runOnMainSync(()->{
                try {
                    NativeDoc m=doc.get(); EditorCanvas c=canvas.get();
                    require(lineError(NativeDoc.nScene(m.h,1,true))<.015f,
                            "Stationary hold did not preview on its own Handler timer");
                    require(empty(m),"Timer committed before lifting");
                    one(c,MotionEvent.ACTION_UP,0,pen,end[0],end[1],0);
                    require(lineError(NativeDoc.nScene(m.h,1,false))<.015f,"Lift did not commit the preview geometry");
                    require(NativeDoc.nUndo(m.h,false)&&empty(m)&&!NativeDoc.nUndo(m.h,false),
                            "A snapped shape did not undo as one stroke");
                    one(c,MotionEvent.ACTION_DOWN,0,pen,100,155,.24f);
                    for(int i=1;i<=16;i++) one(c,MotionEvent.ACTION_MOVE,0,pen,100+11*i,155,.62f);
                } catch(Throwable t) { fail.set(t); }
            });
            if(fail.get()!=null) throw new AssertionError(fail.get());
            SystemClock.sleep(800);
            runOnMainSync(()->{
                try {
                    require(NativeDoc.nScene(doc.get().h,1,true).length>0,"Cancel test lost the preview too soon");
                    one(canvas.get(),MotionEvent.ACTION_CANCEL,0,pen,276,155,.62f);
                    require(empty(doc.get())&&NativeDoc.nScene(doc.get().h,1,true).length==0,
                            "Android cancel resurrected a snapped mark");
                } catch(Throwable t) { fail.set(t); }
            });
            if(fail.get()!=null) throw new AssertionError(fail.get());
        } finally {
            runOnMainSync(()->{
                if(canvas.get()!=null) {
                    canvas.get().contacts.cancel();
                    if(canvas.get().getParent() instanceof ViewGroup)
                        ((ViewGroup)canvas.get().getParent()).removeView(canvas.get());
                }
                if(doc.get()!=null) doc.get().close();
            });
        }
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
                try { ink(getTargetContext());demo();smallWorkspace(editor);brushPicker(editor); }
                catch(Throwable failure) { error.set(failure); }
            });
            if(error.get()==null) smartDwell(editor);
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
            result.putString("stream","\nPASS: stylus down, history, pressure, palm/Cancel, eraser, Pen only, pinch, Undo/Redo, frames, VXA save/reopen, animated rig, Frame Picker, 240dp header, collapsed stepping, 300dp landscape dock, real categorized brush picker, nib pressure/cancel/save and visible swatches, Smart Shape hold without more touch and one Undo\n");
            finish(android.app.Activity.RESULT_OK,result);
        } else {
            result.putString("stream","\nFAIL: "+android.util.Log.getStackTraceString(error.get())+"\n");
            finish(android.app.Activity.RESULT_CANCELED,result);
        }
    }
}
