#include <QtTest>

#include "tst_lfqueue.h"
#include "tst_blf.h"
#include "tst_ascheader.h"
#include "tst_nativecsv.h"
#include "tst_synthetic_classic.h"
#include "tst_virtualbus.h"
#include "tst_logformat.h"
#include "tst_candumpparser.h"
#include "tst_ascparser.h"
#include "tst_trcparser.h"
#include "tst_csvparser.h"
#include "tst_gvretparser.h"
#include "tst_legacybus.h"
#include "tst_logreader.h"
#include "tst_largelog.h"
#include "tst_syntheticsweep.h"
#include "tst_loaderformat.h"
#include "tst_asynclogloader.h"
#include "tst_framesearch.h"
#include "tst_signalsearch.h"
#include "tst_jumptotime.h"
#include "tst_bookmarks.h"
#include "tst_searchjob.h"
#include "tst_searchpanel.h"


int main(int argc, char** argv)
{
   QApplication app(argc, argv);

   int status = 0;
   auto ASSERT_TEST = [&status, argc, argv](QObject* obj) {
     status |= QTest::qExec(obj, argc, argv);
     delete obj;
   };

   ASSERT_TEST(new TestLFQueue());
   ASSERT_TEST(new TestBLF());
   ASSERT_TEST(new TestASCHeader());
   ASSERT_TEST(new TestNativeCSV());
   ASSERT_TEST(new TestSyntheticClassic());
   ASSERT_TEST(new TestVirtualBus());
   ASSERT_TEST(new TestLogFormat());
   ASSERT_TEST(new TestCandumpParser());
   ASSERT_TEST(new TestAscParser());
   ASSERT_TEST(new TestTrcParser());
   ASSERT_TEST(new TestCsvParser());
   ASSERT_TEST(new TestGvretParser());
   ASSERT_TEST(new TestLegacyBus());
   ASSERT_TEST(new TestLogReader());
   ASSERT_TEST(new TestLargeLog());
   ASSERT_TEST(new TestSyntheticSweep());
   ASSERT_TEST(new TestLoaderFormat());
   ASSERT_TEST(new TestAsyncLogLoader());
   ASSERT_TEST(new TestFrameSearch());
   ASSERT_TEST(new TestSignalSearch());
   ASSERT_TEST(new TestJumpToTime());
   ASSERT_TEST(new TestBookmarks());
   ASSERT_TEST(new TestSearchJob());
   ASSERT_TEST(new TestSearchPanel());

   return status;
}
