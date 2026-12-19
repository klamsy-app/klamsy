#pragma once

#include <QDebug>
#include <QString>

class ImageData
{
public:
    ImageData() = default;
    explicit ImageData(int width_, int height_) : width(width_), height(height_) {
        qDebug() << "ImageData::width" << width;
        qDebug() << "ImageData::height" << height;
    }
    void setPath(const QString& path) {imagePath = path;}
    void setNormalizedFileName(const QString& name) {normalizedFileName = name;}
    void setFullSize(int width_, int height_) {
        width = width_;
        height = height_;
    }
    QString path() const {return imagePath;}
    QString getNormalizedFileName() const {return normalizedFileName;}
    int getWidth() const {return width;}
    int getHeight() const {return height;}

    int getOriginalWidth() const {return originalWidth;}
    int getOriginalHeight() const {return originalWidth;}
    float getCompressionFactor() const {return compressionFactor;}
    QString getOriginalPath() const {return originalName;}

public slots:
    void setOriginalWidth(int width);
    void setOriginalHeight(int height);
    void setCompressionFactor(float factor);
    void setOriginalName(const QString& name);
private:
    int width {0};
    int height {0};
    QString imagePath; // openedImagesNames
    QString normalizedFileName; //openedImagesNormalizedNames
    bool isImageSizeChanged {false};
    float compressionFactor {-1}; // Default image quality for QImage::save
    int originalWidth {0};
    int originalHeight {0};
    QString originalName;

}; // TODO move here other info like path, hash etc

