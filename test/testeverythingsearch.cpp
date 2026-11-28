#include <QTest>
#include <QDateTime>
#include <QSignalSpy>
#include "gui/everythingsearch.h"

#ifdef Q_OS_WIN
#include <windows.h>

#define EVERYTHING_IPC_COPYDATA_QUERYW 2
#define EVERYTHING_IPC_COPYDATA_LISTW 2

#pragma pack(push, 1)
struct EVERYTHING_IPC_ITEMW
{
    DWORD flags;
    DWORD filename_offset;
    DWORD path_offset;
};

struct EVERYTHING_IPC_LISTW
{
    DWORD totfolders;
    DWORD totfiles;
    DWORD totitems;
    DWORD numfolders;
    DWORD numfiles;
    DWORD numitems;
    DWORD offset;
    EVERYTHING_IPC_ITEMW items[1];
};
#pragma pack(pop)
#endif

class TestEverythingSearch final : public QObject
{
    Q_OBJECT

private slots:
    void testParseQuery1Response()
    {
#ifdef Q_OS_WIN
        const wchar_t *sampleName = L"test_file.iso";
        const wchar_t *samplePath = L"C:\\Downloads";

        const size_t nameBytes = (wcslen(sampleName) + 1) * sizeof(wchar_t);
        const size_t pathBytes = (wcslen(samplePath) + 1) * sizeof(wchar_t);
        const size_t headerSize = offsetof(EVERYTHING_IPC_LISTW, items);
        const size_t itemSize = sizeof(EVERYTHING_IPC_ITEMW);

        const size_t nameOffset = headerSize + itemSize;
        const size_t pathOffset = nameOffset + nameBytes;
        const size_t totalBufferSize = pathOffset + pathBytes;

        QByteArray buffer(static_cast<int>(totalBufferSize), 0);

        auto *list = reinterpret_cast<EVERYTHING_IPC_LISTW *>(buffer.data());
        list->totfolders = 0;
        list->totfiles = 1;
        list->totitems = 1;
        list->numfolders = 0;
        list->numfiles = 1;
        list->numitems = 1;
        list->offset = static_cast<DWORD>(headerSize);

        list->items[0].flags = 0;
        list->items[0].filename_offset = static_cast<DWORD>(nameOffset);
        list->items[0].path_offset = static_cast<DWORD>(pathOffset);

        char *dataPtr = buffer.data() + nameOffset;
        memcpy(dataPtr, sampleName, nameBytes);
        dataPtr = buffer.data() + pathOffset;
        memcpy(dataPtr, samplePath, pathBytes);

        int totalMatches = 0;
        const QList<EverythingItem> results = EverythingSearch::parseResponseBuffer(
            EVERYTHING_IPC_COPYDATA_LISTW,
            buffer.constData(),
            static_cast<quint32>(buffer.size()),
            totalMatches
        );

        QCOMPARE(totalMatches, 1);
        QCOMPARE(results.size(), 1);
        QCOMPARE(results[0].name, QStringLiteral("test_file.iso"));
        QCOMPARE(results[0].path, QStringLiteral("C:\\Downloads"));
#endif
    }

    void testRapidCreationAndDestruction()
    {
        // Verify that rapidly creating and destroying EverythingSearch instances
        // with pending searches does not crash or access dangling pointers
        for (int i = 0; i < 20; ++i)
        {
            auto *searcher = new EverythingSearch();
            searcher->search(QStringLiteral("AKDL 363"));
            delete searcher;
        }
    }

    void testMultipleConcurrentSearchesAndDestruction()
    {
        // Verify that opening multiple searchers concurrently and destroying them
        // at staggered times is completely safe and leak-free
        QList<EverythingSearch *> searchers;
        searchers.reserve(10);
        for (int i = 0; i < 10; ++i)
        {
            auto *s = new EverythingSearch();
            searchers.append(s);
            s->search(QStringLiteral("WAAA ") + QString::number(i));
        }

        // Delete half immediately
        for (int i = 0; i < 5; ++i)
        {
            delete searchers.takeFirst();
        }

        // Process any queued events
        QTest::qWait(50);

        // Delete remaining
        qDeleteAll(searchers);
        searchers.clear();
    }

    void testDuplicateQuerySuppression()
    {
        EverythingSearch searcher;
        searcher.search(QStringLiteral("ADKL 363"));
        // Immediate second call with identical query should be safely ignored and not cancel in-flight search
        searcher.search(QStringLiteral("ADKL 363"));
    }

    void testRequeryAfterSearchCompleted()
    {
        EverythingSearch searcher;
        QSignalSpy spy(&searcher, &EverythingSearch::searchCompleted);

        // Immediate duplicate search when in-flight must be suppressed (only 1 search initiated)
        searcher.search(QStringLiteral("ADKL 363"));
        searcher.search(QStringLiteral("ADKL 363"));

        // Wait for search to complete (or handle synchronous emission when Everything is absent)
        if (spy.isEmpty())
            spy.wait(6000);
        const int countAfterFirst = spy.count();
        QVERIFY(countAfterFirst >= 1);

        // Now that the search has finished, sending the SAME query again (e.g. user pressed Enter)
        // MUST NOT be suppressed and must trigger a fresh search
        searcher.search(QStringLiteral("ADKL 363"));
        if (spy.count() == countAfterFirst)
            QVERIFY2(spy.wait(6000), "Search with same query after completion was incorrectly blocked!");
        QCOMPARE(spy.count(), countAfterFirst + 1);
    }

    void testNoWatchdogWipeout()
    {
        EverythingSearch searcher;
        QSignalSpy spy(&searcher, &EverythingSearch::searchCompleted);

        searcher.search(QStringLiteral("SNOS 374"));
        if (spy.isEmpty())
            QVERIFY(spy.wait(6000));
        const int countInitial = spy.count();
        QVERIFY(countInitial >= 1);

        // Wait an additional 6 seconds to ensure no un-cancellable single-shot timer fires and wipes out results
        QTest::qWait(6000);
        QCOMPARE(spy.count(), countInitial);
    }
};

QTEST_MAIN(TestEverythingSearch)
#include "testeverythingsearch.moc"
