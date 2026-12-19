#include "imagedata.h"


void ImageData::setCompressionFactor(float factor)
{
    compressionFactor = factor;
}

void ImageData::setOriginalWidth(int width)
{
    originalWidth = width;
}

void ImageData::setOriginalHeight(int height)
{
    originalHeight = height;
}

void ImageData::setOriginalName(const QString &name)
{
    originalName = name;
}
