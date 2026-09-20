# macOS iCloud Drive Sync Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** 为 ClipMind 实现真实的 macOS iCloud Drive 双向内容同步及默认关闭的原生设置开关，文件和文件夹始终只留本机。

**Architecture:** 每台 Mac 保留独立 SQLite；业务变更与同步账本在同一事务提交。后台使用公开 Foundation 文件接口同步按设备分区的记录和附件，执行确定性合并及有证据的附件回收；AppKit 仅展示真实服务状态。

**Tech Stack:** C++20、现有 Qt 6 / Qt Test / SQLite、Objective-C++、AppKit、Foundation、Security；不增加依赖。

**Spec:** `docs/superpowers/specs/2026-09-19-icloud-drive-sync-design.md`。用户已批准设计与范围；本实施计划仍需审阅。

## Global Constraints

- macOS 最低版本保持 `15.0`，原生控件使用已有 AppKit 设置；不为 Windows 添加 iCloud 开关。
- 同步开关默认关闭；不开启开关就不读写云端业务数据。
- 数据库及 WAL 不移入 iCloud Drive；不复用归档导入的跳过同 ID 行为。
- 文件、文件夹、本机文件引用、文件承诺、应用私有数据及凭据不上传；不读取外部文件来完善剪贴板内容。
- 图片保持原始质量；复用原有 64 MiB 剪贴板载荷、Wiki 1 MiB 正文等校验，不静默截断内容。
- 自动过期只清理本机；用户删除传播；不擅自增加云端历史期限或容量淘汰。
- 保留冲突内容、删除墓碑、离线待传和失败信息；所有远端输入先校验再事务提交。
- 文件写入、本机上传完成、其他设备收到是不同阶段，不能伪报成功。
- 不覆盖其他工作的改动，不创建 PR、推送或丢弃成果。创建 worktree 仍须取得明确同意。
- 首选在本任务由同一执行者顺序实施，减少共享协议和存储接口的交接；执行方式由用户选择后保存，不每步重复确认。

## Review Focus

1. MIME 伪装：`kind=text` 却包含本机 URL 或文件承诺，仍不得上传（任务 1）。
2. 不同 SQLite 连接及 MCP 写入：不能因主界面没有发信号而漏同步，回滚不得留下幽灵变更（任务 2）。
3. Wiki 草稿与后台推理：远端变更不能覆盖未保存输入或提交过时向量结果（任务 3、6）。
4. 账号切换及开关关闭：延迟完成的回调不能往新账号写入或重新启动扫描（任务 4、6）。
5. 附件重新引用与清理交错：已退休路径不得复用；未知状态不得清理，乱序到达不得导入空内容（任务 5）。

---

## 文件职责及顺序

| 文件 | 职责 |
| --- | --- |
| 新增 `src/core/SyncRecord.h/.cpp` | 类型、MIME 资格、序列化校验、字段因果版本及纯合并函数 |
| 新增 `src/core/SyncJournal.h/.cpp` | 借用现有数据库连接，管理版本、待传、接收和附件发布/回收账本 |
| 修改 `src/core/HistoryStore.h/.cpp`、`WikiStore.h/.cpp` | 在真实事务内记录变更、导入远端内容及重建本地表示 |
| 新增 `src/platform/MacICloudFiles.h/.mm` | 公开系统接口、文件协调、占位下载、账户/目录通知、上传状态和逻辑大小 |
| 新增 `src/core/ICloudSync.h/.cpp` | 生命周期、后台批处理、账户绑定、错误重试及供原生 UI 使用的状态 |
| 修改 `src/core/AppSettings.cpp`、`HistoryModel.h/.cpp`、`LocalWiki.h/.cpp`、`src/main.cpp` | 开关持久化、增量刷新及启动/退出连接 |
| 修改 `src/platform/MacSettings.h/.mm` | 原生同步分组、状态、占用、重试及冲突查看 |
| 新增 `tests/sync_tests.cpp`、`tests/mac_icloud_tests.mm` | 确定性双库协议、故障和原生文件接口测试 |
| 修改已有测试、`CMakeLists.txt`、`README.md`、`docs/VALIDATION.md` | 回归、构建注册、能力和验收记录 |

