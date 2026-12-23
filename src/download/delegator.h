#ifndef LIBTORRENT_DELEGATOR_H
#define LIBTORRENT_DELEGATOR_H

#include <functional>
#include <optional>
#include <string>
#include <vector>

#include "download/chunk_selector.h"
#include "torrent/data/transfer_list.h"
#include "utils/partial_queue.h"

namespace torrent {

class Block;
class BlockList;
class BlockTransfer;
class Piece;
class PeerChunks;
class PeerInfo;

class Delegator {
public:
  using slot_peer_chunk = std::function<ChunkSelector::find_result(PeerChunks*)>;
  using slot_next_chunk = std::function<ChunkSelector::find_result(PeerChunks*, ChunkSelector::find_result)>;
  using slot_size       = std::function<uint32_t(uint32_t)>;

  static constexpr unsigned int block_size = 1 << 14;

  TransferList*       transfer_list()                     { return &m_transfers; }
  const TransferList* transfer_list() const               { return &m_transfers; }

  std::vector<BlockTransfer*> delegate(PeerChunks* peerChunks, std::optional<uint32_t> affinity, uint32_t maxPieces);

  bool               get_aggressive() const               { return m_aggressive; }
  void               set_aggressive(bool a)               { m_aggressive = a; }

  // Download chunks in order, except where the swarm is short of others.
  bool               is_sequential() const                { return m_sequential; }
  void               set_sequential(bool s)               { m_sequential = s; }

  slot_peer_chunk&   slot_chunk_find()                    { return m_slot_chunk_find; }
  slot_peer_chunk&   slot_chunk_find_sequential()         { return m_slot_chunk_find_sequential; }
  slot_next_chunk&   slot_chunk_find_missing()            { return m_slot_chunk_find_missing; }
  slot_size&         slot_chunk_size()                    { return m_slot_chunk_size; }

private:
  static void        delegate_from_blocklist(std::vector<BlockTransfer*> &transfers, uint32_t maxPieces, BlockList* c, PeerInfo* peerInfo);
  void               delegate_new_chunks(std::vector<BlockTransfer*> &transfers, uint32_t maxPieces, PeerChunks* pc);
  void               delegate_first_chunks(std::vector<BlockTransfer*> &transfers, uint32_t maxPieces, PeerChunks* pc);

  TransferList       m_transfers;

  bool               m_aggressive{false};
  bool               m_sequential{false};

  // Propably should add a m_slotChunkStart thing, which will take
  // care of enabling etc, and will be possible to listen to.
  slot_peer_chunk    m_slot_chunk_find;
  slot_peer_chunk    m_slot_chunk_find_sequential;
  slot_next_chunk    m_slot_chunk_find_missing;
  slot_size          m_slot_chunk_size;
};

} // namespace torrent

#endif
