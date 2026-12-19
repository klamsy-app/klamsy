package org.klamsy.app;

import android.content.Context;
import android.content.Intent;
import android.database.Cursor;
import android.net.Uri;
import android.provider.MediaStore;
import android.content.ContentValues;
import android.os.Environment;
import android.provider.Settings;

public class FileUtils {

    // Opens this app's details page in system settings so the user can grant permissions.
    public static void openApplicationSettings(Context context) {
        Intent intent = new Intent(Settings.ACTION_APPLICATION_DETAILS_SETTINGS);
        intent.addFlags(Intent.FLAG_ACTIVITY_NEW_TASK);
        intent.setData(Uri.fromParts("package", context.getPackageName(), null));
        context.startActivity(intent);
    }

    // Method to get the standard path for the Pictures directory for the app (app-specific external files/Pictures).
    public static String getPicturesDirectoryPath(Context context) {
        // Check for external storage availability
        if (Environment.MEDIA_MOUNTED.equals(Environment.getExternalStorageState())) {
            // Use the public Pictures directory
            return context.getExternalFilesDir(Environment.DIRECTORY_PICTURES).getAbsolutePath();
        } else {
            // Fallback to internal storage
            return context.getFilesDir().getAbsolutePath();
        }
    }

    // Method to get the standard path for the public Pictures directory
    public static String getPublicPicturesDirectoryPath() {
        // Use the public external storage directory for pictures
        return Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_PICTURES).getAbsolutePath(); // TODO deprecated
    }

// Method to clean up MediaStore entries
   /* public static void cleanUpMediaStore(Context context) {
     Uri contentUri = MediaStore.Images.Media.EXTERNAL_CONTENT_URI;
     String[] projection = {MediaStore.Images.Media._ID, MediaStore.Images.Media.DATA};
     String selection = MediaStore.Images.Media.DATA + " LIKE ?";
     String[] selectionArgs = {"%Klamsy/%"};

     try (Cursor cursor = context.getContentResolver().query(contentUri, projection, selection, selectionArgs, null)) {
         if (cursor != null) {
             while (cursor.moveToNext()) {
                 int idColumn = cursor.getColumnIndexOrThrow(MediaStore.Images.Media._ID);
                 int dataColumn = cursor.getColumnIndexOrThrow(MediaStore.Images.Media.DATA);
                 long id = cursor.getLong(idColumn);
                 String filePath = cursor.getString(dataColumn);

                 File file = new File(filePath);
                 if (!file.exists()) {
                     // File does not exist, delete the entry
                     Uri deleteUri = Uri.withAppendedPath(contentUri, Long.toString(id));
                     context.getContentResolver().delete(deleteUri, null, null);
                 }
             }
         }
         } catch (Exception e) {
             e.printStackTrace();
         }
        }*/

    public static class UriConverter {
            public static String getUriForFile(Context context, String filePath) {
                System.out.println("getUriForFile: Attempting to get URI for file path: " + filePath); // Log the file path being processed
                Uri contentUri = null;
                Cursor cursor = context.getContentResolver().query(
                    MediaStore.Images.Media.EXTERNAL_CONTENT_URI,
                    new String[] { MediaStore.Images.Media._ID },
                    MediaStore.Images.Media.DATA + "=? ",
                    new String[] { filePath }, null);
                if (cursor != null && cursor.moveToFirst()) {
                    int id = cursor.getInt(cursor.getColumnIndex(MediaStore.MediaColumns._ID));
                    contentUri = Uri.withAppendedPath(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, "" + id);
                    cursor.close();
                    System.out.println("getUriForFile: Found in MediaStore with ID: " + id); // Log success
                } else {
                    System.out.println("getUriForFile: Not found in MediaStore, attempting to add."); // Log not found in MediaStore
                }
                if (contentUri == null) {
                    // If the file isn't in the MediaStore, add it.
                    if (filePath.startsWith("/storage/emulated/0")) {
                        ContentValues values = new ContentValues();
                        values.put(MediaStore.Images.Media.DATA, filePath);
                        contentUri = context.getContentResolver().insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
                        if (contentUri != null) {
                            System.out.println("getUriForFile: File added to MediaStore, URI: " + contentUri.toString()); // Log URI of newly added file
                        } else {
                            System.out.println("getUriForFile: Failed to add file to MediaStore."); // Log failure
                        }
                    }
                } else {
                    System.out.println("getUriForFile: URI found: " + contentUri.toString()); // Log found URI
                }
                return contentUri != null ? contentUri.toString() : null;
            }
        }
    }