不要创建网络提供者插件、服务定位器或另一个数据库封装框架。只有与既有事务同生共死的同步状态进入 `SyncJournal`；云端文件 I/O 不进入 Store。

## 实施记录（2026-09-19）

代码与本机验证已执行，使用独立 `SyncJournal` 连接和 SQLite 事务触发器统一覆盖 GUI/MCP 写入，未按示意接口向各 Store 散布重复同步方法。新增行为测试为 `sync_tests`、`mac_icloud_tests`，原生设置、Wiki 草稿及现有完整 CTest 回归已运行。真实 iCloud 验证为同一 Mac 上的隔离双库，未完成两台实体 Mac 等外部验收；因此以下原始任务清单不批量勾成全通过。结果见 `docs/VALIDATION.md`。

## 任务 1：内容范围、协议与纯合并

**Files:** 新建 `SyncRecord.h/.cpp`、`tests/sync_tests.cpp`，修改 `CMakeLists.txt`。

**Interfaces:**

```cpp
namespace ClipSync {
using Clock = QMap<QString, quint64>;
struct Stamp { quint64 sequence = 0; QString device; Clock seen; };
struct Field { QJsonValue value; Stamp stamp; };
struct Record {
    QString type, id; // clip, board, wiki
    QMap<QString, Field> fields;
};
struct MergeResult { Record record; QVector<Record> conflicts; QString error; };
bool eligible(const Clip& clip);
QJsonObject encode(const Record& record);
std::optional<Record> decode(const QJsonObject& object, QString* error);
MergeResult merge(const Record& local, const Record& incoming);
}
```

- [ ] **先写测试。** 将以下放入 `SyncTests` 的 Qt Test slots，先声明接口但不写实现。记录不具备资格时必须连元数据一并排除。

```cpp
void eligibilityUsesPayload() {
    Clip c; c.kind="text"; c.parts={{{"text/plain","hello"}}};
    QVERIFY(ClipSync::eligible(c));
    c.parts[0]["public.file-url"]="file:///tmp/private.png";
    QVERIFY(!ClipSync::eligible(c));
    c.parts={{{"text/uri-list","https://example.com"}}};
    c.kind="link"; QVERIFY(ClipSync::eligible(c));
    c.parts[0]["text/uri-list"]="https://example.com\nfile:///tmp/a";
    QVERIFY(!ClipSync::eligible(c));
    c.parts={{{"com.apple.pasteboard.promised-file-url","promise"}}};
    QVERIFY(!ClipSync::eligible(c));
}
void differentFieldsConverge() {
    using namespace ClipSync;
    Record base{"clip","item",{{"title",{"old",{1,"a",{}}}},
                               {"text",{"old",{1,"a",{}}}}}};
    auto a=base,b=base;
    a.fields["title"]={"renamed",{2,"a",{{"a",1}}}};
    b.fields["text"]={"edited",{2,"b",{{"a",1}}}};
    const auto ab=merge(a,b),ba=merge(b,a);
    QVERIFY(ab.error.isEmpty());
    QCOMPARE(encode(ab.record),encode(ba.record));
    QCOMPARE(ab.record.fields["title"].value.toString(),QString("renamed"));
    QCOMPARE(ab.record.fields["text"].value.toString(),QString("edited"));
    QCOMPARE(encode(merge(ab.record,b).record),encode(ab.record));
}
```

- [ ] **运行失败检查。** 注册 `sync_tests` 链接 `clipboard_core` 和 `Qt6::Test`；执行 `cmake --build build --target sync_tests`。缺少实现应链接失败；补齐桩使测试运行后还须观察内容边界或合并断言失败，不能把构建失败当作行为已验证。
- [ ] **实现最小协议。** 对支持 MIME 使用明确的已知类型集合；拒绝任何文件引用/承诺，HTML 内部的本机资源不被读取。JSON 使用 `schema=1`；序号以十进制字符串编码以避免 JSON 浮点精度丢失。ID 拒绝分隔符、`..`、空值及超长值；摘要必须是 64 位小写十六进制。

