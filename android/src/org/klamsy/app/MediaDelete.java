package org.klamsy.app;

import android.content.ContentResolver;
import android.content.ContentUris;
import android.content.Context;
import android.content.IntentSender;
import android.app.PendingIntent;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.provider.DocumentsContract;
import android.provider.MediaStore;

import java.io.File;
import java.io.IOException;
import java.util.ArrayList;
import java.util.List;

// Takes photo files off the device on the user's request.
//
// Files inside this app's own folders are deleted directly. Any other photo goes through
// MediaStore: on Android 11 and later it goes to the trash, and begin() returns the IntentSender
// of the system's own confirmation (MediaStore.createTrashRequest), which the caller starts; on
// older Android the MediaStore row is deleted directly, and a file the system does not let this
// app delete stays. A photo that is not a MediaStore image (another app's provider, the photo
// picker) is not touched. notDeleted() names the files of the last begin() call that are still
// there.
public class MediaDelete {

    private static final String mediaDocumentsAuthority = "com.android.providers.media.documents";
    private static final String imageDocumentPrefix = "image:";
    private static final String pickerPathSegment = "picker";

    private static final List<Uri> pendingUris = new ArrayList<>();
    // The path each pending URI was asked for by, at the same index
    private static final List<String> pendingPaths = new ArrayList<>();
    private static final List<String> failedPaths = new ArrayList<>();

    // Starts deleting the given photos (file paths, file:// or content:// URIs). Returns the
    // system confirmation to start, or null when nothing waits on the user.
    public static synchronized IntentSender begin(Context context, String[] paths) {
        pendingUris.clear();
        pendingPaths.clear();
        failedPaths.clear();
        ContentResolver resolver = context.getContentResolver();
        List<Uri> mediaUris = new ArrayList<>();
        List<String> mediaPaths = new ArrayList<>();
        for (String path : paths) {
            if (path == null || path.isEmpty()) {
                failedPaths.add("");
                continue;
            }
            File ownFile = ownFileFor(context, path);
            if (ownFile != null) {
                if (!ownFile.delete() && ownFile.exists())
                    failedPaths.add(path);
                continue;
            }
            Uri mediaUri = mediaUriFor(context, path);
            if (mediaUri == null) {
                failedPaths.add(path);
                continue;
            }
            mediaUris.add(mediaUri);
            mediaPaths.add(path);
        }
        if (mediaUris.isEmpty())
            return null;

        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.R) {
            try {
                PendingIntent request = MediaStore.createTrashRequest(resolver, mediaUris, true);
                pendingUris.addAll(mediaUris);
                pendingPaths.addAll(mediaPaths);
                return request.getIntentSender();
            } catch (Exception e) {
                System.out.println("MediaDelete: trash request failed: " + e);
                failedPaths.addAll(mediaPaths);
                return null;
            }
        }

