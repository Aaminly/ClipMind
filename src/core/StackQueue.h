#pragma once
#include <QStringList>
#include <algorithm>
class StackQueue {
public:
    void add(const QString& id) { if (!id.isEmpty() && !ids.contains(id)) ids.append(id); }
    QString next() const { return ids.value(0); }
    void consume(const QString& id) { if (next() == id && !ids.isEmpty()) ids.removeFirst(); }
    void remove(const QString& id) { ids.removeAll(id); }
    void reverse() { std::reverse(ids.begin(), ids.end()); }
    void clear() { ids.clear(); }
    QStringList items() const {return ids;}
    int size() const { return ids.size(); }
private:
    QStringList ids;
};