剪贴板正文相关的 `text`、`kind`、载荷摘要必须使用同一个字段版本，验证接收记录时拒绝这些字段的版本不一致，避免正文和实际粘贴数据分离；标题、收藏和归属独立。JSON 内容摘要使用固定排序键的规范编码计算，不依赖未声明的对象遍历次序。

```cpp
// 比较因果关系使用 seen，不能只看墙上时间或 sequence 大小。
const bool incomingObservedLocal =
    incoming.stamp.seen.value(local.stamp.device) >= local.stamp.sequence;
const bool localObservedIncoming =
    local.stamp.seen.value(incoming.stamp.device) >= incoming.stamp.sequence;
// 两者均为 false 且版本不同才是并发；主值按 (sequence,device) 确定。
```

- [ ] **补齐协议行为测试。** 用两个不同 stamp 改同一正文，断言 `conflicts.size()==1`，反向合并得到相同稳定冲突 ID；再次导入冲突不增加副本。删除字段与正文分开合并，普通更新不能把删除改为 false。对 `decode` 输入未知 schema、负数序号、重复/越界字段、坏摘要和文件类型，断言返回空并给出错误。
- [ ] **验证通过。** `build/sync_tests eligibilityUsesPayload differentFieldsConverge`；再运行全部 `sync_tests`。编解码还需覆盖空正文、Unicode、最大有效整数和已知图片 MIME 原始字节保持不变。

## 任务 2：历史变更的原子记录与双库合并

**Files:** 新建 `SyncJournal.h/.cpp`，修改 `HistoryStore.h/.cpp`、`HistoryModel.cpp`、`tests/sync_tests.cpp`、`tests/mcp_tests.cpp`。

**Interfaces:** `SyncJournal` 借用同线程 `QSqlDatabase`；不得在内部偷偷提交调用者的业务事务。

```cpp
class SyncJournal {
public:
    explicit SyncJournal(QSqlDatabase database);
    bool initialize(const QString& deviceId);
    bool recordLocal(const QString& type,const QString& id,
                     const QJsonObject& fields,
                     const QMap<QString,QByteArray>& payloads = {});
    ClipSync::MergeResult mergeRemote(const ClipSync::Record& incoming);
    QVector<ClipSync::Record> pending(int limit) const;
    bool acknowledge(const QString& type,const QString& id,
                     const QByteArray& publishedDigest);
    QByteArray payload(const QString& sha256) const;
    QString error() const;
private:
    QSqlDatabase db;
    mutable QString message;
};
```

`recordLocal` 仅为实际变化字段分配新版本，继承已知因果水位；`mergeRemote` 写入接收版本、冲突及已见信息，但不写 pending。调用者先校验并开启事务，合并失败或业务投影失败时回滚全部状态。新增以下 Store 公共接口，Wiki 在任务 3 实现相同契约。

```cpp
bool beginSync(const QString& deviceId);
QVector<ClipSync::Record> syncPending(int limit = 100) const;
bool applySync(const ClipSync::Record& record,
               const QMap<QString,QByteArray>& payloads);
bool acknowledgeSync(const QString& type,const QString& id,
                     const QByteArray& publishedDigest);
QByteArray syncPayload(const QString& sha256) const;
// HistoryStore 独有；替代主动清理对 expireBefore(max) 的调用。
int clearUnpinned();
```

`acknowledgeSync` 仅确认与待传版本摘要一致的版本；发布期间又产生新编辑时不能清掉新的待传。`beginSync` 幂等建立本机基线，远端墓碑会先合并再发布基线。所有接口失败沿用 `error()`。

- [ ] **测试先行。** 文件数据库而非只有 `:memory:`，验证第二连接及重新打开后仍有待传。

