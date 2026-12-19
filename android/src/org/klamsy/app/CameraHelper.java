package org.klamsy.app;

import android.content.Context;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.util.Size;
import org.json.JSONArray;
import org.json.JSONObject;
import android.graphics.ImageFormat;
import android.content.Context;
import android.hardware.camera2.CameraCharacteristics;
import android.hardware.camera2.CameraManager;
import android.hardware.camera2.params.StreamConfigurationMap;
import android.hardware.camera2.CameraAccessException;
import android.util.Size;
import org.json.JSONArray;
import org.json.JSONObject;


public class CameraHelper {
    public static String getCameraResolutionsAndTypes(Context context) {

        JSONArray camerasJsonArray = new JSONArray();

        try {
            CameraManager cameraManager = (CameraManager) context.getSystemService(Context.CAMERA_SERVICE);
            for (String cameraId : cameraManager.getCameraIdList()) {
                CameraCharacteristics characteristics = cameraManager.getCameraCharacteristics(cameraId);

                JSONObject cameraJson = new JSONObject();
                cameraJson.put("id", cameraId);

                Integer facing = characteristics.get(CameraCharacteristics.LENS_FACING);
                cameraJson.put("type", facing == CameraCharacteristics.LENS_FACING_FRONT ? "front" : "rear");

                StreamConfigurationMap map = characteristics.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
                if (map != null) {
                    Size[] sizes = map.getOutputSizes(android.graphics.ImageFormat.JPEG);
                    JSONArray resolutionsJsonArray = new JSONArray();
                    for (Size size : sizes) {
                        resolutionsJsonArray.put(size.getWidth() + "x" + size.getHeight());
                    }
                    cameraJson.put("resolutions", resolutionsJsonArray);
                }

                camerasJsonArray.put(cameraJson);
            }
        } catch (CameraAccessException e) {
            e.printStackTrace();
            return "{\"error\": \"Failed to access camera information.\"}";
        } catch (Exception e) {
            e.printStackTrace();
            return "{\"error\": \"Failed to fetch resolutions.\"}";
        }

        return camerasJsonArray.toString();
    }
}

/*
public class CameraHelper {
    public static String getRearCameraResolutions(Context context) {
        JSONObject cameraJson = new JSONObject();
        try {
            CameraManager manager = (CameraManager) context.getSystemService(Context.CAMERA_SERVICE);
            for (String cameraId : manager.getCameraIdList()) {
                CameraCharacteristics characteristics = manager.getCameraCharacteristics(cameraId);
                Integer lensFacing = characteristics.get(CameraCharacteristics.LENS_FACING);
                if (lensFacing != null && lensFacing == CameraCharacteristics.LENS_FACING_BACK) {
                    // This is the rear camera
                    StreamConfigurationMap map = characteristics.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
                    if (map != null) {
                        Size[] sizes = map.getOutputSizes(android.graphics.ImageFormat.JPEG);
                        JSONArray sizesJson = new JSONArray();
                        for (Size size : sizes) {
                            sizesJson.put(size.getWidth() + "x" + size.getHeight());
                        }
                        cameraJson.put("RearCamera", sizesJson);
                        break; // Stop after finding the rear camera
                    }
                }
            }
        } catch (Exception e) {
            e.printStackTrace();
            return "{\"error\": \"Failed to fetch resolutions.\"}";
        }
        return cameraJson.toString();
    }
}
*/

/*
public class CameraHelper {
    public static String getSupportedResolutions(Context context) {
        JSONObject camerasJson = new JSONObject();
        try {
            CameraManager manager = (CameraManager) context.getSystemService(Context.CAMERA_SERVICE);
            System.out.println("Java: got CameraManager");
            for (String cameraId : manager.getCameraIdList()) {
                System.out.println("cameraId: "+cameraId);
                CameraCharacteristics characteristics = manager.getCameraCharacteristics(cameraId);
                StreamConfigurationMap map = characteristics.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP);
                if (map != null) {
                    Size[] sizes = map.getOutputSizes(android.graphics.ImageFormat.JPEG);
                    System.out.println("sizes: "+sizes);
                    JSONArray sizesJson = new JSONArray();
                    for (Size size : sizes) {
                        System.out.println("add size "+size.getWidth() + "x" + size.getHeight());
                        sizesJson.put(size.getWidth() + "x" + size.getHeight());
                    }
                    camerasJson.put(cameraId, sizesJson);
                } else {
                    System.out.println("sizes = 0: ");
                }
            }
        } catch (Exception e) {
            e.printStackTrace();
            return "{\"error\": \"Failed to fetch resolutions.\"}";
        }
        return camerasJson.toString();
    }
}*/
/*

public class CameraHelper {

    public static String getSupportedResolutions(Context context) {
        try {
            CameraManager manager = (CameraManager) context.getSystemService(Context.CAMERA_SERVICE);
            String[] cameraIds = manager.getCameraIdList();
            ArrayList<String> resolutions = new ArrayList<>();

            for (String cameraId : cameraIds) {
                CameraCharacteristics characteristics = manager.getCameraCharacteristics(cameraId);
                Size[] outputSizes = characteristics.get(CameraCharacteristics.SCALER_STREAM_CONFIGURATION_MAP)
                        .getOutputSizes(ImageFormat.JPEG);

                for (Size size : outputSizes) {
                    resolutions.add(size.getWidth() + "x" + size.getHeight());
                }
            }

            return resolutions.toString();
        } catch (CameraAccessException e) {
            e.printStackTrace();
            return "Error accessing camera";
        }
    }
}
*/
