/*
 * Bittorrent Client using Qt and libtorrent.
 * Copyright (C) 2026  Tachson <b8501097@gmail.com>
 *
 * This program is free software; you can redistribute it and/or
 * modify it under the terms of the GNU General Public License
 * as published by the Free Software Foundation; either version 2
 * of the License, or (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program; if not, write to the Free Software
 * Foundation, Inc., 51 Franklin Street, Fifth Floor, Boston, MA  02110-1301, USA.
 *
 * In addition, as a special exception, the copyright holders give permission to
 * link this program with the OpenSSL project's "OpenSSL" library (or with
 * modified versions of it that use the same license as the "OpenSSL" library),
 * and distribute the linked executables. You must obey the GNU General Public
 * License in all respects for all of the code used other than "OpenSSL".  If you
 * modify file(s), you may extend this exception to your version of the file(s),
 * but you are not obligated to do so. If you do not wish to do so, delete this
 * exception statement from your version.
 */

#include <QFuture>
#include <QFutureWatcher>
#include <QSqlDatabase>
#include <QTemporaryDir>
#include <QTest>
#include <QVariant>

#include "base/keyvaluedatastorage.h"
#include "base/logger.h"
#include "base/path.h"
#include "base/profile.h"
#include "base/utils/fs.h"

using namespace Qt::Literals::StringLiterals;

namespace
{
    bool waitForFutureWithTimeout(const QFuture<QVariant> &future, const int timeoutMs = 5000)
    {
        if (future.isFinished())
            return true;

        QFutureWatcher<QVariant> watcher;
        watcher.setFuture(future);
        return QTest::qWaitFor([&watcher]() { return watcher.isFinished(); }, timeoutMs);
    }
}

class TestKeyValueDataStorage final : public QObject
{
    Q_OBJECT
    Q_DISABLE_COPY_MOVE(TestKeyValueDataStorage)

public:
    TestKeyValueDataStorage() = default;

private slots:
    void initTestCase()
    {
        QVERIFY(m_tempDir.isValid());
        Logger::initInstance();
        Profile::initInstance(Path(m_tempDir.path()), {}, false);
    }

    void cleanupTestCase()
    {
        Profile::freeInstance();
        Logger::freeInstance();
    }

    void testFetchDoesNotDeadlockWhenInitDBFails() const
    {
        // Pre-create a directory where the .db file belongs so dbPath.exists()
        // is true while SQLite db.open() deterministically fails on initDB().
        const Path dataDir = specialFolderLocation(SpecialFolder::Data);
        QVERIFY(Utils::Fs::mkpath(dataDir));
        const Path blockingDir = dataDir / Path(u"FailDB.db"_s);
        QVERIFY(Utils::Fs::mkdir(blockingDir));
        QVERIFY(blockingDir.exists());

        KeyValueDataStorage storage {u"FailDB"_s};

        // Case 1: Queue storeValue + fetchValue together on startup before Worker::initDB() fails.
        storage.storeValue(u"k1"_s, u"v1"_s);
        QFuture<QVariant> firstFuture = storage.fetchValue(u"k1"_s);
        QVERIFY(waitForFutureWithTimeout(firstFuture));
        QVERIFY(!firstFuture.takeResult().isValid());

        // Case 2: Wait until Worker::run() has exited after failure, then enqueue another fetchValue().
        // Without the m_failed guard, this would queue onto a dead worker and hang takeResult() forever.
        QTest::qWait(100);
        QFuture<QVariant> secondFuture = storage.fetchValue(u"k2"_s);
        QVERIFY(waitForFutureWithTimeout(secondFuture));
        QVERIFY(!secondFuture.takeResult().isValid());
    }

    void testStoreFetchRemoveRoundTrip() const
    {
        if (!QSqlDatabase::isDriverAvailable(u"QSQLITE"_s))
            QSKIP("QSQLITE driver is not available in this environment");

        KeyValueDataStorage storage {u"RoundTripDB"_s};

        storage.storeValue(u"alpha"_s, QByteArray("payload-1"));
        QFuture<QVariant> initialFetch = storage.fetchValue(u"alpha"_s);
        QVERIFY(waitForFutureWithTimeout(initialFetch));
        QCOMPARE(initialFetch.takeResult().toByteArray(), QByteArray("payload-1"));

        storage.removeValue(u"alpha"_s);
        QFuture<QVariant> afterRemoveFetch = storage.fetchValue(u"alpha"_s);
        QVERIFY(waitForFutureWithTimeout(afterRemoveFetch));
        QVERIFY(!afterRemoveFetch.takeResult().isValid());
    }

private:
    QTemporaryDir m_tempDir;
};

QTEST_GUILESS_MAIN(TestKeyValueDataStorage)
#include "testkeyvaluedatastorage.moc"
