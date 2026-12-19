package org.klamsy.app;

import android.content.ContentValues;
import android.content.Context;
import android.database.Cursor;
import android.net.Uri;
import android.os.Build;
import android.os.Environment;
import android.provider.MediaStore;

import java.io.File;
import java.io.OutputStream;

public class ImageSaver {

    public static String saveImageToGallery(Context context, byte[] imageData, String title, boolean resized, int imageWidth, int imageHeight, String galleryFolder) {
        try {
            System.out.println("Starting to save image to gallery with title: " + title);
            ContentValues values = new ContentValues();
            values.put(MediaStore.Images.Media.DISPLAY_NAME, title);
            values.put(MediaStore.Images.Media.MIME_TYPE, "image/jpeg");
            System.out.println("Content values set for media: DISPLAY_NAME=" + title + ", MIME_TYPE=image/jpeg");

            Uri uri = null;
            String subDirectory = galleryFolder;
            if (resized && imageWidth > 0 && imageHeight > 0) {
                subDirectory += "/" + imageWidth + "x" + imageHeight;
            }

            if (Build.VERSION.SDK_INT >= Build.VERSION_CODES.Q) {
                System.out.println("Detected Android Q or later");
                values.put(MediaStore.Images.Media.RELATIVE_PATH, "Pictures/" + subDirectory);

                // Check for existing file in the MediaStore
                System.out.println("Checking for existing file...");
                String[] projection = {MediaStore.Images.Media._ID};
                String selection = MediaStore.Images.Media.DISPLAY_NAME + " = ?";
                String[] selectionArgs = new String[]{title};
                Uri queryUri = MediaStore.Images.Media.EXTERNAL_CONTENT_URI;

                System.out.println("Querying for existing file with the same title.");
                try (Cursor cursor = context.getContentResolver().query(queryUri, projection, selection, selectionArgs, null)) {
                    if (cursor != null && cursor.moveToFirst()) {
                        // File already exists
                        int idColumn = cursor.getColumnIndexOrThrow(MediaStore.Images.Media._ID);
                        long id = cursor.getLong(idColumn);
                        uri = Uri.withAppendedPath(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, Long.toString(id));
                        System.out.println("File exists. URI: " + uri.toString());
                    } else {
                        System.out.println("No existing file found with title: " + title); // TODO check if it is working, if title from params is sufficient for search here
                        uri = context.getContentResolver().insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
                    }
                }

                // If file doesn't exist, insert new entry
                if (uri == null) {
                    uri = context.getContentResolver().insert(MediaStore.Images.Media.EXTERNAL_CONTENT_URI, values);
                    System.out.println("Creating new media entry. URI: " + uri);
                    if (uri == null) {
                        System.out.println("Error: Unable to create media entry. URI: " + uri);
                        return "Error: Unable to create media entry";
                    }
                }
            } else {
                // For older versions, write directly to the external storage
                System.out.println("Detected Android version older than Q");
                File directory = new File(Environment.getExternalStoragePublicDirectory(Environment.DIRECTORY_PICTURES), subDirectory);
                if (!directory.exists() && !directory.mkdirs()) {
                    System.out.println("Failed to create directory");
                    return "Failed to create directory";
                }

                File imageFile = new File(directory, title);
                if (imageFile.exists()) {
                    System.out.println("File already exists: " + Uri.fromFile(imageFile).toString());
                    return Uri.fromFile(imageFile).toString();
                }
                uri = Uri.fromFile(imageFile);
            }

            if (uri != null) {
                try (OutputStream outputStream = context.getContentResolver().openOutputStream(uri)) {
                    outputStream.write(imageData);
                }
            } else {
                System.out.println("URI is null, unable to write image data.");
                return "Error: URI is null after attempting to save image";
            }

            return uri.toString();
        } catch (Exception e) {
            System.out.println("Error saving image: " + e.getMessage());
            e.printStackTrace();
            return "Error saving image: " + e.getMessage();
        }
    }
}
