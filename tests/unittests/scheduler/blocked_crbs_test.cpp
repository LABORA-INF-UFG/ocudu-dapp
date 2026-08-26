// SPDX-FileCopyrightText: Copyright (C) 2021-2026 Software Radio Systems Limited
// SPDX-License-Identifier: BSD-3-Clause-Open-MPI

#include "test_utils/scheduler_test_simulator.h"
#include "tests/test_doubles/scheduler/cell_config_builder_profiles.h"
#include "tests/test_doubles/scheduler/scheduler_config_helper.h"
#include "ocudu/ran/resource_allocation/rb_interval.h"
#include "ocudu/scheduler/config/sched_cell_config_helpers.h"
#include "ocudu/scheduler/rrm/pucch_resource_manager.h"
#include <gtest/gtest.h>

using namespace ocudu;

/// \file
/// \brief Verifies that blocked CRBs (mocked through the scheduler expert configuration) are respected by every
/// allocation path and do not disrupt the operation of the scheduler (data channels, PUCCH and the fallback
/// scheduler).

namespace {

ocudulog::basic_levels sched_log_level = ocudulog::basic_levels::warning;

/// Returns true if the given CRB interval overlaps any of the blocked intervals.
bool overlaps_blocked(crb_interval crbs, span<const crb_interval> blocked)
{
  for (const crb_interval& b : blocked) {
    if (crbs.overlaps(b)) {
      return true;
    }
  }
  return false;
}

/// Converts a type-1 PDSCH/PUSCH grant to the absolute CRB interval it occupies.
crb_interval grant_to_crbs(const vrb_alloc& rbs, const bwp_configuration& bwp_cfg)
{
  if (not rbs.is_type1()) {
    return {};
  }
  return {bwp_cfg.crbs.start() + rbs.type1().start(), bwp_cfg.crbs.start() + rbs.type1().stop()};
}

/// Returns true if a PDSCH/PUSCH grant occupies any blocked CRB.
bool grant_in_blocked(const vrb_alloc& rbs, const bwp_configuration& bwp_cfg, span<const crb_interval> blocked)
{
  return overlaps_blocked(grant_to_crbs(rbs, bwp_cfg), blocked);
}

/// Returns true if a PUCCH grant occupies any blocked CRB.
bool pucch_in_blocked(const pucch_info& pucch, span<const crb_interval> blocked)
{
  return overlaps_blocked(prb_to_crb(*pucch.bwp_cfg, pucch.grant_prbs()), blocked);
}

class blocked_crbs_test_fixture : public scheduler_test_simulator
{
public:
  /// Default fixture: blocks the middle third of the band.
  blocked_crbs_test_fixture() : blocked_crbs_test_fixture(default_middle_third_block()) {}

  /// \param blocked_crbs_   CRB intervals to block in the scheduler expert configuration.
  /// \param starts_in_fallback_  Whether the UE should be created in fallback mode.
  /// \param warmup_         Number of slots to run after UE creation before the test body starts.
  blocked_crbs_test_fixture(const std::vector<crb_interval>& blocked_crbs_,
                            bool                             starts_in_fallback_ = false,
                            unsigned                         warmup_             = 40) :
    scheduler_test_simulator(scheduler_test_sim_config{.sched_cfg =
                                                           [&blocked_crbs_]() {
                                                             scheduler_expert_config cfg =
                                                                 config_helpers::make_default_scheduler_expert_config();
                                                             cfg.ue.blocked_crbs = blocked_crbs_;
                                                             return cfg;
                                                           }(),
                                                       .max_scs  = subcarrier_spacing::kHz30,
                                                       .auto_uci = true,
                                                       .auto_crc = true}),
    starts_in_fallback(starts_in_fallback_),
    warmup(warmup_),
    params(cell_config_builder_profiles::create(duplex_mode::FDD, frequency_range::FR1, bs_channel_bandwidth::MHz20))
  {
    this->logger.set_level(sched_log_level);

    // Add a cell with dedicated PUCCH resources generated at the BWP edges.
    auto cell_cfg_req = sched_config_helper::make_default_sched_cell_configuration_request(params);
    pucch_resource_builder_params pucch_basic_params{
        .res_set_size = 8, .nof_cell_res_set_configs = 2, .nof_cell_sr_resources = 16, .nof_cell_csi_resources = 16};
    auto& f1_params                           = pucch_basic_params.f0_or_f1_params.emplace<pucch_f1_params>();
    f1_params.nof_cyc_shifts                  = pucch_nof_cyclic_shifts::twelve;
    f1_params.occ_supported                   = true;
    cell_cfg_req.ran.init_bwp.pucch.resources = pucch_basic_params;
    add_cell(cell_cfg_req);

    pucch_cfg_builder.add_cell(to_du_cell_index(0), cell_cfg().params);

    add_ue(to_rnti(0x4601));

    for (unsigned i = 0; i != warmup; ++i) {
      run_slot_with_traffic();
    }
    ocudulog::flush();
  }

