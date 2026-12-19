// Rasterize a square brand SVG to Android mipmap ic_launcher.png sizes.
// Prefer: scripts/render-brand-icons.sh <svg> <brand-res-dir>

#include <QDir>
#include <QGuiApplication>
#include <QImage>
#include <QPainter>
#include <QSvgRenderer>

#include <cstdio>

struct Size {
    const char *density;
    int px;
};

static const Size launcherSizes[] = {
    {"mdpi", 48},
    {"hdpi", 72},
    {"xhdpi", 96},
    {"xxhdpi", 144},
    {"xxxhdpi", 192},
};

int main(int argc, char *argv[])
{
    QGuiApplication app(argc, argv);
    if (argc != 3) {
        std::fprintf(stderr, "usage: %s <icon.svg> <brand/res>\n", argv[0]);
        return 2;
    }
    const QString svgPath = QString::fromLocal8Bit(argv[1]);
    const QString resRoot = QString::fromLocal8Bit(argv[2]);
    QSvgRenderer renderer(svgPath);
    if (!renderer.isValid()) {
        std::fprintf(stderr, "invalid SVG: %s\n", argv[1]);
        return 1;
    }
    for (const Size &size : launcherSizes) {
        QImage image(size.px, size.px, QImage::Format_ARGB32_Premultiplied);
        image.fill(Qt::transparent);
        QPainter painter(&image);
        painter.setRenderHint(QPainter::Antialiasing, true);
        renderer.render(&painter);
        painter.end();
        const QString outDir = resRoot + QStringLiteral("/mipmap-") + QLatin1String(size.density);
        if (!QDir().mkpath(outDir)) {
            std::fprintf(stderr, "failed to create %s\n", qPrintable(outDir));
            return 1;
        }
        const QString outPath = outDir + QStringLiteral("/ic_launcher.png");
        if (!image.save(outPath, "PNG")) {
            std::fprintf(stderr, "failed to write %s\n", qPrintable(outPath));
            return 1;
        }
        std::printf("wrote %s (%dx%d)\n", qPrintable(outPath), size.px, size.px);
    }
    return 0;
}
