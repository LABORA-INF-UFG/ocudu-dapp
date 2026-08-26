// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#pragma once

#include "ocudu/ran/pci.h"
#include "ocudu/ran/resource_allocation/rb_bitmap.h"
#include "ocudu/ran/slot_point.h"
#include <memory>
#include <string>

namespace ocudu {

struct sched_result;

namespace detail {
class zmq_push_backend;
}

/// \brief Publishes the per-slot scheduling decisions (plus the blocked CRBs) over ZeroMQ.
///
/// This is a visualization/testing aid for the blocked-CRB feature. When enabled (see
/// \c OCUDU_SCHED_VISUALIZER_ZMQ), each scheduled slot is serialized into a compact message and pushed to a ZeroMQ
/// PULL subscriber, which renders the time-frequency grid (see \c phy_tap_plugin_example/zmq_sched_grid_visualizer.py).
///
/// Message format (all integers packed as uint32 stored in the bit pattern of a float):
/// \code
/// [frame, slot, pci, nof_crbs,
///  nof_blocked_intervals, (blocked_start, blocked_stop) x N,
///  nof_pdcch_dl, nof_pdcch_ul, nof_prach, nof_srs,
///  nof_allocs,
///  (type, rnti, crb_start, crb_len, sym_start, sym_len) x M]
/// \endcode
///
/// Allocation types: 0=PDSCH, 1=PUSCH, 2=PUCCH, 3=SSB, 4=SIB, 5=RAR, 6=PAGING.
class sched_result_publisher
{
public:
  /// \brief Constructs a publisher.
  ///
  /// \param zmq_address_ ZMQ bind address (e.g. "tcp://*:5557"). If empty, the publisher is a no-op.
  /// \param pci_         PCI of the cell.
  /// \param nof_crbs_    Number of CRBs of the cell carrier.
  sched_result_publisher(std::string zmq_address_, pci_t pci_, unsigned nof_crbs_);

  ~sched_result_publisher();

  sched_result_publisher(const sched_result_publisher&)                = delete;
  sched_result_publisher& operator=(const sched_result_publisher&)     = delete;
  sched_result_publisher(sched_result_publisher&&) noexcept            = default;
  sched_result_publisher& operator=(sched_result_publisher&&) noexcept = default;

  /// \brief Serializes and publishes the scheduling result of a slot.
  ///
  /// \param sl            The slot that was scheduled.
  /// \param res           The scheduling result.
  /// \param blocked_crbs  The blocked CRB bitmap applied to this slot.
  void publish(slot_point sl, const sched_result& res, const crb_bitmap& blocked_crbs);

  /// Whether the publisher is active (a valid ZMQ address was provided).
  bool is_enabled() const { return backend != nullptr; }

private:
  /// ZMQ PUSH backend (null when no address is configured or ZMQ is unavailable).
  std::unique_ptr<detail::zmq_push_backend> backend;
  /// PCI of the cell.
  pci_t pci;
  /// Number of CRBs of the cell carrier.
  unsigned nof_crbs;
};

} // namespace ocudu
