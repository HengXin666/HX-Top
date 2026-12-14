#include "core/disk_map/disk_map.h"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QTest>

using namespace hx::disk_map;

static void writeFile(const QString &p, qint64 bytes) {
    QFile f(p);
    QVERIFY(f.open(QIODevice::WriteOnly));
    QByteArray chunk(64 * 1024, 'x');
    for (qint64 left = bytes; left > 0; left -= chunk.size())
        f.write(chunk.constData(), qMin<qint64>(left, chunk.size()));
}

class DiskMapTest : public QObject {
    Q_OBJECT
    QTemporaryDir tmp;
private slots:
    void initTestCase() {
        QVERIFY(tmp.isValid());
        QDir d(tmp.path());
        d.mkpath("big/inner");
        d.mkpath("small");
        writeFile(tmp.filePath("big/a.bin"), 4 << 20);
        writeFile(tmp.filePath("big/inner/b.bin"), 2 << 20);
        for (int i = 0; i < 20; ++i)
            writeFile(tmp.filePath(QString("small/f%1").arg(i)), 4096);
        writeFile(tmp.filePath("top.bin"), 1 << 20);
        QFile::link(tmp.filePath("big/a.bin"), tmp.filePath("link")); // symlink is not followed
    }
    void scanSumsAndSorts() {
        ScanOptions o;
        o.root = tmp.path().toStdString();
        Progress p;
        auto t = scan(o, p);
        QVERIFY(t);
        QVERIFY(t->size >= uint64_t(7 << 20));
        QCOMPARE(t->children.front()->name, std::string("big"));
        QVERIFY(t->children.front()->size >= uint64_t(6 << 20));
        const Node *small = nullptr;
        for (auto &c : t->children)
            if (c->name == "small")
                small = c.get();
        QVERIFY(small);
        QCOMPARE(small->smallCount, 20u);
        QVERIFY(small->children.empty());
        QCOMPARE(t->files, uint64_t(24)); // 2 big + 20 small + top + symlink
        QCOMPARE(t->children.front()->children.front()->path(), tmp.filePath("big/a.bin").toStdString());
    }
    void cancelStopsEarly() {
        ScanOptions o;
        o.root = tmp.path().toStdString();
        Progress p;
        p.cancel = true;
        auto t = scan(o, p);
        QVERIFY(t);
        QVERIFY(p.dirs.load() <= 1);
    }
    void sunburstSpansAndMerge() {
        ScanOptions o;
        o.root = tmp.path().toStdString();
        Progress p;
        auto t = scan(o, p);
        auto segs = sunburst(*t, 5, 1.2);
        double ring1 = 0;
        int maxDepth = 0;
        for (auto &s : segs) {
            if (s.depth == 1)
                ring1 += s.span;
            maxDepth = std::max(maxDepth, s.depth);
        }
        QVERIFY(ring1 <= 360.0001);
        QVERIFY(ring1 > 300);
        QVERIFY(maxDepth >= 2);
        auto shallow = sunburst(*t, 1);
        for (auto &s : shallow)
            QCOMPARE(s.depth, 1);
        // A huge minSpan folds everything into one "其他" slice per ring.
        auto merged = sunburst(*t, 1, 400);
        QCOMPARE(int(merged.size()), 1);
        QVERIFY(merged.front().node == nullptr);
    }
    void treemapFillsBox() {
        ScanOptions o;
        o.root = tmp.path().toStdString();
        Progress p;
        auto t = scan(o, p);
        auto tiles = treemap(*t, 400, 300);
        double area = 0;
        for (auto &x : tiles) {
            area += x.w * x.h;
            QVERIFY(x.x >= -0.01 && x.y >= -0.01 && x.x + x.w <= 400.01 && x.y + x.h <= 300.01);
        }
        QVERIFY(qAbs(area - 120000) < 1);
    }
};

QTEST_GUILESS_MAIN(DiskMapTest)
#include "tst_disk_map.moc"
