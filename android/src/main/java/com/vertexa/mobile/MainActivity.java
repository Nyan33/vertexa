package com.vertexa.mobile;

import android.app.Activity;
import android.app.AlertDialog;
import android.app.Dialog;
import android.content.Intent;
import android.content.res.Configuration;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.ColorDrawable;
import android.graphics.drawable.GradientDrawable;
import android.net.Uri;
import android.os.Bundle;
import android.os.Handler;
import android.os.Looper;
import android.os.SystemClock;
import android.text.TextUtils;
import android.view.Gravity;
import android.view.View;
import android.view.ViewGroup;
import android.view.Window;
import android.widget.BaseAdapter;
import android.widget.HorizontalScrollView;
import android.widget.LinearLayout;
import android.widget.ScrollView;
import android.widget.SeekBar;
import android.widget.TextView;
import android.widget.Toast;

import java.io.ByteArrayOutputStream;
import java.io.File;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.util.ArrayList;
import java.util.Arrays;

public final class MainActivity extends Activity implements EditorCanvas.Events {
    private static final int PAPER=0xff12141c, PANEL=0xff1a1d28, BUTTON=0xff272a39, LINE=0xff323649;
    private static final int TEXT=0xffefedf8, SUB=0xffbbc0d3, ACCENT=0xffb7aaff, MINT=0xff85e4c1;
    private static final int OPEN_PROJECT=21, SAVE_PROJECT=22, IMPORT_IMAGE=23;
    private static final int SLICE=36;
    private final Handler timer=new Handler(Looper.getMainLooper());
    private NativeDoc model;
    private EditorCanvas canvas;
    private LinearLayout shell, work, dock, frames, timeline, assetsSide;
    private HorizontalScrollView reel;
    private Dialog sheet, brushPicker;
    private TextView undo, redo, play, frameStatus, drawing, erasing, penInput;
    private int brushColor=0xff302342, brushId, brushGroup=-1;
    private float brushWidth=16;
    private boolean penOnly, erase, smartShape, expanded=true, showAssets, landscape, compactHeader, shortLandscape, isPlaying;
    private File recent;
    private int visibleStart=1, cachedFrames=-1, cachedActive=-1, lastPainted=-1;
    private int[] keys=new int[0];
    private long playbackStarted;
    private int playbackFrame=1;
    private final Runnable tick=new Runnable() {
        public void run() {
            if(!isPlaying) return;
            int[] d=info();int fps=Math.max(1,Math.min(120,d[4]));
            long elapsed=SystemClock.uptimeMillis()-playbackStarted;
            int f=1+(int)((playbackFrame-1+elapsed*fps/1000)%d[3]);
            if(d[2]!=f) { NativeDoc.nSeek(model.h,f);refresh(false); }
            timer.postDelayed(this,Math.max(8,500/fps));
        }
    };

    @Override public void onCreate(Bundle state) {
        super.onCreate(state);
        model=new NativeDoc();
        recent=new File(getFilesDir(),"autosave.vxa");
        if(recent.isFile()&&recent.length()<64L*1024*1024) NativeDoc.nLoad(model.h,recent.toString());
        android.content.SharedPreferences settings=getPreferences(MODE_PRIVATE);
        penOnly=settings.getBoolean("penOnly",false);
        smartShape=settings.getBoolean("smartShape",false);
        int last=settings.getInt("lastBrush",0);
        brushId=last>=0&&last<NativeDoc.nBrushCount()?last:0;
        if(state!=null) {
            expanded=state.getBoolean("timeline",true);
            showAssets=state.getBoolean("library",false);
            NativeDoc.nSeek(model.h,state.getInt("frame",1));
        }
        canvas=new EditorCanvas(this,model,this);
        configureLayout(getResources().getConfiguration());
    }
    @Override protected void onSaveInstanceState(Bundle state) {
        state.putBoolean("timeline",expanded);state.putBoolean("library",showAssets);state.putInt("frame",info()[2]);
        super.onSaveInstanceState(state);
    }
    @Override protected void onPause() {
        stop();canvas.contacts.cancel();
        super.onPause();
    }
    @Override protected void onDestroy() {
        stop();
        if(sheet!=null) { sheet.setOnDismissListener(null);sheet.dismiss(); }
        if(brushPicker!=null) brushPicker.dismiss();
        model.close();super.onDestroy();
    }
    @Override public void onConfigurationChanged(Configuration configuration) {
        super.onConfigurationChanged(configuration);
        stop();canvas.contacts.cancel();configureLayout(configuration);
    }
    @Override public boolean playing() { return isPlaying; }
    @Override public void committed() { changed(); }
    @Override public void rejected() { note("Select an unlocked drawing layer without a Warp cage."); }

