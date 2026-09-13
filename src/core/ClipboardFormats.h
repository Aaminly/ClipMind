#pragma once
#include "Clip.h"
#include <QMimeData>
#include <memory>
std::unique_ptr<QMimeData> portableMime(const Clip& clip);
Clip fromMime(const QMimeData& mime);

#include <QImage>
QImage clipboardPreview(const Clip& clip,const QSize& requested,QSize* originalSize=nullptr);
