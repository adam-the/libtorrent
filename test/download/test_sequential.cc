#include "config.h"

#include "test/download/test_sequential.h"

#include <algorithm>
#include <memory>
#include <vector>

#include "download/chunk_selector.h"
#include "download/chunk_statistics.h"
#include "download/delegator.h"
#include "protocol/peer_chunks.h"
#include "protocol/request_list.h"
#include "test/helpers/network.h"
#include "torrent/data/block_list.h"
#include "torrent/data/download_data.h"
#include "torrent/peer/peer_info.h"

CPPUNIT_TEST_SUITE_REGISTRATION(TestSequential);

namespace {

constexpr uint32_t block_size       = torrent::Delegator::block_size;
constexpr uint32_t blocks_per_chunk = 2;

// Blocks are numbered through the whole torrent, so chunk 3 has the blocks 6 and 7.
using block_list = std::vector<uint32_t>;

class TestData : public torrent::DownloadData {
public:
  using torrent::DownloadData::mutable_completed_bitfield;
  using torrent::DownloadData::mutable_high_priority;
  using torrent::DownloadData::mutable_normal_priority;
};

struct TestPeer {
  TestPeer(torrent::Delegator* delegator, uint32_t size, const std::vector<uint32_t>& indices);

  // Requests up to 'count' blocks, in the order they would be sent to the peer.
  block_list            request(uint32_t count);
  void                  receive(uint32_t block);

  torrent::PeerInfo     info{wrap_ai_get_first_sa("1.2.3.4", "5000").get()};
  torrent::PeerChunks   chunks;
  torrent::RequestList  requests;
};

// Connects the selector and the delegator like DownloadProtocol does.
struct TestDownload {
  TestDownload(uint32_t size);
  ~TestDownload();

  TestPeer*             add_peer(const std::vector<uint32_t>& indices);
  TestPeer*             add_seeder();

  void                  set_priorities(TestData::priority_ranges high, TestData::priority_ranges normal);

  torrent::BlockList*   started_chunk(uint32_t index);

  uint32_t                               size;
  bool                                   others_downloading{false};
  TestData                               data;
  torrent::ChunkStatistics               statistics;
  torrent::ChunkSelector                 selector{&data};
  torrent::Delegator                     delegator;
  std::vector<std::unique_ptr<TestPeer>> peers;
};

TestPeer::TestPeer(torrent::Delegator* delegator, uint32_t size, const std::vector<uint32_t>& indices) {
  chunks.set_peer_info(&info);
  chunks.bitfield()->set_size_bits(size);
  chunks.bitfield()->allocate();
  chunks.bitfield()->unset_all();

  for (auto index : indices)
    chunks.bitfield()->set(index);

  requests.set_delegator(delegator);
  requests.set_peer_chunks(&chunks);
}

block_list
TestPeer::request(uint32_t count) {
  block_list blocks;

  for (auto* piece : requests.delegate(count))
    blocks.push_back(piece->index() * blocks_per_chunk + piece->offset() / block_size);

  return blocks;
}

void
TestPeer::receive(uint32_t block) {
  torrent::Piece piece(block / blocks_per_chunk, (block % blocks_per_chunk) * block_size, block_size);

  CPPUNIT_ASSERT(requests.downloading(piece));

  requests.transfer()->set_position(block_size);
  requests.finished();
}

TestDownload::TestDownload(uint32_t s) : size(s) {
  data.mutable_completed_bitfield()->set_size_bits(size);
  data.mutable_completed_bitfield()->allocate();
  data.mutable_completed_bitfield()->unset_all();
  data.mutable_normal_priority()->insert(0, size);

  statistics.initialize(size);
  selector.initialize(&statistics);
  selector.update_priorities();

  delegator.set_sequential(true);
  delegator.slot_chunk_find()            = [this](auto pc) { return selector.find(pc); };
  delegator.slot_chunk_find_sequential() = [this](auto pc) { return selector.find_sequential(pc, others_downloading); };
  delegator.slot_chunk_find_missing()    = [this](auto pc, auto from) { return selector.find_missing(pc, from); };
  delegator.slot_chunk_size()            = [](auto) { return blocks_per_chunk * block_size; };

  delegator.transfer_list()->slot_canceled()  = [this](auto index) { selector.not_using_index(index); };
  delegator.transfer_list()->slot_queued()    = [this](auto index) { selector.using_index(index); };
  delegator.transfer_list()->slot_completed() = [this](auto index) {
      data.mutable_completed_bitfield()->set(index);
      delegator.transfer_list()->hash_succeeded(index, nullptr);
    };
}

TestDownload::~TestDownload() {
  for (auto& peer : peers)
    peer->requests.clear();

  delegator.transfer_list()->clear();
}

TestPeer*
TestDownload::add_peer(const std::vector<uint32_t>& indices) {
  auto* peer = peers.emplace_back(std::make_unique<TestPeer>(&delegator, size, indices)).get();

  statistics.received_connect(&peer->chunks);
  return peer;
}

TestPeer*
TestDownload::add_seeder() {
  std::vector<uint32_t> indices(size);
  std::generate(indices.begin(), indices.end(), [i = 0]() mutable { return i++; });

  return add_peer(indices);
}

void
TestDownload::set_priorities(TestData::priority_ranges high, TestData::priority_ranges normal) {
  *data.mutable_high_priority()   = std::move(high);
  *data.mutable_normal_priority() = std::move(normal);

  selector.update_priorities();
}

torrent::BlockList*
TestDownload::started_chunk(uint32_t index) {
  auto itr = delegator.transfer_list()->find(index);

  CPPUNIT_ASSERT(itr != delegator.transfer_list()->end());
  return *itr;
}

TestData::priority_ranges
make_ranges(std::initializer_list<std::pair<uint32_t, uint32_t>> list) {
  TestData::priority_ranges ranges;

  for (auto range : list)
    ranges.insert(range);

  return ranges;
}

} // namespace

