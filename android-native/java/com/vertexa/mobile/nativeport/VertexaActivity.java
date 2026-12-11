package com.vertexa.mobile.nativeport;

import android.app.NativeActivity;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Bundle;
import android.provider.OpenableColumns;
import android.view.View;
import android.view.WindowManager;
import java.io.File;
import java.io.FileInputStream;
import java.io.FileOutputStream;
import java.io.InputStream;
import java.io.OutputStream;
import java.nio.charset.StandardCharsets;
import java.util.concurrent.ExecutorService;
import java.util.concurrent.Executors;

/** Storage Access Framework adapter. The editor and all drawing stay native. */
public final class VertexaActivity extends NativeActivity {
    static { System.loadLibrary("vertexa"); }
    private static final int OPEN=9301, EXPORT=9302;
    private static final long MAX_BYTES=512L*1024*1024;
    private static final ExecutorService IO=Executors.newSingleThreadExecutor();
    private int pending;
    private String exportPath;
    private static native void documentResult(int request,byte[] path,String message);
    private static void result(int request,String path,String message) {
        documentResult(request,path.getBytes(StandardCharsets.UTF_8),message);
    }

    // Called by the engine thread via JNI. All Activity operations stay on the UI looper.
    public void requestDocument(int request,byte[] pathBytes,byte[] nameBytes) {
        final String path=new String(pathBytes,StandardCharsets.UTF_8);
        final String displayName=new String(nameBytes,StandardCharsets.UTF_8);
        runOnUiThread(() -> {
            if(pending!=0||isFinishing()) {
                removeExport(request,path);
                result(request,"","A document dialog is already open");return;
            }
            Intent i=new Intent(request==OPEN?Intent.ACTION_OPEN_DOCUMENT:Intent.ACTION_CREATE_DOCUMENT);
            i.addCategory(Intent.CATEGORY_OPENABLE);
            i.setType(request==OPEN?"*/*":"application/octet-stream");
            if(request==EXPORT)i.putExtra(Intent.EXTRA_TITLE,displayName);
            pending=request;exportPath=path;
            try {startActivityForResult(i,request);}
            catch(RuntimeException fail) {
                pending=0;exportPath=null;removeExport(request,path);
                result(request,"","Could not open the Android document picker");
            }
        });
    }
    private static void removeExport(int request,String path) {
        if(request==EXPORT&&path!=null&&!path.isEmpty())new File(path).delete();
    }
    @Override protected void onCreate(Bundle state) {
        super.onCreate(state);
        // NativeActivity's surface can extend behind the system bars. Keep the
        // editor toolbar unobstructed; a system-edge swipe reveals the bars.
        getWindow().addFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN);
        hideEditorBars();
        if(state!=null){pending=state.getInt("vx:pending");exportPath=state.getString("vx:export");}
    }
    private void hideEditorBars() {
        getWindow().getDecorView().setSystemUiVisibility(View.SYSTEM_UI_FLAG_FULLSCREEN
                | View.SYSTEM_UI_FLAG_HIDE_NAVIGATION | View.SYSTEM_UI_FLAG_IMMERSIVE_STICKY);
    }
    @Override public void onWindowFocusChanged(boolean focused) {
        super.onWindowFocusChanged(focused);
        if(focused)hideEditorBars();
    }
    @Override protected void onSaveInstanceState(Bundle state) {
        super.onSaveInstanceState(state);
        state.putInt("vx:pending",pending);state.putString("vx:export",exportPath);
    }
    @Override protected void onActivityResult(int request,int result,Intent data) {
        super.onActivityResult(request,result,data);
        if(request!=OPEN&&request!=EXPORT)return;
        final String path=exportPath;pending=0;exportPath=null;
        if(result!=RESULT_OK||data==null||data.getData()==null){
            removeExport(request,path);result(request,"","");return;
        }
        final Uri uri=data.getData();
        IO.execute(() -> {
            File staged=null;
            try {
                if(request==OPEN) {
                    String name=displayName(uri);
                    if(!name.toLowerCase(java.util.Locale.ROOT).endsWith(".vxa")) {
                        result(request,"","Choose a .vxa project");return;
                    }
                    // A distinct folder keeps existing working copies unmodified
                    // without putting an internal ID in the editor's visible title.
                    File dir=new File(getFilesDir(),"projects/opened/"+java.util.UUID.randomUUID());
                    if(!dir.mkdirs())throw new java.io.IOException();
                    staged=new File(dir,name);
                    try(InputStream in=getContentResolver().openInputStream(uri);
                        OutputStream out=new FileOutputStream(staged)) {
                        transfer(in,out);
                    }
                    result(request,staged.getAbsolutePath(),"");
                    staged=null;
                } else {
                    if(path==null||path.isEmpty())throw new java.io.IOException();
                    try(InputStream in=new FileInputStream(path);
                        OutputStream out=getContentResolver().openOutputStream(uri,"wt")) {
                        transfer(in,out);
                    }
                    result(request,"","VXA copy exported");
                }
            } catch(java.io.IOException|RuntimeException fail) {
                result(request,"",request==OPEN?"Could not read the selected .vxa project":
                    "Could not write the VXA copy; the local project is unchanged");
            } finally {
                if(staged!=null){staged.delete();staged.getParentFile().delete();}
                removeExport(request,path);
            }
        });
    }
    private String displayName(Uri uri) {
        String name=null;
        try(Cursor c=getContentResolver().query(uri,new String[]{OpenableColumns.DISPLAY_NAME},null,null,null)) {
            if(c!=null&&c.moveToFirst())name=c.getString(0);
        } catch(RuntimeException ignored) {}
        if(name==null||name.isEmpty())name="Imported.vxa";
        name=name.replaceAll("[/\\\\:\\p{Cntrl}]","-");
        if(name.codePointCount(0,name.length())>56&&name.toLowerCase(java.util.Locale.ROOT).endsWith(".vxa"))
            name=name.substring(0,name.offsetByCodePoints(0,52))+".vxa";
        return name;
    }
    private static void transfer(InputStream in,OutputStream out) throws java.io.IOException {
        if(in==null||out==null)throw new java.io.IOException();
        byte[] buf=new byte[65536];long total=0;
        for(int n;(n=in.read(buf))!=-1;) {
            total+=n;if(total>MAX_BYTES)throw new java.io.IOException("Project exceeds preview file size limit");
            out.write(buf,0,n);
        }
        if(total==0)throw new java.io.IOException("Empty project");
        out.flush();
    }
}
