#include "test/helpers/test_main_thread.h"

class test_chunk_selector : public TestFixtureWithMainThread {
  CPPUNIT_TEST_SUITE(test_chunk_selector);

  CPPUNIT_TEST(test_rarity_changes);
  CPPUNIT_TEST(test_equally_rare);
  CPPUNIT_TEST(test_none_left);

  CPPUNIT_TEST_SUITE_END();

public:
  void test_rarity_changes();
  void test_equally_rare();
  void test_none_left();
};
