#ifndef RPL_OBJECTIVE_FUNCTION_H
#define RPL_OBJECTIVE_FUNCTION_H

#include "rpl-header.h"

#include "ns3/ipv6-address.h"
#include "ns3/object.h"

#include <cstdint>
#include <limits>
#include <vector>

namespace ns3
{

/**
 * @ingroup rpl
 * @brief One neighbor advertising a DIO, kept as a parent candidate.
 *
 * Preferred-parent selection and Rank computation are delegated to
 * RplObjectiveFunction (\RFC{6552} OF0, later MRHOF, etc.).
 */
struct RplParentCandidate
{
    Ipv6Address address; //!< DIO source (link-local)
    uint32_t interface{0};
    uint16_t rank{0xffff}; //!< Rank advertised in the DIO
    uint8_t versionNumber{0};
    uint8_t dodagPreference{0};
    bool grounded{false};
    Ipv6Address dodagId;
    ModeOfOperation mop{ModeOfOperation::NO_DOWNWARD_ROUTES};
    uint8_t dtsn{0};
};

/**
 * @ingroup rpl
 * @brief Inputs for OF parent / backup selection (\RFC{6550} Sec. 8, \RFC{6552}).
 */
struct RplParentSelectionContext
{
    uint16_t minHopRankIncrease{1};
    uint16_t maxRankIncrease{0}; //!< 0 disables the L+MaxRankIncrease cap
    uint16_t lowestAdvertisedRank{0xffff}; //!< L within the current DODAG Version
    uint16_t currentRank{0xffff};
    uint8_t currentVersion{0};
    Ipv6Address currentDodagId{Ipv6Address::GetZero()};
    bool joined{false};
    std::size_t currentPreferredIndex{std::numeric_limits<std::size_t>::max()};
};

/**
 * @ingroup rpl
 * @brief Objective Function interface (\RFC{6550} / companion OFs).
 *
 * Selected by OCP from DODAG Configuration.  OF0 is OCP 0 (\RFC{6552}).
 */
class RplObjectiveFunction : public Object
{
  public:
    static TypeId GetTypeId();
    ~RplObjectiveFunction() override;

    static constexpr std::size_t NPOS = std::numeric_limits<std::size_t>::max();
    static constexpr uint16_t INFINITE_RANK = 0xffff;

    /**
     * @return Objective Code Point for this OF
     */
    virtual uint16_t GetOcp() const = 0;

    /**
     * @brief Compute this node's Rank if @p parentRank is chosen as preferred parent.
     */
    virtual uint16_t CalculateRank(uint16_t parentRank, uint16_t minHopRankIncrease) const = 0;

    /**
     * @brief Choose preferred parent among candidates.
     * @return index into @p candidates, or NPOS if none is usable
     */
    virtual std::size_t SelectPreferredParent(const std::vector<RplParentCandidate>& candidates,
                                              const RplParentSelectionContext& ctx) const = 0;

    /**
     * @brief Choose a backup feasible successor (\RFC{6552} Sec. 4.2.2).
     * @param preferredIndex index of the selected preferred parent
     * @return index into @p candidates, or NPOS if none is usable
     */
    virtual std::size_t SelectBackupParent(const std::vector<RplParentCandidate>& candidates,
                                           std::size_t preferredIndex,
                                           const RplParentSelectionContext& ctx) const = 0;
};

} // namespace ns3

#endif /* RPL_OBJECTIVE_FUNCTION_H */