```cpp
void changesSurviveOtherConnections() {
    QTemporaryDir temp; const auto path=temp.filePath("history.sqlite");
    HistoryStore a(path); QVERIFY(a.beginSync("device-a"));
    QString id;
    { HistoryStore writer(path); Clip c; c.kind="text"; c.text="from MCP";
      c.parts={{{"text/plain",c.text.toUtf8()}}}; id=writer.save(c); }
    QVERIFY(!id.isEmpty());
    const auto pending=a.syncPending();
    QVERIFY(std::any_of(pending.begin(),pending.end(),[&](const auto& r){
        return r.type=="clip" && r.id==id;
    }));
    HistoryStore reopened(path); QVERIFY(!reopened.syncPending().isEmpty());
}
```

- [ ] **运行红灯。** 构建并运行 `build/sync_tests changesSurviveOtherConnections`，确认缺失跨连接记录的失败；不会先修改产品实现再补一个恒真的测试。
- [ ] **建立账本与事务边界。** `sync_state(type,id,state)`、`sync_pending(type,id,digest)`、`sync_payloads(hash,data)`、`sync_seen(type,id,digest)`、本机时钟与身份状态、过期掩码。复用 `fingerprint` / `encodeParts`；只有正文变化保存新的载荷，标题/收藏修改不重新编码大图。

```sql
CREATE TABLE IF NOT EXISTS sync_pending(
  type TEXT NOT NULL,id TEXT NOT NULL,digest BLOB NOT NULL,
  PRIMARY KEY(type,id)
);
-- 业务 UPDATE 与对应 state/pending 写入必须位于调用者同一事务。
DELETE FROM sync_pending WHERE type=? AND id=? AND digest=?;
```

- [ ] **覆盖所有真实写入口。** 逐一接入 save、重复捕获、OCR、pin、软删除/恢复、文本/标题编辑、图片旋转、收藏夹增删改排序、批量归属和归档导入；已有批量操作保持整体回滚。队列与本机近期使用排序不产生额外云端内容版本。用实际 MCP `clipboard_create_text` 请求验证待传，不能只测直接 Store 调用。
- [ ] **区分过期和主动删除。** `expireBefore` 删除本机内容但保留已见版本及最小过期掩码，不出队云端墓碑；`clearUnpinned` 生成墓碑再清理未收藏项。`HistoryModel::clearHistory` 切换到新入口，设置确认文案在任务 6 接上同步语义。
- [ ] **故障和双库检查。** 用已有测试方式安装 `BEFORE INSERT ON sync_pending` 的 `RAISE(ABORT,'test')` 触发器，断言业务修改和队列副作用都回滚。两个临时目录的 Store 用 `syncPending`、`syncPayload`、`applySync` 交换记录，断言新增/编辑/删除/恢复收敛，导入不再出队且重复导入无副本。
- [ ] **运行通过检查。** `ctest --test-dir build --output-on-failure -R '^(core|mcp|model|sync)$'`。只在首次开始/恢复时捕获已存在的本地差异，不能靠每次捕获全库导出来补漏。

## 任务 3：Wiki 版本、来源与冲突恢复

**Files:** 修改 `WikiStore.h/.cpp`、`LocalWiki.h/.cpp`、`tests/wiki_store_tests.cpp`、`tests/local_wiki_tests.cpp`、`tests/sync_tests.cpp`；复用前两任务协议和账本。

**Interfaces:** Wiki 实现任务 2 的六个公共同步方法。新增 `LocalWiki::refreshFromSync(const QStringList& ids)`；只通知库列表/受影响的索引，保留 `draft()`。冲突查询由两个 Store 提供：

```cpp
QVariantList syncConflicts() const;
bool restoreSyncConflict(const QString& conflictId);
```

- [ ] **先测正文/版本传播。** 实际调用 `savePage` 两次、交换 `syncPending`，断言接收端正文和两个版本的来源快照相同；为相同本机整数 revision 的两台设备生成不同全局版本 ID。

```cpp
void wikiHasPendingContent() {
    WikiStore store(":memory:"); QVERIFY(store.beginSync("wiki-a"));
    QVERIFY(store.savePage("page","Title","Body",{}));
    QVERIFY(!store.syncPending().isEmpty());
    const auto before=store.syncPending();
    QVERIFY(store.setPreferences("local preference"));
    QCOMPARE(store.syncPending().size(),before.size());
    QVERIFY(store.removePage("page"));
    QVERIFY(!store.syncPending().isEmpty()); // 保留删除，不被级联清空。
}
```