        for (int i = 0; i < mediaUris.size(); i++) {
            Uri uri = mediaUris.get(i);
            try {
                if (resolver.delete(uri, null, null) < 1)
                    failedPaths.add(mediaPaths.get(i));
            } catch (Exception e) {
                // Android 10 throws RecoverableSecurityException for another app's photo.
                System.out.println("MediaDelete: could not delete " + uri + ": " + e);
                failedPaths.add(mediaPaths.get(i));
            }
        }
        return null;
    }

    // Whether the photos would go to the device's trash rather than be deleted for good
    public static boolean goesToTrash(Context context, String[] paths) {
        if (Build.VERSION.SDK_INT < Build.VERSION_CODES.R)
            return false;
        for (String path : paths) {
            // Only a gallery photo can be trashed: nothing is promised about any other
            if (path == null || ownFileFor(context, path) != null || mediaUriFor(context, path) == null)
                return false;
        }
        return true;
    }

    // The files from the last begin() call that are still there, neither gone nor in the trash.
    // Call it after the system confirmation closes, or right after begin() returned null.
    public static synchronized String[] notDeleted(Context context) {
        List<String> still = new ArrayList<>(failedPaths);
        ContentResolver resolver = context.getContentResolver();
        for (int i = 0; i < pendingUris.size(); i++) {
            if (stillThere(resolver, pendingUris.get(i)))
                still.add(pendingPaths.get(i));
        }
        pendingUris.clear();
        pendingPaths.clear();
        failedPaths.clear();
        return still.toArray(new String[0]);
    }

    // The file when the path is inside this app's own storage, else null.
    private static File ownFileFor(Context context, String path) {
        File file = localFileFor(path);
        if (file == null)
            return null;
        String canonical;
        try {
            canonical = file.getCanonicalPath();
        } catch (IOException e) {
            return null;
        }
        List<File> ownDirs = new ArrayList<>();
        ownDirs.add(context.getFilesDir());
        ownDirs.add(context.getCacheDir());
        File externalFiles = context.getExternalFilesDir(null);
        if (externalFiles != null)
            ownDirs.add(externalFiles);
        File externalCache = context.getExternalCacheDir();
        if (externalCache != null)
            ownDirs.add(externalCache);
        for (File dir : ownDirs) {
            try {
                String root = dir.getCanonicalPath() + File.separator;
                if (canonical.startsWith(root))
                    return new File(canonical);
            } catch (IOException e) {
                // Skip a folder that cannot be resolved.
            }
        }
        return null;
    }

    private static File localFileFor(String path) {
        if (path.startsWith("/"))
            return new File(path);
        Uri uri = Uri.parse(path);
        if ("file".equals(uri.getScheme()) && uri.getPath() != null)
            return new File(uri.getPath());
        return null;
    }

    // The MediaStore image row for a path or URI, or null when there is none.
    private static Uri mediaUriFor(Context context, String path) {
        File localFile = localFileFor(path);
        if (localFile != null)
            return mediaUriForFile(context.getContentResolver(), localFile.getAbsolutePath());

        Uri uri = Uri.parse(path);
        if (!"content".equals(uri.getScheme()))
            return null;
        if (MediaStore.AUTHORITY.equals(uri.getAuthority())) {
            if (uri.getPathSegments().contains(pickerPathSegment))
                return null;
            return uri;
        }
        if (!DocumentsContract.isDocumentUri(context, uri))
            return null;
        if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
            try {
                Uri media = MediaStore.getMediaUri(context, uri);
                if (media != null)
                    return media;
            } catch (Exception e) {
                System.out.println("MediaDelete: no media row for " + uri + ": " + e);
            }
        }
        if (mediaDocumentsAuthority.equals(uri.getAuthority())) {
            String documentId = DocumentsContract.getDocumentId(uri);
            if (documentId != null && documentId.startsWith(imageDocumentPrefix)) {
                try {
                    long id = Long.parseLong(documentId.substring(imageDocumentPrefix.length()));
                    return ContentUris.withAppendedId(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, id);
                } catch (NumberFormatException e) {
                    return null;
                }
            }
        }
        return null;
    }

    private static Uri mediaUriForFile(ContentResolver resolver, String absolutePath) {
        String[] projection = {MediaStore.Images.Media._ID};
        String selection = MediaStore.Images.Media.DATA + " = ?";
        String[] selectionArgs = {absolutePath};
        try (Cursor cursor = resolver.query(MediaStore.Images.Media.EXTERNAL_CONTENT_URI,
                                            projection, selection, selectionArgs, null)) {
            if (cursor != null && cursor.moveToFirst()) {
                long id = cursor.getLong(cursor.getColumnIndexOrThrow(MediaStore.Images.Media._ID));
                return ContentUris.withAppendedId(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, id);
            }
        } catch (Exception e) {
            System.out.println("MediaDelete: MediaStore lookup failed for " + absolutePath + ": " + e);
        }
        return null;
    }

    // Only asked about URIs of a trash request, so IS_TRASHED exists where this runs
    private static boolean stillThere(ContentResolver resolver, Uri uri) {
        String[] projection = {MediaStore.MediaColumns.IS_TRASHED};
        try (Cursor cursor = resolver.query(uri, projection, null, null, null)) {
            return cursor != null && cursor.moveToFirst() && cursor.getInt(0) == 0;
        } catch (Exception e) {
            // On an error, report the file as still there
            return true;
        }
    }
}
