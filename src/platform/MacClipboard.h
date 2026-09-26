#pragma once
#import <AppKit/AppKit.h>
#include "core/Clip.h"
NSArray* sharingItems(const Clip& clip, QString& error);

NSArray<NSPasteboardItem*>* pasteboardItems(const Clip& clip, QString& error);
QString fileDisplayUrl(const QByteArray& fileUrl);
