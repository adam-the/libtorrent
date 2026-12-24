#include "config.h"

#include "download/chunk_selector.h"

#include <algorithm>
#include <cstdlib>

#include "download/chunk_statistics.h"
#include "protocol/peer_chunks.h"
#include "torrent/exceptions.h"

namespace torrent {

// Consider making statistics a part of selector.
void
ChunkSelector::initialize(ChunkStatistics* cs) {
  m_high_selection_balance = 0;
  m_statistics = cs;

  Bitfield* completed = m_data->mutable_completed_bitfield();
  Bitfield* untouched = m_data->mutable_untouched_bitfield();

  untouched->set_size_bits(completed->size_bits());
  untouched->allocate();
  std::transform(completed->begin(), completed->end(), untouched->begin(), [](const Bitfield::value_type& v) { return ~v; });
  untouched->update();

  m_queue.enable(32);
}

void
ChunkSelector::cleanup() {
  m_data->mutable_untouched_bitfield()->clear();
  m_statistics = NULL;
}

// Consider if ChunksSelector::not_using_index(...) needs to be
// modified.
void
ChunkSelector::update_priorities() {
  m_high_selection_balance = 0;
}

ChunkSelector::find_result
ChunkSelector::find(PeerChunks* pc) {
  if (empty())
    return {invalid_chunk, false};

  // Randomize position to prevent inefficient distribution with a
  // slow seed and fast peers all arriving at the same position.
  uint32_t position = random() % size();

  auto search_priority = [&](bool high) {
    const auto* ranges = high ? m_data->high_priority() : m_data->normal_priority();

    m_queue.clear();

    if (search_linear(pc->bitfield(), &m_queue, ranges, high, position, size()))
      search_linear(pc->bitfield(), &m_queue, ranges, high, 0, position);

    return m_queue.prepare_pop();
  };

  bool try_high = m_high_selection_balance < 3;

  if (!search_priority(try_high) && !search_priority(!try_high))
    return {invalid_chunk, false};

  auto entry = m_queue.pop_random();

  if (!m_data->untouched_bitfield()->get(entry.index))
    throw internal_error("ChunkSelector::find(...) bad index.");

  m_high_selection_balance += entry.high_priority ? 1 : -3;

  return {entry.index, entry.high_priority};
}

ChunkSelector::find_result
ChunkSelector::find_wanted(uint32_t index) const {
  if (!m_data->untouched_bitfield()->get(index))
    return {invalid_chunk, false};

  if (m_data->high_priority()->has(index))
    return {index, true};

  if (m_data->normal_priority()->has(index))
    return {index, false};

  return {invalid_chunk, false};
}

void
ChunkSelector::using_index(uint32_t index) {
  if (index >= size())
    throw internal_error("ChunkSelector::select_index(...) index out of range.");

  if (!m_data->untouched_bitfield()->get(index))
    throw internal_error("ChunkSelector::select_index(...) index already set.");

  m_data->mutable_untouched_bitfield()->unset(index);
}

void
ChunkSelector::not_using_index(uint32_t index) {
  if (index >= size())
    throw internal_error("ChunkSelector::deselect_index(...) index out of range.");

  if (m_data->untouched_bitfield()->get(index))
    throw internal_error("ChunkSelector::deselect_index(...) index already unset.");

  m_data->mutable_untouched_bitfield()->set(index);
}

bool
ChunkSelector::received_have_chunk(uint32_t index) {
  return find_wanted(index).index != invalid_chunk;
}

bool
ChunkSelector::search_linear(const Bitfield* bf, utils::PartialQueue* pq, const DownloadData::priority_ranges* ranges, bool high_priority, uint32_t first, uint32_t last) {
  auto itr = ranges->find(first);

  while (itr != ranges->end() && itr->first < last) {

    if (!search_linear_range(bf, pq, high_priority, std::max(first, itr->first), std::min(last, itr->second)))
      return false;

    ++itr;
  }

  return true;
}

// Could propably add another argument for max seen or something, this
// would be used to find better chunks to request.
inline bool
ChunkSelector::search_linear_range(const Bitfield* bf, utils::PartialQueue* pq, bool high_priority, uint32_t first, uint32_t last) {
  if (first >= last || last > size())
    throw internal_error("ChunkSelector::search_linear_range(...) received an invalid range.");

  auto local  = m_data->untouched_bitfield()->begin() + first / 8;
  auto source = bf->begin() + first / 8;

  // Unset any bits before 'first'.
  Bitfield::value_type wanted = (*source & *local) & Bitfield::mask_from(first % 8);

  while (m_data->untouched_bitfield()->position(local + 1) < last) {
    if (wanted && !search_linear_byte(pq, high_priority, m_data->untouched_bitfield()->position(local), wanted))
      return false;

    wanted = (*++source & *++local);
  }

  // Unset any bits from 'last'.
  wanted &= Bitfield::mask_before(last - m_data->untouched_bitfield()->position(local));

  if (wanted)
    return search_linear_byte(pq, high_priority, m_data->untouched_bitfield()->position(local), wanted);
  else
    return true;
}

// Take pointer to partial_queue
inline bool
ChunkSelector::search_linear_byte(utils::PartialQueue* pq, bool high_priority, uint32_t index, Bitfield::value_type wanted) {
  for (int i = 0; i < 8; ++i) {
    if (!(wanted & Bitfield::mask_at(i)))
      continue;

    if (!pq->insert(m_statistics->rarity(index + i), index + i, high_priority) && pq->is_full())
      return false;
  }

  return true;
}

} // namespace torrent
