#include "core/McpServer.h"
#include <QCoreApplication>
#include <QStandardPaths>
#include <QFileInfo>
#ifdef Q_OS_UNIX
#include <sys/stat.h>
#endif
int main(int argc,char** argv) {
#ifdef Q_OS_UNIX
    umask(0077);
#endif
    QCoreApplication app(argc,argv);
    app.setOrganizationName("AITools"); app.setApplicationName("AIClipboard");
    const auto directory=QStandardPaths::writableLocation(QStandardPaths::AppLocalDataLocation);
    if(!QFileInfo::exists(directory)) {qCritical("Open AIClipboard and enable MCP in settings first"); return 1;}
    return runMcp(directory);
}
