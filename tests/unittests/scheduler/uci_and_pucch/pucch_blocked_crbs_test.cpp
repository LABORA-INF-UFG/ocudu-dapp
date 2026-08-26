// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "pucch_alloc_base_tester.h"
#include "uci_test_utils.h"
#include "ocudu/ran/resource_allocation/rb_interval.h"
#include <gtest/gtest.h>

using namespace ocudu;

/// \file
/// \brief Verifies that the PUCCH allocator respects blocked CRBs: allocations are gracefully skipped when the
/// PUCCH resources fall in the blocked region, and PUCCHs are never placed on blocked CRBs.

namespace {

class pucch_blocked_crbs_test : public ::testing::Test, public pucch_allocator_base_test
{
public:
  pucch_blocked_crbs_test() : pucch_allocator_base_test(test_bench_params{.pucch_res_common = 11U, .n_cces = 1U}) {}

protected:
  /// Returns the absolute CRB interval of the SR resource of the main UE.
  crb_interval sr_resource_crbs() const
  {
    const auto&              cell_resources = t_bench.cell_cfg.bwp_res[to_bwp_id(0)].ul().pucch;
    const auto&              res_params     = t_bench.params.pucch_ded_params;
    const pucch_resource&    sr_res         = cell_resources.get_ded(res_params.sr_res_id(pucch_sr_resource_id(0)));
    const bwp_configuration& bwp            = t_bench.cell_cfg.params.ul_cfg_common.init_ul_bwp.generic_params;
    return prb_to_crb(bwp, sr_res.prbs());
  }

  /// Blocks the given absolute CRB interval in the resource grid and re-applies it to the target slot grid.
  void block_crbs(crb_interval crbs)
  {
    t_bench.res_grid.blocked_crbs.resize(crbs.stop());
    t_bench.res_grid.blocked_crbs.fill(crbs.start(), crbs.stop());

    // Re-apply the blocked CRBs to the UL grid of the slot used by the PUCCH allocation helpers.
    cell_slot_resource_allocator& slot_alloc = t_bench.res_grid[t_bench.k0 + default_k1];
    slot_alloc.slot_indication(slot_alloc.slot);
  }
};

} // namespace

TEST_F(pucch_blocked_crbs_test, sr_pucch_is_gracefully_skipped_when_sr_crbs_are_blocked)
{
  // Block the exact CRBs of the UE's SR resource.
  const crb_interval sr_crbs = sr_resource_crbs();
  ASSERT_FALSE(sr_crbs.empty());
  block_crbs(sr_crbs);

  // The SR PUCCH allocation must fail gracefully (no crash/assert) because the resource falls in the blocked region.
  ASSERT_FALSE(alloc_sr_opportunity(t_bench.get_main_ue()));
}

TEST_F(pucch_blocked_crbs_test, sr_pucch_is_allocated_when_blocked_region_is_away_from_sr_resources)
{
  // Block a band that does not overlap the SR resource.
  const bwp_configuration& bwp     = t_bench.cell_cfg.params.ul_cfg_common.init_ul_bwp.generic_params;
  const crb_interval       sr_crbs = sr_resource_crbs();
  const unsigned           mid     = bwp.crbs.start() + bwp.crbs.length() / 2;
  crb_interval             blocked{mid, mid + 4};
  if (blocked.overlaps(sr_crbs)) {
    blocked = {sr_crbs.stop(), sr_crbs.stop() + 4};
  }
  ASSERT_FALSE(blocked.overlaps(sr_crbs));
  block_crbs(blocked);

  // The SR PUCCH allocation must succeed and its resource must not overlap the blocked CRBs.
  ASSERT_TRUE(alloc_sr_opportunity(t_bench.get_main_ue()));

  bool sr_found = false;
  for (const pucch_info& pucch : default_slot_grid.result.ul.pucchs.unsorted()) {
    if (pucch.crnti == t_bench.get_main_ue().crnti) {
      const crb_interval pucch_crbs = prb_to_crb(*pucch.bwp_cfg, pucch.grant_prbs());
      ASSERT_FALSE(pucch_crbs.overlaps(blocked))
          << fmt::format("PUCCH (rnti={}) allocated on a blocked CRB", to_value(pucch.crnti));
      sr_found = true;
    }
  }
  ASSERT_TRUE(sr_found) << "No PUCCH was allocated for the UE";
}