- [ ] **运行失败测试。** 构建/执行 `build/sync_tests wikiHasPendingContent`，再执行草稿测试：创建未保存草稿，调用 `refreshFromSync`，断言 draft 内容和 unsaved 标志不变。
- [ ] **实现事务内版本映射。** `wiki_revisions` 继续作为本机呈现，映射到稳定全局版本 ID；导入来源时验证文本摘要、引用顺序及现有界限，不上传向量、模型和用户偏好。删除仍保留轻量同步墓碑及需要恢复的并发内容。

```sql
CREATE TABLE IF NOT EXISTS sync_wiki_versions(
  page_id TEXT NOT NULL,version_id TEXT NOT NULL,local_revision INTEGER NOT NULL,
  PRIMARY KEY(page_id,version_id),UNIQUE(page_id,local_revision)
);
```

- [ ] **冲突可恢复。** 内容并发保留两个全局版本，按确定规则选主版本；导入顺序不同也得到相同主正文。删除冲突不重现主列表项，`syncConflicts` 返回可查看的内容；明确恢复才写入新恢复版本。正在索引的来源以 hash 验证，远端替换后不得写入不匹配的旧向量。
- [ ] **验证通过。** `ctest --test-dir build --output-on-failure -R '^(wiki_store|local_wiki|sync)$'`，包括源 ID 相同但正文不同、空正文、三设备重复/乱序版本和事务故障。

## 任务 4：真实 macOS 文件接口与账户边界

**Files:** 新建 `MacICloudFiles.h/.mm`、`tests/mac_icloud_tests.mm`，修改 `CMakeLists.txt`；不改既有签名方式或创建 CloudKit 容器。

**Interfaces:** 具体文件类，无多提供者接口；测试可对临时目录单独调用文件协调方法，但业务服务必须先成功执行 iCloud 探测。

```cpp
struct ICloudAvailability {
    QUrl root; QByteArray identity; bool available=false; QString error;
};
struct ICloudFileState {
    bool downloaded=false,uploaded=false,conflicted=false;
    qint64 logicalBytes=-1; QString error;
};
class MacICloudFiles : public QObject {
    Q_OBJECT
public:
    explicit MacICloudFiles(QObject* parent=nullptr);
    ICloudAvailability probe() const;
    bool startWatching(const QUrl& root);
    void stopWatching();
    QByteArray read(const QUrl& file, qint64 maximum, QString* error);
    bool write(const QUrl& file,const QByteArray& data,QString* error);
    bool remove(const QUrl& file,QString* error);
    ICloudFileState state(const QUrl& file) const;
    QList<QUrl> entries(const QUrl& directory,QString* error) const;
signals:
    void filesChanged(const QList<QUrl>& files);
    void identityChanged();
};
```

- [ ] **先测路径和协调读写。** 用 `QTemporaryDir` 调用 write/read 验证完整替换，不写用户历史；建立指向临时目录外的符号链接，断言访问被拒。占位下载、上传状态和未知错误由独立系统状态映射测试验证，不能把普通本地文件当作 uploaded。

```cpp
void localFilesAreNotCloudProof() {
    QTemporaryDir temp; MacICloudFiles files;
    const auto url=QUrl::fromLocalFile(temp.filePath("item.json"));
    QString error; QVERIFY(files.write(url,"{\"schema\":1}",&error));
    QCOMPARE(files.read(url,1024,&error),QByteArray("{\"schema\":1}"));
    QVERIFY(!files.state(url).uploaded);
    QVERIFY(files.read(url,2,&error).isEmpty()); QVERIFY(!error.isEmpty());
}
```

