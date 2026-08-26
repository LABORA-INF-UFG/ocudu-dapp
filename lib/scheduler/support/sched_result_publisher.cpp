// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#include "sched_result_publisher.h"
#include "../support/bwp_helpers.h"
#include "ocudu/adt/span.h"
#include "ocudu/ran/resource_allocation/rb_interval.h"
#include "ocudu/scheduler/result/resource_block_group.h"
#include "ocudu/scheduler/result/sched_result.h"
#include "ocudu/support/error_handling.h"
#include <cstring>
#include <vector>

#ifdef OCUDU_ENABLE_SCHED_VISUALIZATION
#include <zmq.h>
#endif

using namespace ocudu;

namespace {

/// Packs a uint32 value into the bit pattern of a float, so it can be decoded from numpy as uint32 in Python.
float pack_u32(uint32_t value)
{
  float out;
  std::memcpy(&out, &value, sizeof(value));
  return out;
}

} // namespace

namespace ocudu::detail {

/// ZeroMQ PUSH backend, mirroring the backend of the PHY tap plugin example.
class zmq_push_backend
{
public:
  explicit zmq_push_backend(const std::string& address_)
  {
#ifdef OCUDU_ENABLE_SCHED_VISUALIZATION
    context = ::zmq_ctx_new();
    report_fatal_error_if_not(context != nullptr, "Failed to create ZMQ context: {}", ::zmq_strerror(::zmq_errno()));

    socket = ::zmq_socket(context, ZMQ_PUSH);
    report_fatal_error_if_not(socket != nullptr, "Failed to create ZMQ socket: {}", ::zmq_strerror(::zmq_errno()));

    int send_timeout = 0;
    report_fatal_error_if_not(::zmq_setsockopt(socket, ZMQ_SNDTIMEO, &send_timeout, sizeof(send_timeout)) == 0,
                              "Failed to configure socket: {}",
                              ::zmq_strerror(::zmq_errno()));

    report_fatal_error_if_not(
        ::zmq_bind(socket, address_.c_str()) == 0, "Failed to bind socket: {}", ::zmq_strerror(::zmq_errno()));
    address = address_;
#else
    report_fatal_error("ZeroMQ support not compiled in.");
#endif
  }

  ~zmq_push_backend()
  {
#ifdef OCUDU_ENABLE_SCHED_VISUALIZATION
    if (socket != nullptr) {
      ::zmq_unbind(socket, address.c_str());
      ::zmq_close(socket);
    }
    if (context != nullptr) {
      ::zmq_ctx_destroy(context);
    }
#endif
  }

  void send_buffer(span<const float> buffer)
  {
#ifdef OCUDU_ENABLE_SCHED_VISUALIZATION
    if (socket != nullptr) {
      ::zmq_send(socket, buffer.data(), sizeof(float) * buffer.size(), 0);
    }
#endif
  }

private:
  std::string address;
  void*       context = nullptr;
  void*       socket  = nullptr;
};

} // namespace ocudu::detail

sched_result_publisher::sched_result_publisher(std::string zmq_address_, pci_t pci_, unsigned nof_crbs_) :
  pci(pci_), nof_crbs(nof_crbs_)
{
  if (not zmq_address_.empty()) {
#ifdef OCUDU_ENABLE_SCHED_VISUALIZATION
    backend = std::make_unique<detail::zmq_push_backend>(zmq_address_);
#else
    report_fatal_error("A ZeroMQ address for the scheduler visualizer was provided, but the build does not have "
                       "ZeroMQ support enabled.");
#endif
  }
}

sched_result_publisher::~sched_result_publisher() = default;

namespace {

/// Returns the CRB interval used by a PDSCH/PUSCH grant, approximating the allocation to its contiguous range.
///
/// \remark For allocation type 1 (the default), the VRB range maps linearly to the PRB range (non-interleaved
/// mapping). For allocation type 0, the range is computed from the first and last set PRB of the RBG bitmap.
crb_interval grant_crb_interval(const vrb_alloc& rbs, const bwp_configuration& bwp_cfg)
{
  if (rbs.is_type1()) {
    const vrb_interval& vrbs = rbs.type1();
    return {prb_to_crb(bwp_cfg, vrbs.start()), prb_to_crb(bwp_cfg, vrbs.stop())};
  }
  const prb_bitmap prbs =
      convert_rbgs_to_prbs(rbs.type0(), {0, bwp_cfg.crbs.length()}, get_nominal_rbg_size(bwp_cfg.crbs.length(), true));
  const int first_prb = prbs.find_lowest();
  const int last_prb  = prbs.find_highest();
  if (first_prb < 0 or last_prb < 0) {
    return {};
  }
  return {prb_to_crb(bwp_cfg, static_cast<unsigned>(first_prb)),
          prb_to_crb(bwp_cfg, static_cast<unsigned>(last_prb) + 1)};
}

/// Appends an allocation record to the message.
void add_alloc(std::vector<float>& msg, unsigned type, rnti_t rnti, crb_interval crbs, ofdm_symbol_range symbols)
{
  msg.emplace_back(pack_u32(type));
  msg.emplace_back(pack_u32(to_value(rnti)));
  msg.emplace_back(pack_u32(crbs.start()));
  msg.emplace_back(pack_u32(crbs.length()));
  msg.emplace_back(pack_u32(symbols.start()));
  msg.emplace_back(pack_u32(symbols.length()));
}

} // namespace

