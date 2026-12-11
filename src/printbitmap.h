#pragma once

#include <QImage>

inline QImage labelPrintBitmap(const QImage &image, const QSize &deviceSize) {
    // Preserve the entire label at printer resolution with no gray pixels to dither.
    const auto scaled = image.scaled(deviceSize, Qt::IgnoreAspectRatio, Qt::FastTransformation);
    const auto monochrome = scaled.convertToFormat(QImage::Format_Mono, Qt::ThresholdDither | Qt::AvoidDither);
    // An opaque image keeps the white margins when the Windows engine converts it to a bitmap.
    return monochrome.convertToFormat(QImage::Format_RGB32);
}