  /// Computes the absolute CRB interval of the middle third of the DL BWP of the default cell configuration.
  static std::vector<crb_interval> default_middle_third_block()
  {
    const cell_config_builder_params p =
        cell_config_builder_profiles::create(duplex_mode::FDD, frequency_range::FR1, bs_channel_bandwidth::MHz20);
    const auto         cell_req = sched_config_helper::make_default_sched_cell_configuration_request(p);
    const crb_interval bwp_crbs = cell_req.ran.dl_cfg_common.init_dl_bwp.generic_params.crbs;
    return {{bwp_crbs.start() + bwp_crbs.length() / 3, bwp_crbs.start() + 2 * bwp_crbs.length() / 3}};
  }

  /// Adds a UE with a DRB.
  void add_ue(rnti_t rnti)
  {
    auto ue_cfg = sched_config_helper::create_default_sched_ue_creation_request(cell_cfg(to_du_cell_index(0)).params,
                                                                                {LCID_MIN_DRB});
    ue_cfg.ue_index = to_du_ue_index((unsigned)rnti - 0x4601);
    ue_cfg.crnti    = rnti;
    if (starts_in_fallback) {
      // Keep the UE in fallback mode (like a UE awaiting contention resolution) so the fallback scheduler is used.
      ue_cfg.starts_in_fallback = true;
      ue_cfg.ul_ccch_slot_rx    = this->next_slot.without_hyper_sfn();
    }
    report_fatal_error_if_not(pucch_cfg_builder.alloc_resources(ue_cfg.cfg.cells.value()[0]),
                              "Failed to allocate PUCCH resources");
    scheduler_test_simulator::add_ue(ue_cfg, false);
  }

  /// Returns the blocked CRB intervals as configured in the scheduler.
  span<const crb_interval> blocked() const { return this->sched_cfg.ue.blocked_crbs; }

  /// Advances one slot keeping DL/UL traffic queued for the UE, so it keeps being scheduled.
  void run_slot_with_traffic()
  {
    const du_ue_index_t ue_idx = to_du_ue_index((unsigned)ue_rnti - 0x4601);
    push_dl_buffer_state(dl_buffer_state_indication_message{ue_idx, LCID_MIN_DRB, 100000, next_slot_rx()});
    push_bsr(ul_bsr_indication_message{to_du_cell_index(0),
                                       ue_idx,
                                       ue_rnti,
                                       bsr_format::LONG_BSR,
                                       ul_bsr_lcg_report_list{{uint_to_lcg_id(2), 100000}}});
    run_slot();
  }