- [ ] **运行红灯后实现。** 注册 `mac_icloud_tests` / CTest `mac_icloud`；实现 NSFileCoordinator 的读、写替换、删除，操作前后检查允许根目录和文件类型，不跟随不受信的符号链接。替换文件临时名唯一，失败不留下半个正式记录。
- [ ] **用真实公开状态。** `ubiquityIdentityToken`、`NSUbiquityIdentityDidChangeNotification`、NSURL ubiquitous resource keys、`startDownloadingUbiquitousItemAtURL`、NSMetadataQuery/NSFilePresenter；登录令牌只以本机不可逆摘要作为绑定依据，不打印账户或文件内容。
- [ ] **权限及身份。** 首次缺少目录权限时由 UI 线程使用 NSOpenPanel，保存本机书签；取消/过期书签/普通目录/账号变化分别返回错误。不在不存在的 Drive 路径自动创建伪造根目录。使用本机 `ThisDeviceOnly` 钥匙串凭据及数据库绑定标识分配写入身份，迁移不复用原设备发布空间。
- [ ] **验证通过。** `build/mac_icloud_tests` 覆盖冲突文件、UTF-8 文件名、下载失败、访问撤销及观察器停止；系统 APIs 真正不具备某项证明能力时报告阻塞，不用恒 true 占位。

## 任务 5：后台交换、附件发布与安全回收

**Files:** 新建 `ICloudSync.h/.cpp`，扩展 `SyncJournal.h/.cpp`、`tests/sync_tests.cpp`、`tests/mac_icloud_tests.mm`。

**Interfaces:**

```cpp
class ICloudSync : public QObject {
    Q_OBJECT
public:
    ICloudSync(const QString& localDirectory,AppSettings* settings,
               QObject* parent=nullptr);
    QVariantMap status() const;
    void requestEnabled(bool enabled);
    void retry();
    QVariantList conflicts() const;
    void restoreConflict(const QString& type,const QString& id);
signals:
    void changed();
    void historyChanged(const QStringList& ids,bool boardsChanged);
    void wikiChanged(const QStringList& ids);
};
```

状态 map 固定字段：`phase`、`error`、`pending`、`bytes`、`usageComplete`、`lastProcessed`、`lastUploaded`、`canRetry`。`phase` 只取 off/preparing/syncing/waiting/idle/error。每轮使用代次编号，关闭/切换账号递增并取消；数据库连接由工作线程自己创建和销毁。

- [ ] **先写状态与回收测试。** 让一个任务处于附件发布后、元数据确认前，断言不能清掉待传也不能回收；替代元数据确认上传后，无引用且无冲突才可退休。任务中途产生新编辑时确认旧 digest 不影响新 pending。两个不同生命周期即使 hash 相同也不能删除错文件。先将下列纯函数仅声明，测试观察失败后再加入函数体。

```cpp
// 回收决策集中为纯函数，加入 SyncJournal.h；每个状态均有反向测试。
struct SyncRetirement {
    bool owned=false,referenced=true,pending=true;
    bool replacementUploaded=false,conflicted=true,enabled=false;
};
bool canRetire(const SyncRetirement& s) {
    return s.enabled && s.owned && !s.referenced && !s.pending
        && s.replacementUploaded && !s.conflicted;
}
// Qt Test 中逐个翻转上述条件并断言 false；只有全部条件满足才 true。
```

- [ ] **观察测试失败，再接实际后台执行。** 并发工作仅一轮在途；事件短暂合并后取最多 100 条待传，先下载/验证远端，再发布本机变更。后台执行不阻塞主线程，不用扫描整个云目录处理每次捕获。源记录缺附件时排队等待，不能以空载荷导入。
- [ ] **持久化发布状态机。** queued → assetsWritten → metadataWritten → uploaded；每阶段仅在实际系统操作成功后推进。`sync_publications` 记录 entity/digest/path/stage；附件账本记录 owner/hash/lifecycle/referenceCount/retired。重启从实际文件与账本交叉核对后恢复。
- [ ] **实现空间估算与清理。** 只枚举 ClipMind 的协议目录，用 logicalBytes 累加实际文件，未知大小使 usageComplete=false；不下载大图计算占用。退休事务先冻结旧生命周期，再删确切的自有路径；出现同内容新引用时建立新生命周期。保留 Wiki 历史/冲突所引用内容及删除墓碑；别的设备拥有的文件不删。
- [ ] **关闭、账号与重试。** 关闭停止观察器和重试，检查代次后才进行每次写/删；已执行写入不能回滚成「从未上传」。账户变化失效后台任务和旧目录，要求重新确认新数据集，拒绝自动把旧账户本地队列导出到新账户。网络错误退避重试，额度/授权错误提示处理；任何失败都保留业务数据。
- [ ] **验证通过。** 确定性测试覆盖乱序、半写、崩溃后重复处理、旧元数据缺附件、退休后同图复用、三设备离线与恢复。`ctest --test-dir build --output-on-failure -R '^(sync|mac_icloud)$'`；单机临时目录验证不记作 iCloud 云端通过。