void
TestSequential::setUp() {
  TestFixtureWithMainThread::setUp();

  // Start at a whole second.
  m_main_thread->test_set_cached_time(0s);
}

void
TestSequential::advance_time(std::chrono::seconds t) {
  m_main_thread->test_add_cached_time(t);
  m_main_thread->test_process_events_without_cached_time();
}

// The chunks at the end are the rarest, so rarest first would start there.
void
TestSequential::test_order() {
  TestDownload download(100);

  auto* seeder = download.add_seeder();
  auto* first  = download.add_peer({0, 1, 2, 3, 4});
  auto* second = download.add_peer({0, 1, 2, 3, 98});

  CPPUNIT_ASSERT((first->request(3) == block_list{0, 1, 2}));
  CPPUNIT_ASSERT((second->request(2) == block_list{3, 4}));
  CPPUNIT_ASSERT((seeder->request(3) == block_list{5, 6, 7}));
  CPPUNIT_ASSERT((second->request(3) == block_list{196, 197}));

  for (uint32_t block = 8; block < 196; ++block)
    CPPUNIT_ASSERT((seeder->request(1) == block_list{block}));

  CPPUNIT_ASSERT((seeder->request(5) == block_list{198, 199}));
  CPPUNIT_ASSERT(seeder->request(5).empty());
}

void
TestSequential::test_peer_with_few_chunks() {
  TestDownload download(10);

  auto* peer = download.add_peer({3, 7});

  CPPUNIT_ASSERT((peer->request(10) == block_list{6, 7, 14, 15}));
  CPPUNIT_ASSERT(peer->request(10).empty());

  peer->receive(6);
  peer->receive(7);

  CPPUNIT_ASSERT(download.data.completed_bitfield()->get(3));
  CPPUNIT_ASSERT(peer->request(10).empty());
}

// Rarest first mixes in one normal chunk for every three high ones.
void
TestSequential::test_high_priority_first() {
  TestDownload download(20);
  download.set_priorities(make_ranges({{10, 18}}), make_ranges({{0, 10}, {18, 20}}));

  auto* seeder = download.add_seeder();

  for (uint32_t block = 20; block < 36; ++block)
    CPPUNIT_ASSERT((seeder->request(1) == block_list{block}));

  CPPUNIT_ASSERT((seeder->request(3) == block_list{0, 1, 2}));

  CPPUNIT_ASSERT(download.started_chunk(10)->priority() == torrent::PRIORITY_HIGH);
  CPPUNIT_ASSERT(download.started_chunk(0)->priority() == torrent::PRIORITY_NORMAL);

  // A peer that has no high priority chunk is still used.
  CPPUNIT_ASSERT((download.add_peer({5, 6})->request(2) == block_list{10, 11}));
}

// The ranges that File::flag_prioritize_first and flag_prioritize_last give for one file.
void
TestSequential::test_first_and_last_chunk() {
  TestDownload download(10);
  download.set_priorities(make_ranges({{0, 1}, {9, 10}}), make_ranges({{1, 9}}));

  CPPUNIT_ASSERT((download.add_seeder()->request(6) == block_list{0, 1, 18, 19, 2, 3}));
}