    private int[] info() { return NativeDoc.nInfo(model.h); }
    private int dp(float d) { return Math.round(d*getResources().getDisplayMetrics().density); }
    private GradientDrawable round(int fill,int outline,float r) {
        GradientDrawable b=new GradientDrawable(); b.setColor(fill); b.setCornerRadius(dp(r));
        if(outline!=0) b.setStroke(dp(1),outline);return b;
    }
    private TextView label(String t,float size,int color) {
        TextView v=new TextView(this);v.setText(t);v.setTextColor(color);v.setTextSize(size);return v;
    }
    private TextView button(String t,String spoken,Runnable run) {
        TextView v=label(t,12,TEXT);v.setTypeface(null,Typeface.BOLD);v.setGravity(Gravity.CENTER);
        v.setSingleLine(true);v.setMinWidth(dp(46));v.setMinHeight(dp(44));v.setPadding(dp(8),0,dp(8),0);
        v.setBackground(round(BUTTON,LINE,9));v.setContentDescription(spoken);
        v.setOnClickListener(ignored->run.run());return v;
    }
    private LinearLayout column() { LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.VERTICAL);return l; }
    private LinearLayout row() { LinearLayout l=new LinearLayout(this);l.setGravity(Gravity.CENTER_VERTICAL);return l; }
    private void add(LinearLayout to,View v,int w,int h,int gap) {
        LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(w<0?w:dp(w),h<0?h:dp(h));
        if(to.getOrientation()==LinearLayout.HORIZONTAL) p.rightMargin=dp(gap);else p.bottomMargin=dp(gap);
        to.addView(v,p);
    }
    private void weight(LinearLayout to,View v) {
        boolean r=to.getOrientation()==LinearLayout.HORIZONTAL;
        to.addView(v,new LinearLayout.LayoutParams(r?0:-1,r?-1:0,1));
    }
    private void state(TextView v,boolean selected,boolean enabled) {
        v.setEnabled(enabled);v.setAlpha(enabled?1:.40f);
        v.setTextColor(selected?0xff171129:TEXT);
        v.setBackground(round(selected?ACCENT:BUTTON,selected?0:LINE,9));
    }
    private void note(String text) { Toast.makeText(this,text,Toast.LENGTH_SHORT).show(); }
    private void changed() {
        if(!NativeDoc.nSave(model.h,recent.toString())) note("Could not save your local copy.");
        refresh(true);
    }
    private void beforeEdit() { stop();canvas.contacts.cancel(); }
    private void togglePlay() {
        canvas.contacts.cancel();
        if(isPlaying) { stop();refresh(false);return; }
        isPlaying=true;playbackFrame=info()[2];playbackStarted=SystemClock.uptimeMillis();
        play.setText("Pause");play.setContentDescription("Pause animation");
        timer.post(tick);
    }
    private void stop() {
        isPlaying=false;timer.removeCallbacks(tick);
        if(play!=null) { play.setText("Play");play.setContentDescription("Play animation"); }
    }
    private void travel(int f) {
        beforeEdit();
        if(NativeDoc.nSeek(model.h,f)) { refresh(false);if(showAssets&&landscape) applyAssets(); }
    }
    private void setBrush() {
        canvas.brush(brushId,brushColor,brushWidth,erase,penOnly);canvas.smartShape(smartShape);
        String name=NativeDoc.nBrushName(brushId,false);
        drawing.setContentDescription(erase?"Draw with "+name:"Draw brush: "+name+"; tap to choose");
        state(drawing,!erase,true);state(erasing,erase,true);state(penInput,penOnly,true);
    }
    private void drawMode() {
        if(erase) { erase=false;setBrush(); }
        else openBrushPicker();
    }

    void configureLayout(Configuration configuration) {
        boolean reopenBrushes=brushPicker!=null&&brushPicker.isShowing();
        if(reopenBrushes) brushPicker.dismiss();
        if(sheet!=null) { sheet.setOnDismissListener(null);sheet.dismiss();sheet=null; }
        if(canvas.getParent()!=null) ((ViewGroup)canvas.getParent()).removeView(canvas);
        landscape=configuration.orientation==Configuration.ORIENTATION_LANDSCAPE;
        compactHeader=configuration.screenWidthDp>0&&configuration.screenWidthDp<320;
        shortLandscape=landscape&&configuration.screenHeightDp>0&&configuration.screenHeightDp<420;
        cachedFrames=-1;cachedActive=-1;lastPainted=-1;
        shell=column();shell.setBackgroundColor(PAPER);
        LinearLayout top=row();top.setPadding(dp(10),dp(4),dp(4),dp(4));top.setBackgroundColor(PANEL);
        if(!compactHeader&&configuration.screenWidthDp>=360) {
            TextView badge=label("V",22,ACCENT);badge.setGravity(Gravity.CENTER);badge.setTypeface(null,Typeface.BOLD);
            badge.setBackground(round(BUTTON,LINE,10));add(top,badge,42,42,9);
        }
        LinearLayout identity=column();identity.setGravity(Gravity.CENTER_VERTICAL);
        TextView word=label("Vertexa",17,TEXT);word.setTypeface(null,Typeface.BOLD);
        word.setSingleLine(true);word.setEllipsize(TextUtils.TruncateAt.END);identity.addView(word);
        if(!compactHeader&&configuration.screenWidthDp>=360) identity.addView(label("MOBILE  /  PREVIEW",9,SUB));
        weight(top,identity);
        undo=button("Undo","Undo",()->{ beforeEdit();if(NativeDoc.nUndo(model.h,false)) changed(); });
        redo=button("Redo","Redo",()->{ beforeEdit();if(NativeDoc.nUndo(model.h,true)) changed(); });
        if(!compactHeader) { add(top,undo,-2,44,4);add(top,redo,-2,44,4); }
        add(top,button("File","Project file menu",this::fileMenu),-2,44,4);
        add(top,button("Library","Asset library",this::toggleAssets),-2,44,4);
        add(shell,top,-1,53,0);
        work=row();work.setGravity(Gravity.TOP);
        weight(work,canvas);
        assetsSide=column();
        if(landscape) {
            // The canvas and assets are separate, then the narrow right-hand tools.
            add(work,assetsSide,configuration.screenWidthDp>=900?246:174,-1,0);
            buildDock();
            ScrollView tools=new ScrollView(this);
            tools.setBackgroundColor(PANEL);
            tools.addView(dock,new ScrollView.LayoutParams(-1,-2));
            add(work,tools,71,-1,0);
        } else buildDock();
        weight(shell,work);
        if(!landscape) {
            HorizontalScrollView tools=new HorizontalScrollView(this);
            tools.setBackgroundColor(PANEL);
            tools.setHorizontalScrollBarEnabled(false);
            tools.addView(dock,new HorizontalScrollView.LayoutParams(-2,-1));
            add(shell,tools,-1,54,0);
        }
        timeline=column();timeline.setBackgroundColor(PANEL);timeline.setPadding(dp(8),dp(4),dp(3),dp(4));
        buildTimeline();
        add(shell,timeline,-1,-2,0);
        setContentView(shell);
        setBrush();refresh(true);applyAssets();
        if(reopenBrushes) openBrushPicker();
    }
    private void buildDock() {
        dock=landscape?column():row();dock.setBackgroundColor(PANEL);dock.setPadding(dp(6),dp(5),dp(3),dp(4));
        drawing=button("Draw ▾","Draw brush",this::drawMode);
        erasing=button("Erase","Eraser",()->{ erase=true;setBrush(); });
        penInput=button("Pen only","Only pen draws",()->{
            beforeEdit();penOnly=!penOnly;getPreferences(MODE_PRIVATE).edit().putBoolean("penOnly",penOnly).apply();
            setBrush();note(penOnly?"Pen draws. Fingers move the view.":"Finger or pen draws; two fingers move the view.");
        });
        TextView ink=button("Ink","Brush color and size",this::inkMenu);
        TextView fit=button("Fit","Fit canvas",()->{ canvas.contacts.cancel();canvas.resetCamera(); });
        for(TextView v:new TextView[]{drawing,erasing,ink,penInput,fit})
            add(dock,v,landscape?-1:-2,44,4);
    }
    private void buildTimeline() {
        timeline.removeAllViews();
        LinearLayout controls=row();
        play=button(isPlaying?"Pause":"Play",isPlaying?"Pause animation":"Play animation",this::togglePlay);
        add(controls,play,-2,44,4);
        frameStatus=label("",11,MINT);frameStatus.setGravity(Gravity.CENTER);
        if(expanded) {
            add(controls,button("Layers","Timeline layers",this::layerMenu),-2,44,4);
            add(controls,button("+ Frame","Add blank or duplicate frame",this::frameMenu),-2,44,4);
            weight(controls,frameStatus);
        } else {
            add(controls,button("‹","Previous frame",()->travel(info()[2]-1)),44,44,3);
            weight(controls,frameStatus);
            add(controls,button("›","Next frame",()->travel(info()[2]+1)),44,44,3);
        }
        add(controls,button(expanded?"⌄":"⌃",expanded?"Hide timeline":"Show timeline",()->{
            expanded=!expanded;buildTimeline();refresh(true);
        }),46,44,3);
        add(timeline,controls,-1,46,0);
        if(!expanded) return;
        LinearLayout strip=row();
        add(strip,button("‹","Previous page of frames",()->{ visibleStart=Math.max(1,visibleStart-SLICE);refresh(true); }),46,44,3);
        reel=new HorizontalScrollView(this);reel.setHorizontalScrollBarEnabled(false);
        frames=row();reel.addView(frames);weight(strip,reel);
        add(strip,button("›","Next page of frames",()->{
            if(visibleStart+SLICE<=info()[3]) { visibleStart+=SLICE;refresh(true); }
        }),46,44,1);
        add(timeline,strip,-1,49,0);
        if(landscape&&!shortLandscape) {
            TextView detail=label("TIMELINE   /   dots mark drawings on the active layer",10,SUB);
            detail.setPadding(dp(8),dp(4),0,0);add(timeline,detail,-1,23,0);
        }
        lastPainted=-1;cachedFrames=-1;
    }
    private void refresh(boolean structural) {
        int[] d=info();int current=d[2], max=d[3];
        state(undo,false,d[7]!=0);state(redo,false,d[8]!=0);
        frameStatus.setText(current+" / "+max+"\n"+d[4]+" fps");
        canvas.refresh(d);
        boolean jumped=current!=lastPainted && (current<visibleStart||current>=visibleStart+SLICE);
        if(jumped||visibleStart>max) visibleStart=((current-1)/SLICE)*SLICE+1;
        if(!expanded) return;
        int[] next=NativeDoc.nKeys(model.h);
        if(structural||jumped||max!=cachedFrames||d[5]!=cachedActive||!Arrays.equals(keys,next)) {
            keys=next;cachedFrames=max;cachedActive=d[5];frames.removeAllViews();
            for(int f=visibleStart;f<=Math.min(max,visibleStart+SLICE-1);f++) {
                final int at=f;String mark="";
                for(int k:keys) if(Math.abs(k)==f) { mark=k>0?"\u2022 ":"\u25cb ";break; }
                TextView v=button(mark+f,"Frame "+f,()->travel(at));v.setTag(at);add(frames,v,47,44,4);
            }
        }
        View selected=null;
        for(int i=0;i<frames.getChildCount();i++) {
            TextView v=(TextView)frames.getChildAt(i);
            boolean yes=((Integer)v.getTag())==current;state(v,yes,true);v.setSelected(yes);
            if(yes) selected=v;
        }
        if(selected!=null && (lastPainted!=current||structural)) {
            int left=selected.getLeft(),right=selected.getRight();
            final View view=selected;
            if(left<reel.getScrollX()||right>reel.getScrollX()+reel.getWidth()||right==0)
                reel.post(()->{ if(view.getParent()==frames) reel.smoothScrollTo(Math.max(0,view.getLeft()-dp(48)),0); });
        }
        lastPainted=current;
    }
    private void frameMenu() {
        new AlertDialog.Builder(this).setTitle("Append a frame")
            .setItems(new String[]{"Blank", "Copy current drawing"},(d,i)->{
                beforeEdit();if(NativeDoc.nFrame(model.h,i==1)) changed();else rejected();
            }).setNegativeButton("Cancel",null).show();
    }
    private void openBrushPicker() {
        beforeEdit();
        if(brushPicker!=null&&brushPicker.isShowing()) return;
        Dialog picker=new Dialog(this);
        brushPicker=picker;
        LinearLayout body=column();
        body.setPadding(dp(13),dp(11),dp(13),dp(10));body.setBackground(round(PANEL,LINE,14));
        LinearLayout header=row();
        LinearLayout title=column();title.setGravity(Gravity.CENTER_VERTICAL);
        TextView heading=label("Brushes",19,TEXT);heading.setTypeface(null,Typeface.BOLD);title.addView(heading);
        TextView current=label("Current: "+NativeDoc.nBrushName(brushId,false),11,SUB);
        current.setSingleLine(true);current.setEllipsize(TextUtils.TruncateAt.END);title.addView(current);
        weight(header,title);
        add(header,button("×","Close brushes",picker::dismiss),46,44,0);
        add(body,header,-1,50,5);

        HorizontalScrollView bar=new HorizontalScrollView(this);
        bar.setHorizontalScrollBarEnabled(false);
        LinearLayout chips=row();bar.addView(chips);add(body,bar,-1,48,8);
        ScrollView scroll=new ScrollView(this);
        LinearLayout list=column();scroll.addView(list);weight(body,scroll);

        final String[] names={"All","Sketch","Ink","Markers"};
        for(int i=0;i<names.length;i++) {
            final int group=i-1;
            TextView chip=button(names[i],"Brush category: "+names[i],()->{
                brushGroup=group;
                for(int j=0;j<chips.getChildCount();j++) {
                    View v=chips.getChildAt(j);v.setSelected(j-1==brushGroup);
                    state((TextView)v,v.isSelected(),true);
                }
                loadBrushRows(list,picker);scroll.scrollTo(0,0);
            });
            chip.setSelected(group==brushGroup);state(chip,chip.isSelected(),true);
            add(chips,chip,-2,44,4);
        }
        loadBrushRows(list,picker);
        picker.setContentView(body);
        picker.setCanceledOnTouchOutside(true);
        picker.setOnDismissListener(d->{ if(brushPicker==picker) brushPicker=null; });
        Window w=picker.getWindow();
        if(w!=null) {
            w.setBackgroundDrawable(new ColorDrawable(Color.TRANSPARENT));
            w.setGravity(landscape?(Gravity.RIGHT|Gravity.CENTER_VERTICAL):Gravity.BOTTOM);
            w.setDimAmount(.32f);
        }
        picker.show();
        if(w!=null) {
            int height=getResources().getDisplayMetrics().heightPixels;
            w.setLayout(landscape?Math.min(dp(360),getResources().getDisplayMetrics().widthPixels):-1,
                        landscape?Math.min(dp(570),Math.max(dp(170),height-dp(42)))
                                 :Math.min(dp(600),Math.round(height*.77f)));
        }
    }
    private void loadBrushRows(LinearLayout list,Dialog picker) {
        list.removeAllViews();
        for(int id=0;id<NativeDoc.nBrushCount();id++) {
            if(brushGroup>=0&&brushGroup!=NativeDoc.nBrushGroup(id)) continue;
            final int choice=id;
            boolean selected=id==brushId;
            LinearLayout card=column();
            card.setPadding(dp(9),dp(6),dp(9),dp(5));
            card.setBackground(round(selected?0xff39314f:BUTTON,selected?ACCENT:LINE,10));
            card.setFocusable(true);card.setSelected(selected);
            String name=NativeDoc.nBrushName(id,false),detail=NativeDoc.nBrushName(id,true);
            card.setContentDescription(name+", "+detail+(selected?", selected":""));
            card.setOnClickListener(v->{
                brushId=choice;erase=false;
                getPreferences(MODE_PRIVATE).edit().putInt("lastBrush",choice).apply();
                setBrush();picker.dismiss();
            });
            TextView title=label(name,14,TEXT);title.setTypeface(null,Typeface.BOLD);
            title.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
            add(card,title,-1,21,0);
            BrushSwatch sample=new BrushSwatch(this,id);
            sample.setBackground(round(0xfff2edf8,0,6));
            add(card,sample,-1,47,2);
            TextView sub=label(detail,11,SUB);
            sub.setImportantForAccessibility(View.IMPORTANT_FOR_ACCESSIBILITY_NO);
            add(card,sub,-1,-2,0);
            add(list,card,-1,-2,7);
        }
    }
    private void inkMenu() {
        LinearLayout content=column();content.setPadding(dp(16),dp(8),dp(16),dp(12));
        TextView size=label("Width: "+Math.round(brushWidth),13,TEXT);content.addView(size);
        SeekBar scale=new SeekBar(this);scale.setMax(118);scale.setProgress(Math.round(brushWidth)-2);
        scale.setContentDescription("Brush width");
        scale.setOnSeekBarChangeListener(new SeekBar.OnSeekBarChangeListener(){
            public void onProgressChanged(SeekBar s,int i,boolean user) { brushWidth=i+2;size.setText("Width: "+(i+2));setBrush(); }
            public void onStartTrackingTouch(SeekBar s) {}
            public void onStopTrackingTouch(SeekBar s) {}
        });content.addView(scale);
        LinearLayout strip=row();
        int[] colors={0xff302342,0xffd84a70,0xffde883d,0xff007e72,0xff4c54b9,Color.WHITE};
        String[] names={"Charcoal","Pink","Amber","Teal","Indigo","White"};
        for(int j=0;j<colors.length;j++) {
            int rgb=colors[j];TextView v=button("",names[j],()->{ brushColor=rgb;erase=false;setBrush();note("Ink updated"); });
            v.setBackground(round(rgb,SUB,22));
            LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(0,dp(45),1);p.setMargins(dp(2),dp(6),dp(2),0);strip.addView(v,p);
        }
        content.addView(strip);
        new AlertDialog.Builder(this).setTitle("Brush").setView(content).setPositiveButton("Done",null).show();
    }
    private void layerMenu() {
        int[] rows=NativeDoc.nLayers(model.h);int active=info()[5];
        LinearLayout list=column();list.setPadding(dp(10),dp(8),dp(6),dp(8));
        ScrollView scroll=new ScrollView(this);scroll.addView(list);
        Dialog dialog=new AlertDialog.Builder(this).setTitle("Layers on the timeline").setView(scroll).setNegativeButton("Done",null).create();
        for(int at=0;at<rows.length;at+=4) {
            int id=rows[at],type=rows[at+1];boolean hidden=rows[at+2]!=0,locked=rows[at+3]!=0;
            LinearLayout r=row();
            String name=NativeDoc.nLayerName(model.h,id);
            TextView layer=button((type==4?"Folder / ":"")+name,"Select layer "+name,()->{
                beforeEdit();NativeDoc.nLayer(model.h,id,0);refresh(true);dialog.dismiss();if(showAssets&&landscape) applyAssets();
            });layer.setGravity(Gravity.CENTER_VERTICAL|Gravity.LEFT);state(layer,id==active,true);weight(r,layer);
            add(r,button(hidden?"Show":"Hide",hidden?"Show layer":"Hide layer",()->{
                beforeEdit();NativeDoc.nLayer(model.h,id,1);changed();dialog.dismiss();
            }),-2,44,3);
            add(r,button(locked?"Unlock":"Lock",locked?"Unlock layer":"Lock layer",()->{
                beforeEdit();NativeDoc.nLayer(model.h,id,3);changed();dialog.dismiss();
            }),-2,44,3);add(list,r,-1,49,1);
        }
        add(list,button("+ Drawing layer","Add drawing layer",()->{
            beforeEdit();NativeDoc.nLayer(model.h,0,2);changed();dialog.dismiss();
        }),-1,45,0);
        dialog.show();
    }

    private void toggleAssets() { showAssets=!showAssets;applyAssets(); }
    private void applyAssets() {
        if(sheet!=null) { sheet.setOnDismissListener(null);sheet.dismiss();sheet=null; }
        assetsSide.removeAllViews();
        assetsSide.setVisibility(View.GONE);
        if(!showAssets) return;
        LinearLayout content=libraryContent();
        if(landscape) {
            assetsSide.setVisibility(View.VISIBLE);weight(assetsSide,content);
        } else {
            sheet=new Dialog(this);
            sheet.setContentView(content);
            Window w=sheet.getWindow();
            if(w!=null) { w.setBackgroundDrawable(new ColorDrawable(PANEL));w.setGravity(Gravity.BOTTOM); }
            sheet.setOnDismissListener(d->{ showAssets=false;sheet=null; });
            sheet.show();
            if(w!=null) w.setLayout(-1,Math.min(dp(480),getResources().getDisplayMetrics().heightPixels/2));
        }
    }
    private LinearLayout libraryContent() {
        LinearLayout section=column();section.setBackgroundColor(PANEL);section.setPadding(dp(9),dp(7),dp(5),dp(7));
        LinearLayout title=row();
        TextView s=label("ASSET LIBRARY",11,ACCENT);s.setTypeface(null,Typeface.BOLD);weight(title,s);
        add(title,button("×","Close asset library",this::toggleAssets),46,44,1);
        add(section,title,-1,45,1);
        ScrollView scroll=new ScrollView(this);LinearLayout content=column();scroll.addView(content);weight(section,scroll);
        add(content,button("+ Import image","Import PNG or JPEG asset",()->choose(IMPORT_IMAGE)), -1,44,5);
        int[] sw=NativeDoc.nPickers(model.h);int[] ids=NativeDoc.nAssets(model.h);
        if(sw.length>0) {
            add(content,label("FRAME PICKER  /  ACTIVE LAYER",10,MINT),-1,24,0);
            for(int j=0;j<sw.length;j+=4) {
                final int item=sw[j],sym=sw[j+1],current=sw[j+2],len=sw[j+3];
                String name=NativeDoc.nAssetName(model.h,sym);
                add(content,button(name+"  /  "+current,"Choose drawing in "+name,()->variants(item,sym,current,len)), -1,44,4);
            }
        }
        if(ids.length==0) {
            TextView empty=label("No assets yet. Import an image, or open the Mika demo from File.",13,SUB);
            empty.setPadding(dp(5),dp(6),dp(5),0);content.addView(empty);
        } else {
            add(content,label("TAP AN ASSET TO PLACE IT",10,SUB),-1,25,0);
            for(int id:ids) {
                String name=NativeDoc.nAssetName(model.h,id);
                add(content,button((id<0?"Image / ":"Graphic / ")+name,"Place "+name,()->{
                    beforeEdit();int[] d=info();
                    if(NativeDoc.nPlace(model.h,id,d[0]*.5f,d[1]*.5f)) { changed();note("Placed on the active layer");applyAssets(); }
                    else rejected();
                }),-1,44,4);
            }
        }
        return section;
    }
    private void variants(int item,int sym,int current,int count) {
        beforeEdit();
        BaseAdapter adapter=new BaseAdapter() {
            public int getCount(){ return count; }
            public Object getItem(int position){ return position+1; }
            public long getItemId(int position){ return position+1; }
            public View getView(int pos,View recycled,ViewGroup parent) {
                TextView v=recycled instanceof TextView?(TextView)recycled:label("",15,TEXT);
                int f=pos+1;String title=NativeDoc.nVariant(model.h,sym,f);
                v.setText((f==current?"Current  /  ":"")+f+(title.isEmpty()?"":"   "+title));
                v.setTextColor(f==current?ACCENT:TEXT);v.setMinHeight(dp(49));v.setGravity(Gravity.CENTER_VERTICAL);
                v.setPadding(dp(20),dp(5),dp(12),dp(5));
                return v;
            }
        };
        new AlertDialog.Builder(this).setTitle(NativeDoc.nAssetName(model.h,sym)).setAdapter(adapter,(d,i)->{
            if(NativeDoc.nPick(model.h,item,i+1)) { changed();applyAssets(); }
        }).setNegativeButton("Cancel",null).show();
    }
    private void fileMenu() {
        beforeEdit();
        ArrayList<String> items=new ArrayList<>(Arrays.asList("New project","Open .vxa","Save a copy as .vxa","Open Mika rig demo",
            canvas.showOnion?"Turn off onion skin":"Onion skin: previous frame","About this prototype",
            smartShape?"Smart Shape: On":"Smart Shape: Off"));
        if(compactHeader) {
            if(undo.isEnabled()) items.add("Undo");
            if(redo.isEnabled()) items.add("Redo");
        }
        new AlertDialog.Builder(this).setTitle("Vertexa Mobile").setItems(items.toArray(new String[0]),(d,i)->{
            String action=items.get(i);
            if(action.equals("Undo")||action.equals("Redo")) {
                if(NativeDoc.nUndo(model.h,action.equals("Redo"))) changed();return;
            }
            if(i==0||i==3) {
                new AlertDialog.Builder(this).setTitle(i==0?"Start a blank project?":"Replace the current project with Mika?")
                    .setMessage("Save a copy from File first if you want to keep this project.")
                    .setNegativeButton("Cancel",null).setPositiveButton("Open",(x,y)->{
                        NativeDoc.nReset(model.h,i==3);canvas.clearCache();canvas.resetCamera();changed();applyAssets();
                    }).show();
            } else if(i==1) choose(OPEN_PROJECT);
            else if(i==2) choose(SAVE_PROJECT);
            else if(i==4) { canvas.showOnion=!canvas.showOnion;refresh(false); }
            else if(i==6) {
                smartShape=!smartShape;
                getPreferences(MODE_PRIVATE).edit().putBoolean("smartShape",smartShape).apply();
                canvas.smartShape(smartShape);
                note(smartShape?"Smart Shape on. Draw and hold still to snap.":"Smart Shape off.");
            } else new AlertDialog.Builder(this).setTitle("Mobile prototype")
                .setMessage("Uses Vertexa's document, pen, timeline and rig code. Graphic switches and rig poses preview here. Editing bones and Warp, full desktop effects and audio playback are not in this Android build. Keep a copy of desktop projects.")
                .setPositiveButton("OK",null).show();
        }).show();
    }
    private void choose(int request) {
        beforeEdit();
        Intent intent=new Intent(request==SAVE_PROJECT?Intent.ACTION_CREATE_DOCUMENT:Intent.ACTION_OPEN_DOCUMENT);
        intent.addCategory(Intent.CATEGORY_OPENABLE);
        intent.setType(request==IMPORT_IMAGE?"image/*":request==OPEN_PROJECT?"*/*":"application/octet-stream");
        if(request==SAVE_PROJECT) intent.putExtra(Intent.EXTRA_TITLE,"Vertexa-Mobile.vxa");
        if(request==IMPORT_IMAGE) intent.putExtra(Intent.EXTRA_MIME_TYPES,new String[]{"image/png","image/jpeg"});
        try { startActivityForResult(intent,request); } catch(RuntimeException e) { note("No file picker is available."); }
    }
    private static void transfer(InputStream in,OutputStream out,long limit) throws java.io.IOException {
        if(in==null||out==null) throw new java.io.IOException("No stream");
        byte[] buffer=new byte[32768];long bytes=0;
        for(int n;(n=in.read(buffer))!=-1;) {
            bytes+=n;if(bytes>limit) throw new java.io.IOException("File is too large for this prototype");
            out.write(buffer,0,n);
        }
    }
    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if(result!=RESULT_OK||data==null||data.getData()==null) return;
        Uri uri=data.getData();File tmp=new File(getCacheDir(),"transfer.vxa");
        try {
            if(request==OPEN_PROJECT) {
                try(InputStream in=getContentResolver().openInputStream(uri);OutputStream out=new FileOutputStream(tmp)) {
                    transfer(in,out,64L*1024*1024);
                }
                String error=NativeDoc.nLoad(model.h,tmp.toString());
                if(error!=null) { note(error);return; }
                canvas.clearCache();canvas.resetCamera();changed();applyAssets();
            } else if(request==SAVE_PROJECT) {
                if(!NativeDoc.nSave(model.h,tmp.toString())) { note("Could not encode the project.");return; }
                try(InputStream in=new java.io.FileInputStream(tmp);OutputStream out=getContentResolver().openOutputStream(uri,"wt")) {
                    transfer(in,out,64L*1024*1024);
                }
                note("Project saved.");
            } else if(request==IMPORT_IMAGE) {
                ByteArrayOutputStream bytes=new ByteArrayOutputStream();
                try(InputStream in=getContentResolver().openInputStream(uri)) { transfer(in,bytes,16000000); }
                if(NativeDoc.nImportImage(model.h,bytes.toByteArray())>0) { changed();applyAssets();note("Image added to the library."); }
                else note("Could not read the PNG or JPEG.");
            }
        } catch(java.io.IOException|SecurityException e) { note(e.getMessage()==null?"Could not access the file.":e.getMessage()); }
        finally { if(tmp.exists()) tmp.delete(); }
    }
}
