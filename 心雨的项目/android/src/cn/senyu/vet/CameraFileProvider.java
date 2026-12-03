package cn.senyu.vet;

import android.content.ContentProvider;
import android.content.ContentValues;
import android.database.Cursor;
import android.database.MatrixCursor;
import android.net.Uri;
import android.os.ParcelFileDescriptor;
import android.provider.OpenableColumns;
import java.io.File;
import java.io.FileNotFoundException;

public final class CameraFileProvider extends ContentProvider {
    static final Uri URI = Uri.parse("content://cn.senyu.vet.camera/capture.jpg");

    @Override public boolean onCreate() { return true; }
    @Override public String getType(Uri uri) { return "image/jpeg"; }

    private File capture(Uri uri) {
        if (!URI.equals(uri)) throw new IllegalArgumentException("Unknown camera URI");
        return new File(getContext().getCacheDir(), "capture.jpg");
    }

    @Override public ParcelFileDescriptor openFile(Uri uri, String mode) throws FileNotFoundException {
        return ParcelFileDescriptor.open(capture(uri), ParcelFileDescriptor.parseMode(mode));
    }

    @Override public Cursor query(Uri uri, String[] columns, String selection, String[] args, String order) {
        File file = capture(uri);
        String[] names = columns == null ? new String[] {OpenableColumns.DISPLAY_NAME, OpenableColumns.SIZE} : columns;
        Object[] values = new Object[names.length];
        for (int i = 0; i < names.length; i++) {
            if (OpenableColumns.DISPLAY_NAME.equals(names[i])) values[i] = file.getName();
            if (OpenableColumns.SIZE.equals(names[i])) values[i] = file.length();
        }
        MatrixCursor cursor = new MatrixCursor(names);
        cursor.addRow(values);
        return cursor;
    }

    @Override public Uri insert(Uri uri, ContentValues values) { throw new UnsupportedOperationException(); }
    @Override public int delete(Uri uri, String selection, String[] args) { throw new UnsupportedOperationException(); }
    @Override public int update(Uri uri, ContentValues values, String selection, String[] args) { throw new UnsupportedOperationException(); }
}
