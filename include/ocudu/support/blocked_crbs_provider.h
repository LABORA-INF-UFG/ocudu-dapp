// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include "ocudu/adt/span.h"
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

namespace ocudu {

/// \brief Mutex-protected shared state holding the latest blocked CRBs reported by an external policy source (dApp).
///
/// This mirrors the role of OAI's global \c e3_sm_spectrum_control. The PHY tap plugin's ZMQ indication subscriber
/// thread writes the latest blocked PRB list into this provider, and the scheduler reads it at each slot boundary from
/// \c cell_resource_allocator::update_blocked_crbs(). The scheduling path only acquires the mutex briefly, so the
/// external writer never blocks the scheduler.
///
/// \note The dApp is expected to run with a sub-10 ms latency budget (indication to blocked-CRB application). If the
///       closed loop is measured to exceed this budget (e.g. due to ZMQ transport or averaging in the detector), a
///       follow-up task must address it. Deliberately not tackled in the first iteration.
class blocked_crbs_provider
{
public:
  /// \brief Stores the latest blocked PRB list received from the dApp.
  ///
  /// \param frame         Frame number the indication refers to (informational/logging only).
  /// \param slot          Slot number the indication refers to (informational/logging only).
  /// \param blocked_prbs  Blocked PRB indices, interpreted as CRB indices by the scheduler. An empty list clears the
  ///                      previously blocked CRBs.
  void set_blocked_crbs(uint32_t frame_, uint32_t slot_, span<const uint16_t> blocked_prbs_)
  {
    std::lock_guard<std::mutex> lock(mutex);
    this->frame  = frame_;
    this->slot   = slot_;
    blocked_prbs = std::vector<uint16_t>(blocked_prbs_.begin(), blocked_prbs_.end());
    has_data     = true;
  }

  /// \brief Returns a copy of the latest blocked PRB list, if an indication has been received.
  std::optional<std::vector<uint16_t>> latest_blocked_prbs() const
  {
    std::lock_guard<std::mutex> lock(mutex);
    if (not has_data) {
      return std::nullopt;
    }
    return blocked_prbs;
  }

  /// Last frame reported by the dApp (informational).
  uint32_t last_frame() const
  {
    std::lock_guard<std::mutex> lock(mutex);
    return frame;
  }

  /// Last slot reported by the dApp (informational).
  uint32_t last_slot() const
  {
    std::lock_guard<std::mutex> lock(mutex);
    return slot;
  }

private:
  /// Guards the shared state below.
  mutable std::mutex mutex;
  /// Latest blocked PRB list.
  std::vector<uint16_t> blocked_prbs;
  /// Frame of the latest indication.
  uint32_t frame = 0;
  /// Slot of the latest indication.
  uint32_t slot = 0;
  /// Whether an indication has been received at least once.
  bool has_data = false;
};

/// \brief Returns the process-wide blocked CRBs provider shared by the PHY tap plugin and the scheduler.
inline blocked_crbs_provider& get_blocked_crbs_provider()
{
  static blocked_crbs_provider provider;
  return provider;
}

} // namespace ocudu
