#include "core/HistoryStore.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <QElapsedTimer>
#include <QDebug>
#include <algorithm>
int main(int argc,char** argv) {
    QCoreApplication app(argc,argv); QTemporaryDir dir; HistoryStore store(dir.filePath("bench.sqlite"));
    const int records=app.arguments().size()>1 ? app.arguments()[1].toInt() : 10000;
    if(records<1 || records>1000000) return 2;
    QElapsedTimer timer; timer.start();
    for(int i=0;i<records;i++) {
        Clip c; c.text=QString("记录 %1 中文剪贴板 benchmark %2 ").arg(i).arg(i%200)+QString(200,'x');
        c.title=c.text.left(80); c.source="Benchmark"; c.kind="text"; c.created=i+1; c.parts={{{"text/plain",c.text.toUtf8()}}};
        if(store.save(c).isEmpty()) { qCritical()<<store.error(); return 1; }
    }
    qInfo()<<records<<"durable inserts (ms):"<<timer.elapsed();
    for(const QString query:{QString(""),QString("剪贴"),QString("benchmark 199"),QString("no-such-result")}) {
        QList<double> times;
        for(int i=0;i<30;i++) { timer.restart(); auto rows=store.search(query); times.append(timer.nsecsElapsed()/1e6); if(!store.error().isEmpty()) return 1; }
        std::sort(times.begin(),times.end()); qInfo()<<"query"<<query<<"p50 ms"<<times[15]<<"p95 ms"<<times[28];
    }
    return 0;
}
