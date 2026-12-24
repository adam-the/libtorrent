#include "config.h"

#include "test/download/test_chunk_selector.h"

#include <array>

#include "download/chunk_selector.h"
#include "download/chunk_statistics.h"
#include "protocol/peer_chunks.h"

CPPUNIT_TEST_SUITE_REGISTRATION(test_chunk_selector);

namespace {

constexpr uint32_t num_chunks = 100;

class test_data : public torrent::DownloadData {
public:
  using torrent::DownloadData::mutable_completed_bitfield;
  using torrent::DownloadData::mutable_normal_priority;
};

// Connected to a seeder and to a peer without any chunks.
struct test_download {
  test_download();

  uint32_t find() { return selector.find(&seeder).index; }

  test_data                data;
  torrent::ChunkStatistics statistics;
  torrent::ChunkSelector   selector{&data};
  torrent::PeerChunks      seeder;
  torrent::PeerChunks      peer;
};

test_download::test_download() {
  for (auto* bitfield : {data.mutable_completed_bitfield(), seeder.bitfield(), peer.bitfield()}) {
    bitfield->set_size_bits(num_chunks);
    bitfield->allocate();
    bitfield->unset_all();
  }

  seeder.bitfield()->set_all();
  data.mutable_normal_priority()->insert(0, num_chunks);

  statistics.initialize(num_chunks);
  statistics.received_connect(&seeder);
  statistics.received_connect(&peer);

  selector.initialize(&statistics);
  selector.update_priorities();
}

} // namespace

void
test_chunk_selector::test_rarity_changes() {
  test_download download;

  uint32_t first = download.find();
  uint32_t rare  = (first + 50) % num_chunks;

  download.selector.using_index(first);

  for (uint32_t index = 0; index != num_chunks; ++index) {
    if (index != rare)
      download.statistics.received_have_chunk(&download.peer, index, 1 << 14);
  }

  CPPUNIT_ASSERT(download.find() == rare);
}

void
test_chunk_selector::test_equally_rare() {
  test_download                    download;
  std::array<uint32_t, num_chunks> found{};

  for (uint32_t index = 0; index != num_chunks; ++index) {
    if (index != 10 && index != 11 && index != 90)
      download.statistics.received_have_chunk(&download.peer, index, 1 << 14);
  }

  for (int i = 0; i != 3000; ++i)
    found[download.find()]++;

  CPPUNIT_ASSERT(found[10] > 800 && found[11] > 800 && found[90] > 800);
}

void
test_chunk_selector::test_none_left() {
  test_download download;

  for (uint32_t i = 0; i != num_chunks; ++i)
    download.selector.using_index(download.find());

  CPPUNIT_ASSERT(download.find() == torrent::ChunkSelector::invalid_chunk);

  download.selector.not_using_index(5);

  CPPUNIT_ASSERT(download.find() == 5);
}