// The order follows the current priorities, also for chunks that others started before they changed.
void
TestSequential::test_priority_change() {
  TestDownload download(10);

  auto* peer   = download.add_peer({4});
  auto* seeder = download.add_seeder();

  CPPUNIT_ASSERT((peer->request(1) == block_list{8}));
  CPPUNIT_ASSERT((seeder->request(1) == block_list{0}));

  download.set_priorities(make_ranges({{4, 6}}), make_ranges({{0, 4}, {6, 10}}));
  CPPUNIT_ASSERT((seeder->request(4) == block_list{1, 9, 10, 11}));

  // A chunk that is no longer wanted is only finished when there is nothing else to do.
  download.set_priorities({}, make_ranges({{8, 9}}));
  CPPUNIT_ASSERT((peer->request(2).empty()));
  CPPUNIT_ASSERT((seeder->request(2) == block_list{16, 17}));

  peer->requests.clear();
  CPPUNIT_ASSERT((seeder->request(2) == block_list{8}));
}

// A chunk that no other downloader has comes first, and so does one that less than a third as many have.
void
TestSequential::test_rare_chunk() {
  for (bool ask_seeder : {true, false}) {
    for (uint32_t copies = 0; copies <= 7; ++copies) {
      TestDownload download(11);

      // Nobody has all chunks but the seeder.
      download.set_priorities({}, make_ranges({{0, 10}}));

      for (uint32_t i = 0; i < copies; ++i)
        download.add_peer({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});

      for (uint32_t i = copies; i < 7; ++i)
        download.add_peer({0, 1, 2, 3, 4, 5, 6, 7, 8});

      auto* peer = ask_seeder ? download.add_seeder() : download.add_peer({0, 1, 2, 3, 4, 5, 6, 7, 8, 9});

      download.others_downloading = true;

      if (copies < 3)
        CPPUNIT_ASSERT((peer->request(2) == block_list{18, 19}));

      CPPUNIT_ASSERT((peer->request(4) == block_list{0, 1, 2, 3}));
    }
  }
}

// Chunks that were started are finished first.
void
TestSequential::test_rare_chunk_waits() {
  TestDownload download(10);
  download.others_downloading = true;

  auto* peer   = download.add_peer({0});
  auto* seeder = download.add_seeder();

  CPPUNIT_ASSERT((peer->request(1) == block_list{0}));
  CPPUNIT_ASSERT((seeder->request(1) == block_list{1}));

  // Nobody has any of the others.
  auto first = seeder->request(1);

  CPPUNIT_ASSERT(first.size() == 1 && first[0] % blocks_per_chunk == 0);
  CPPUNIT_ASSERT((seeder->request(1) == block_list{first[0] + 1}));
}

void
TestSequential::test_rare_chunk_priorities() {
  TestDownload download(40);
  download.others_downloading = true;
  download.set_priorities(make_ranges({{20, 40}}), make_ranges({{0, 20}}));

  auto* seeder = download.add_seeder();

  for (int i = 0; i < 40; ++i)
    CPPUNIT_ASSERT((seeder->request(2).at(0) / blocks_per_chunk >= 20) == (i < 20));
}

// While there is one seeder, all rare chunks are equal. With more, the early ones are preferred.
void
TestSequential::test_rare_chunk_seeders() {
  TestDownload download(1000);
  auto*        seeder = download.add_seeder();

  auto average_index = [&] {
      double sum = 0;

      for (int i = 0; i < 1000; ++i)
        sum += download.selector.find_sequential(&seeder->chunks, true).index;

      return sum / 1000;
    };

  // The averages of a uniform random number, its square and its cube.
  CPPUNIT_ASSERT_DOUBLES_EQUAL(500, average_index(), 50);

  download.add_seeder();
  CPPUNIT_ASSERT_DOUBLES_EQUAL(333, average_index(), 50);

  for (int i = 0; i < 3; ++i) {
    download.add_seeder();
    CPPUNIT_ASSERT_DOUBLES_EQUAL(250, average_index(), 50);
  }
}

void
TestSequential::test_started_chunk() {
  TestDownload download(10);

  auto* peer   = download.add_peer({0, 1, 2});
  auto* seeder = download.add_seeder();

  CPPUNIT_ASSERT((peer->request(1) == block_list{0}));
  CPPUNIT_ASSERT((seeder->request(1) == block_list{1}));
  CPPUNIT_ASSERT((seeder->request(1) == block_list{2}));
  CPPUNIT_ASSERT((peer->request(1) == block_list{3}));
}

void
TestSequential::test_lost_peer() {
  TestDownload download(10);

  auto* peer   = download.add_peer({0, 1, 2});
  auto* seeder = download.add_seeder();

  CPPUNIT_ASSERT((peer->request(3) == block_list{0, 1, 2}));
  CPPUNIT_ASSERT((seeder->request(3) == block_list{3, 4, 5}));

  peer->receive(0);
  peer->requests.clear();

  CPPUNIT_ASSERT((seeder->request(3) == block_list{1, 2, 6}));
}