## 任务 6：Mac 原生设置及模型连接

**Files:** 修改 `AppSettings.cpp`、`MacSettings.h/.mm`、`HistoryModel.h/.cpp`、`LocalWiki.h/.cpp`、`src/main.cpp`、`tests/mac_settings_tests.mm`、`tests/model_tests.cpp`、`tests/local_wiki_tests.cpp`。

**Interfaces:** `AppSettings` 默认值新增 `{"icloudSync",false}`。为 MacSettings 增加 `void setSyncService(ICloudSync* service)`，保留现有构造函数供现有测试及沙盒探针使用。新增 `HistoryModel::refreshFromSync(const QStringList& ids,bool boardsChanged)`：按 ID 更新图片版本并复用增量刷新。

- [ ] **先测试。** `AppSettings` 开关初值 false，保存/重开保持真实布尔值，拒绝字符串值；原生窗口通用页存在标识 `icloudSync` 的 NSSwitch，service 未连接时不可启用。设置窗口切换分类/重开不重复创建服务。

```cpp
// 加入 MacSettingsTests，现有 control()/toggle() 辅助函数可直接复用。
void syncControlIsNativeAndUnavailableWithoutService() {
    panel->setPage(0);
    auto* item=control(@"icloudSync");
    QVERIFY([item isKindOfClass:NSSwitch.class]);
    QVERIFY(!item.enabled);
    QVERIFY(!settings->values().value("icloudSync").toBool());
}
```

- [ ] **运行红灯。** `build/mac_settings_tests syncControlIsNativeAndUnavailableWithoutService`。再加 service 失败返回时不把开关留在开启状态的行为测试；仅成功准备才持久化启用。
- [ ] **连接真实服务。** `main.cpp` 在 macOS 初始化 ICloudSync，连接 historyChanged/wikiChanged，设置页通过 `setSyncService` 获取服务；非 macOS 不实例化。孤立 smoke/profile/test 数据目录默认不接触真实 iCloud，即使拷贝来的 settings.ini 含 true 也不启用云端测试副作用。

```cpp
QObject::connect(&sync,&ICloudSync::historyChanged,
                 &history,&HistoryModel::refreshFromSync);
QObject::connect(&sync,&ICloudSync::wikiChanged,
                 &localWiki,&LocalWiki::refreshFromSync);
nativeSettings.setSyncService(&sync);
```

- [ ] **渲染与操作。** 新分组使用已有 `toggleRow`、系统动态色和原生按钮；NSSwitch 事件调用 requestEnabled，不直接写偏好伪装成功。状态标签、时间和大小从 status 读取；重试只在 canRetry 出现，冲突入口只在存在冲突时出现。窗口关闭不停止已启用后台同步；应用退出保存待传并安全停止线程。
- [ ] **冲突可访问且可恢复。** 原生列表按需展示 syncConflicts 的标题/设备/版本及内容预览，明确恢复调用 restoreConflict；不能静默删除冲突。主动「删除历史」确认文案说明同步开启时会影响其他设备，取消不改任何数据。
- [ ] **验证通过。** 原生明暗主题下检查开关正常/禁用/键盘焦点、取消授权和出错回滚、较长中文状态及大小不溢出；模型测试验证远端图片仅使对应缓存失效、选择和未保存 Wiki 草稿保留。

## 任务 7：端到端验证、打包及交付证据

