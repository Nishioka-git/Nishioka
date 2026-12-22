#ifndef RPL_OF0_H
#define RPL_OF0_H

#include "rpl-objective-function.h"

namespace ns3
{

/**
 * @ingroup rpl
 * @brief Objective Function Zero (\RFC{6552}), OCP = 0.
 *
 * Rank uses the OF0 formula:
 *   rank_increase = (Rf * Sp + Sr) * MinHopRankIncrease
 * Defaults follow RFC 6552 Sec. 6.3: Sp=3, Rf=1, Sr=0.
 *
 * Preferred-parent selection refuses candidates that violate \RFC{6550}
 * Sec. 8 Rank rules (MUST NOT), then prefers the lesser resulting Rank.
 * A backup feasible successor is selected when one is available
 * (\RFC{6552} Sec. 4.2.2 MUST constraints).
 */
class RplOf0 : public RplObjectiveFunction
{
  public:
    static TypeId GetTypeId();
    RplOf0();
    ~RplOf0() override;

    static constexpr uint8_t DEFAULT_STEP_OF_RANK = 3;
    static constexpr uint8_t MINIMUM_STEP_OF_RANK = 1;
    static constexpr uint8_t MAXIMUM_STEP_OF_RANK = 9;
    static constexpr uint8_t DEFAULT_RANK_FACTOR = 1;
    static constexpr uint8_t MINIMUM_RANK_FACTOR = 1;
    static constexpr uint8_t MAXIMUM_RANK_FACTOR = 4;
    static constexpr uint8_t DEFAULT_RANK_STRETCH = 0;
    static constexpr uint8_t MAXIMUM_RANK_STRETCH = 5;

    uint16_t GetOcp() const override;
    uint16_t CalculateRank(uint16_t parentRank, uint16_t minHopRankIncrease) const override;
    std::size_t SelectPreferredParent(const std::vector<RplParentCandidate>& candidates,
                                      const RplParentSelectionContext& ctx) const override;
    std::size_t SelectBackupParent(const std::vector<RplParentCandidate>& candidates,
                                   std::size_t preferredIndex,
                                   const RplParentSelectionContext& ctx) const override;

  private:
    uint8_t StepOfRank() const;
    uint8_t StretchOfRank(uint8_t sp) const;
    bool IsAcceptableParent(const RplParentCandidate& candidate,
                            const RplParentSelectionContext& ctx,
                            uint16_t* resultingRank) const;
    static bool VersionGreater(uint8_t a, uint8_t b);
    static bool VersionEqual(uint8_t a, uint8_t b);

    uint8_t m_stepOfRank;    //!< Sp (1..9)
    uint8_t m_rankFactor;    //!< Rf (1..4)
    uint8_t m_stretchOfRank; //!< Sr (0..5)
};

} // namespace ns3

#endif /* RPL_OF0_H */