void
TestSequential::test_failed_chunk() {
  TestDownload download(10);

  auto* bad  = download.add_seeder();
  auto* good = download.add_seeder();

  CPPUNIT_ASSERT((bad->request(4) == block_list{0, 1, 2, 3}));

  download.delegator.transfer_list()->slot_completed() = [&](auto index) { download.started_chunk(index)->do_all_failed(); };
  bad->receive(0);
  bad->receive(1);

  // Try with another peer, right away.
  CPPUNIT_ASSERT((bad->request(1) == block_list{4}));
  CPPUNIT_ASSERT((good->request(3) == block_list{0, 1, 5}));
}

// The requests of a peer that sends nothing are given to others after ten seconds.
void
TestSequential::test_silent_peer() {
  TestDownload download(10);

  auto* silent = download.add_seeder();
  auto* seeder = download.add_seeder();

  CPPUNIT_ASSERT((silent->request(2) == block_list{0, 1}));

  advance_time(9s);
  CPPUNIT_ASSERT((seeder->request(1) == block_list{2}));

  advance_time(1s);
  CPPUNIT_ASSERT(silent->requests.stalled_size() == 2);
  CPPUNIT_ASSERT((silent->request(1) == block_list{3}));
  CPPUNIT_ASSERT((seeder->request(3) == block_list{0, 1, 4}));

  // It can still answer.
  silent->requests.downloading(torrent::Piece(0, 0, block_size));
  CPPUNIT_ASSERT(silent->requests.transfer()->is_leader());
}

void
TestSequential::test_slow_peer() {
  TestDownload download(10);

  auto* slow   = download.add_seeder();
  auto* seeder = download.add_seeder();

  CPPUNIT_ASSERT((slow->request(2) == block_list{0, 1}));

  // A single block takes longer than ten seconds, but data keeps coming.
  for (int i = 0; i < 20; i++) {
    slow->chunks.download_throttle()->rate()->insert(1 << 10);
    advance_time(1s);
  }

  CPPUNIT_ASSERT(slow->requests.stalled_empty());
  CPPUNIT_ASSERT((seeder->request(2) == block_list{2, 3}));

  // Now it stops sending.
  advance_time(9s);
  CPPUNIT_ASSERT(slow->requests.stalled_empty());

  advance_time(2s);
  CPPUNIT_ASSERT(slow->requests.stalled_size() == 2);
  CPPUNIT_ASSERT((seeder->request(1) == block_list{0}));

  // Rarest first leaves this to the keepalive timer.
  download.delegator.set_sequential(false);
  CPPUNIT_ASSERT(slow->request(1).size() == 1);

  advance_time(60s);
  CPPUNIT_ASSERT(slow->requests.stalled_size() == 2);
}

// Slow peers have at most about five seconds of requests queued, fast peers as many as otherwise.
void
TestSequential::test_pipe_size() {
  TestDownload download(10);

  auto* peer = download.add_seeder();
  auto  size = [&](bool sequential, uint32_t rate) {
      download.delegator.set_sequential(sequential);
      return peer->requests.calculate_pipe_size(rate << 10, 500);
    };

  CPPUNIT_ASSERT(size(false, 0) == 2 && size(true, 0) == 2);
  CPPUNIT_ASSERT(size(false, 15) == 17 && size(true, 15) == 7);
  CPPUNIT_ASSERT(size(false, 60) == 30 && size(true, 60) == 22);

  for (uint32_t rate : {120, 200, 1000, 10000})
    CPPUNIT_ASSERT(size(false, rate) == size(true, rate));

  // The endgame has an even shorter queue.
  download.delegator.set_aggressive(true);
  CPPUNIT_ASSERT(size(false, 60) == 8 && size(true, 60) == 8);
}

void
TestSequential::test_toggle() {
  TestDownload download(100);

  auto* seeder = download.add_seeder();
  auto* peer   = download.add_peer({0, 1});

  uint32_t finds{};
  auto     find = download.delegator.slot_chunk_find();

  download.delegator.slot_chunk_find() = [&](auto pc) { finds++; return find(pc); };

  download.delegator.set_sequential(false);
  auto blocks = seeder->request(20);
  CPPUNIT_ASSERT(blocks.size() == 20 && finds == 10);

  // Starts from the front, not from where rarest first had got to.
  download.delegator.set_sequential(true);

  for (uint32_t block = 0, count = 0; count < 20; ++block) {
    if (std::find(blocks.begin(), blocks.end(), block) != blocks.end())
      continue;

    CPPUNIT_ASSERT((seeder->request(1) == block_list{block}));
    count++;
  }

  CPPUNIT_ASSERT(finds == 10);

  peer->requests.clear();
  download.delegator.set_sequential(false);
  CPPUNIT_ASSERT(seeder->request(2).size() == 2 && finds == 11);
}