**Files:** 更新 `README.md`、`docs/VALIDATION.md`；测试输出留在构建/临时目录，不提交个人历史、真实账户标识或截图。

- [ ] **配置和基线。** 当前可用目录为 `build`（Release，Qt 位于 `/opt/homebrew/lib/cmake/Qt6`）；`build-macos-arm64` 尚不存在。执行前重新核实，无需重装现有依赖。

```sh
cmake -S . -B build
cmake --build build --parallel 4
ctest --test-dir build --output-on-failure
```

记录改动前后的当前代码 SHA、测试结果及任何基线失败。新目标仅在其依赖落实后加入构建；构建失败不能记为功能测试通过。

- [ ] **性能。** 用 `tests/startup_benchmark.py --help` 核实参数，在只读原库快照或合成库上分别记录首帧、可见内容和常驻再呼出。真实用户数据库不作为写入目标。

```sh
python3 tests/startup_benchmark.py --app build/ClipMind.app \
  --database "$sync_benchmark_db" --runs 5 --output "$sync_benchmark_output"
```

`sync_benchmark_db` 指向明确准备的测试数据库，`sync_benchmark_output` 指向本次构建输出文件；运行前先记录这两个实际绝对路径。同步关闭、同步开启但网络慢、首次大批量同步分别测量，不能以 SQL 查询时间代替面板体验。

- [ ] **真实 iCloud 验证。** 测试使用独立合成记录和 `ClipMind/Validation/<UUID>` 专用目录，普通 CTest 不自动启用此项。在 `mac_icloud_tests` 新增显式 `liveRoundTrip` 测试，只在 `CLIPMIND_LIVE_ICLOUD_TEST=1` 时运行；真实服务与其身份/权限判断保持相同，禁止用 fixture 模式跳过验证。

```sh
CLIPMIND_LIVE_ICLOUD_TEST=1 build/mac_icloud_tests liveRoundTrip
```

将合成文本和图片发布，等待真实上传状态，在另一台同账号 Mac 验证下载、编辑、删除、离线恢复和睡眠唤醒。若无法获得第二台 Mac，继续完成本地及单机验证，明确标注双机项未完成，不能宣称整个功能已验收。撤销权限/账号切换用可控测试账户；不擅自退出用户当前系统账户。

- [ ] **打包检查。** 复用 `scripts/build-macos.sh` 所用官方 Qt 工具链及现有 `tests/macos_bundle_check.py`；确认 SDK 可用后执行，不为测试切换用户的系统签名/权限。验证打包应用实际设置窗口与动态库，保留临时签名模式，不声称 App Store 可上架。

```sh
python3 tests/macos_bundle_check.py dist/ClipMind.app
codesign --verify --deep --strict dist/ClipMind.app
```

上述命令只在 dist 为本次产物且打包完整后运行；不能用老包替当前代码验收。

- [ ] **完整回归与最终审阅。** 修改后运行全部现有 CTest 和新增测试；原生像素验收不得以 offscreen 跳过替代。审阅所有产品修改是否覆盖设计 1–11 节，记录真实云端/双机、配额错误等可测与不可测项。README 删除「完全没有同步」的旧表述但准确保留能力边界，VALIDATION 写入证据及缺口。
- [ ] **保留交付。** 不自动提交、推送、合并或创建 PR。完成报告说明真实可用功能、测试、未通过/无法验证项和使用入口；未满足双机验收时不把整体标记为完成。

## 执行前审阅记录

- 设计覆盖：任务 1 对应范围/输入/合并；任务 2–3 对应原子写入/历史/Wiki/冲突；任务 4–5 对应平台/身份/离线/占用/回收；任务 6 对应设置/模型；任务 7 对应性能/真实云端/打包。
- 接口约定：Store 同步入口在任务 2 定义、任务 3 复用；ICloudSync 和模型刷新信号在任务 5–6 对齐；未引入通用提供者接口。
- 最终计划审阅及执行方式选择仍待用户确认。建议同一执行者在本任务顺序完成，减少核心协议、事务和 UI 之间的交接。
