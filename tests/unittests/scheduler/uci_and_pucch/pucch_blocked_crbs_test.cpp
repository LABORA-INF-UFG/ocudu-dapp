// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI
// Portions of this file may implement 3GPP specifications, which may be subject to additional licensing requirements.

#include "pucch_alloc_base_tester.h"
#include "uci_test_utils.h"
#include "ocudu/ran/resource_allocation/rb_interval.h"
#include <gtest/gtest.h>

using namespace ocudu;

/// \file
/// \brief Verifies that the PUCCH allocator is not disrupted by the blocked-CRB feature: blocked CRBs only prevent
/// UE-dedicated data (PDSCH/PUSCH) allocations; control channels (PUCCH included) keep working so that the UE stays
/// operational.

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
    const pucch_resource&    sr_res = cell_resources.get_ded(res_params.sr_res_id(pucch_sr_resource_id(0)));
    const bwp_configuration& bwp    = t_bench.cell_cfg.params.ul_cfg_common.init_ul_bwp.generic_params;
    return prb_to_crb(bwp, sr_res.prbs());
  }

  /// Sets the blocked-CRB bitmap in the resource allocator.
  void set_blocked_crbs(crb_interval crbs)
  {
    t_bench.res_grid.blocked_crbs.resize(crbs.stop());
    t_bench.res_grid.blocked_crbs.fill(crbs.start(), crbs.stop());
  }
};

} // namespace

TEST_F(pucch_blocked_crbs_test, sr_pucch_is_not_disrupted_by_blocked_crbs)
{
  // Block the exact CRBs of the UE's SR resource. Control channels (PUCCH) are not subject to the data-only blocked
  // CRBs, so the SR PUCCH must still be allocated and functional.
  const crb_interval sr_crbs = sr_resource_crbs();
  ASSERT_FALSE(sr_crbs.empty());
  set_blocked_crbs(sr_crbs);

  ASSERT_TRUE(alloc_sr_opportunity(t_bench.get_main_ue()));
  ASSERT_EQ(1U, default_slot_grid.result.ul.pucchs.size());
}

TEST_F(pucch_blocked_crbs_test, sr_pucch_is_allocated_with_blocked_region_active)
{
  // Block a band away from the SR resource; the SR PUCCH allocation must succeed.
  const bwp_configuration& bwp     = t_bench.cell_cfg.params.ul_cfg_common.init_ul_bwp.generic_params;
  const crb_interval       sr_crbs = sr_resource_crbs();
  const unsigned           mid     = bwp.crbs.start() + bwp.crbs.length() / 2;
  crb_interval             blocked{mid, mid + 4};
  if (blocked.overlaps(sr_crbs)) {
    blocked = {sr_crbs.stop(), sr_crbs.stop() + 4};
  }
  ASSERT_FALSE(blocked.overlaps(sr_crbs));
  set_blocked_crbs(blocked);

  ASSERT_TRUE(alloc_sr_opportunity(t_bench.get_main_ue()));

  // The SR PUCCH must be present in the result.
  bool sr_found = false;
  for (const pucch_info& pucch : default_slot_grid.result.ul.pucchs.unsorted()) {
    if (pucch.crnti == t_bench.get_main_ue().crnti) {
      sr_found = true;
      break;
    }
  }
  ASSERT_TRUE(sr_found) << "No PUCCH was allocated for the UE";
}
