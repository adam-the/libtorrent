#include "test/helpers/test_main_thread.h"

class TestSequential : public TestFixtureWithMainThread {
  CPPUNIT_TEST_SUITE(TestSequential);

  CPPUNIT_TEST(test_order);
  CPPUNIT_TEST(test_peer_with_few_chunks);
  CPPUNIT_TEST(test_high_priority_first);
  CPPUNIT_TEST(test_first_and_last_chunk);
  CPPUNIT_TEST(test_priority_change);
  CPPUNIT_TEST(test_rare_chunk);
  CPPUNIT_TEST(test_rare_chunk_waits);
  CPPUNIT_TEST(test_rare_chunk_priorities);
  CPPUNIT_TEST(test_rare_chunk_seeders);

  CPPUNIT_TEST(test_started_chunk);
  CPPUNIT_TEST(test_lost_peer);
  CPPUNIT_TEST(test_failed_chunk);
  CPPUNIT_TEST(test_silent_peer);
  CPPUNIT_TEST(test_slow_peer);
  CPPUNIT_TEST(test_pipe_size);

  CPPUNIT_TEST(test_toggle);

  CPPUNIT_TEST_SUITE_END();

public:
  void setUp() override;

  void test_order();
  void test_peer_with_few_chunks();
  void test_high_priority_first();
  void test_first_and_last_chunk();
  void test_priority_change();
  void test_rare_chunk();
  void test_rare_chunk_waits();
  void test_rare_chunk_priorities();
  void test_rare_chunk_seeders();

  void test_started_chunk();
  void test_lost_peer();
  void test_failed_chunk();
  void test_silent_peer();
  void test_slow_peer();
  void test_pipe_size();

  void test_toggle();

private:
  void advance_time(std::chrono::seconds t);
};