  /// Runs \c nof_slots additional slots, verifying no allocation (PDSCH/PUSCH/PUCCH) overlaps the blocked CRBs.
  /// Returns the number of slots in which the UE was scheduled with DL data.
  unsigned run_and_check_allocations(unsigned nof_slots)
  {
    unsigned nof_scheduled = 0;
    for (unsigned i = 0; i != nof_slots; ++i) {
      run_slot_with_traffic();
      const sched_result& res = *last_sched_result();
      for (const dl_msg_alloc& grant : res.dl.ue_grants) {
        EXPECT_FALSE(grant_in_blocked(grant.pdsch_cfg.rbs, *grant.pdsch_cfg.bwp_cfg, blocked()))
            << fmt::format("PDSCH (rnti={}) allocated on a blocked CRB", to_value(grant.pdsch_cfg.rnti));
      }
      for (const ul_sched_info& pusch : res.ul.puschs) {
        EXPECT_FALSE(grant_in_blocked(pusch.pusch_cfg.rbs, *pusch.pusch_cfg.bwp_cfg, blocked()))
            << fmt::format("PUSCH (rnti={}) allocated on a blocked CRB", to_value(pusch.pusch_cfg.rnti));
      }
      for (const pucch_info& pucch : res.ul.pucchs.unsorted()) {
        EXPECT_FALSE(pucch_in_blocked(pucch, blocked()))
            << fmt::format("PUCCH (rnti={}) allocated on a blocked CRB", to_value(pucch.crnti));
      }
      if (find_ue_pdsch_with_lcid(to_rnti(0x4601), LCID_MIN_DRB, res) != nullptr) {
        ++nof_scheduled;
      }
    }
    return nof_scheduled;
  }

  static constexpr rnti_t          ue_rnti = to_rnti(0x4601);
  pucch_resource_manager           pucch_cfg_builder{32};
  const bool                       starts_in_fallback;
  const unsigned                   warmup;
  const cell_config_builder_params params;
};

/// Test fixture: a \ref blocked_crbs_test_fixture combined with gtest so that TEST_F can be used.
class blocked_crbs_test : public blocked_crbs_test_fixture, public ::testing::Test
{
public:
  using blocked_crbs_test_fixture::blocked_crbs_test_fixture;
};

} // namespace

TEST_F(blocked_crbs_test, allocations_avoid_blocked_crbs)
{
  // This fixture blocks the middle third of the band.
  ASSERT_GE(this->cell_cfg().params.dl_cfg_common.init_dl_bwp.generic_params.crbs.length(), 24)
      << "The test requires a BWP wide enough to block a middle band while leaving both edges free";

  // Runs the simulator (with its result consistency checks) over many slots, asserting that no PDSCH/PUSCH/PUCCH
  // allocation ever overlaps the blocked CRBs. Any violation of the blocked-CRB policy or any assertion triggered by
  // the blocked resources would fail this test.
  const unsigned nof_scheduled = this->run_and_check_allocations(80);

  // The UE must keep being scheduled with DL data in the unblocked region (not starved by the blocked band).
  ASSERT_GT(nof_scheduled, 0u) << "The UE stopped being scheduled while CRBs are blocked";
}

TEST_F(blocked_crbs_test, fallback_pdsch_avoids_blocked_crbs)
{
  // Create a fallback UE with the middle third blocked (no warm-up: the first fallback grants are scheduled right
  // after UE creation).
  blocked_crbs_test_fixture fb_fixture(this->sched_cfg.ue.blocked_crbs, /* starts_in_fallback */ true, /* warmup */ 0);

  // Wait for the first fallback grant (contention resolution Msg4 uses the fallback scheduler, i.e. DCI 1_0 in the
  // common search space) and verify it avoids the blocked CRBs.
  bool fallback_grant_checked = false;
  fb_fixture.run_slot_until([&]() {
    const sched_result& res = *fb_fixture.last_sched_result();
    for (const dl_msg_alloc& grant : res.dl.ue_grants) {
      const pdcch_dl_information* pdcch = ocudu::find_ue_dl_pdcch(grant.pdsch_cfg.rnti, res);
      if (pdcch != nullptr and pdcch->dci.type() == dci_dl_rnti_config_type::tc_rnti_f1_0) {
        EXPECT_FALSE(grant_in_blocked(grant.pdsch_cfg.rbs, *grant.pdsch_cfg.bwp_cfg, fb_fixture.blocked()))
            << fmt::format("Fallback PDSCH (rnti={}) allocated on a blocked CRB", to_value(grant.pdsch_cfg.rnti));
        fallback_grant_checked = true;
        return true;
      }
    }
    return false;
  });
  ASSERT_TRUE(fallback_grant_checked) << "No fallback PDSCH (DCI 1_0) was ever scheduled";
}