void sched_result_publisher::publish(slot_point sl, const sched_result& res, const crb_bitmap& blocked_crbs)
{
  if (not is_enabled()) {
    return;
  }

  std::vector<float> msg;
  msg.reserve(64);

  // Header.
  msg.emplace_back(pack_u32(sl.sfn()));
  msg.emplace_back(pack_u32(sl.slot_index()));
  msg.emplace_back(pack_u32(pci));
  msg.emplace_back(pack_u32(nof_crbs));

  // Blocked CRB intervals.
  std::vector<crb_interval> blocked_intervals;
  for_each_interval(blocked_crbs, 0, blocked_crbs.size(), [&](size_t start, size_t stop) {
    blocked_intervals.emplace_back(crb_interval{static_cast<unsigned>(start), static_cast<unsigned>(stop)});
  });
  msg.emplace_back(pack_u32(blocked_intervals.size()));
  for (const crb_interval& blocked : blocked_intervals) {
    msg.emplace_back(pack_u32(blocked.start()));
    msg.emplace_back(pack_u32(blocked.stop()));
  }

  // Counts of channels whose exact placement is not published.
  msg.emplace_back(pack_u32(res.dl.dl_pdcchs.size()));
  msg.emplace_back(pack_u32(res.dl.ul_pdcchs.size()));
  msg.emplace_back(pack_u32(res.ul.prachs.size()));
  msg.emplace_back(pack_u32(res.ul.srss.size()));

  // Allocations.
  std::vector<float> allocs;
  allocs.reserve(32 * 6);

  // SSB (already in CRBs).
  for (const ssb_information& ssb : res.dl.bc.ssb_info) {
    add_alloc(allocs, 3, rnti_t::INVALID_RNTI, ssb.crbs, ssb.symbols);
  }

  // Broadcast SIBs.
  for (const sib_information& sib : res.dl.bc.sibs) {
    add_alloc(allocs,
              4,
              sib.pdsch_cfg.rnti,
              grant_crb_interval(sib.pdsch_cfg.rbs, *sib.pdsch_cfg.bwp_cfg),
              sib.pdsch_cfg.symbols);
  }

  // RARs.
  for (const rar_information& rar : res.dl.rar_grants) {
    add_alloc(allocs,
              5,
              rar.pdsch_cfg.rnti,
              grant_crb_interval(rar.pdsch_cfg.rbs, *rar.pdsch_cfg.bwp_cfg),
              rar.pdsch_cfg.symbols);
  }

  // Paging.
  for (const dl_paging_allocation& paging : res.dl.paging_grants) {
    add_alloc(allocs,
              6,
              paging.pdsch_cfg.rnti,
              grant_crb_interval(paging.pdsch_cfg.rbs, *paging.pdsch_cfg.bwp_cfg),
              paging.pdsch_cfg.symbols);
  }

  // Dedicated PDSCH grants.
  for (const dl_msg_alloc& grant : res.dl.ue_grants) {
    add_alloc(allocs,
              0,
              grant.pdsch_cfg.rnti,
              grant_crb_interval(grant.pdsch_cfg.rbs, *grant.pdsch_cfg.bwp_cfg),
              grant.pdsch_cfg.symbols);
  }

  // PUSCH grants.
  for (const ul_sched_info& pusch : res.ul.puschs) {
    add_alloc(allocs,
              1,
              pusch.pusch_cfg.rnti,
              grant_crb_interval(pusch.pusch_cfg.rbs, *pusch.pusch_cfg.bwp_cfg),
              pusch.pusch_cfg.symbols);
  }

  // PUCCH grants.
  for (const pucch_info& pucch : res.ul.pucchs.unsorted()) {
    add_alloc(allocs, 2, pucch.crnti, prb_to_crb(*pucch.bwp_cfg, pucch.grant_prbs()), pucch.res->syms);
  }

  msg.emplace_back(pack_u32(allocs.size() / 6));
  msg.insert(msg.end(), allocs.begin(), allocs.end());

  backend->send_buffer(msg);
}
