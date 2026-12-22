#ifndef RPL_H
#define RPL_H

#include "rpl-header.h"
#include "rpl-instance.h"
#include "rpl-objective-function.h"
#include "rpl-tables.h"

#include "ns3/ipv6-routing-protocol.h"
#include "ns3/ipv6.h"
#include "ns3/nstime.h"
#include "ns3/trickle-timer.h"

#include <map>
#include <memory>
#include <set>
#include <vector>

namespace ns3
{

/**
 * @ingroup ipv6Routing
 * @defgroup rpl RPL
 *
 * RPL (IPv6 Routing Protocol for Low-Power and Lossy Networks) defined in
 * \RFC{6550}.  Control messages are carried in ICMPv6 (type 155).
 */

/**
 * @ingroup rpl
 * @brief All-RPL-nodes link-local multicast (\RFC{6550} Section 6)
 */
static const Ipv6Address RPL_ALL_NODES_MULTICAST("ff02::1a");

/**
 * @ingroup rpl
 * @brief RPL ルーティングプロトコル（\RFC{6550}）
 *
 * Per \RFC{6550} Sec. 5 a node may belong to multiple RPL Instances.
 * Every Instance (including the default) is stored in m_instances with its
 * own DODAG view and routing table.  Control messages are dispatched by
 * RPLInstanceID onto a single RplInstance& code path.
 *
 * Upward path: DIS / Trickle DIO / OF0 parent selection.
 * Downward path: Storing mode DAO (MOP 2/3).
 */
class Rpl : public Ipv6RoutingProtocol
{
  public:
    Rpl();
    ~Rpl() override;

    static TypeId GetTypeId();

    Ptr<Ipv6Route> RouteOutput(Ptr<Packet> p,
                               const Ipv6Header& header,
                               Ptr<NetDevice> oif,
                               Socket::SocketErrno& sockerr) override;
    bool RouteInput(Ptr<const Packet> p,
                    const Ipv6Header& header,
                    Ptr<const NetDevice> idev,
                    const UnicastForwardCallback& ucb,
                    const MulticastForwardCallback& mcb,
                    const LocalDeliverCallback& lcb,
                    const ErrorCallback& ecb) override;
    void NotifyInterfaceUp(uint32_t interface) override;
    void NotifyInterfaceDown(uint32_t interface) override;
    void NotifyAddAddress(uint32_t interface, Ipv6InterfaceAddress address) override;
    void NotifyRemoveAddress(uint32_t interface, Ipv6InterfaceAddress address) override;
    void NotifyAddRoute(Ipv6Address dst,
                        Ipv6Prefix mask,
                        Ipv6Address nextHop,
                        uint32_t interface,
                        Ipv6Address prefixToUse = Ipv6Address::GetZero()) override;
    void NotifyRemoveRoute(Ipv6Address dst,
                           Ipv6Prefix mask,
                           Ipv6Address nextHop,
                           uint32_t interface,
                           Ipv6Address prefixToUse = Ipv6Address::GetZero()) override;
    void SetIpv6(Ptr<Ipv6> ipv6) override;
    void PrintRoutingTable(Ptr<OutputStreamWrapper> stream,
                           Time::Unit unit = Time::S) const override;

    void SetInterfaceExclusions(std::set<uint32_t> exceptions);
    void AddDefaultRouteTo(Ipv6Address nextHop, uint32_t interface);

    /** Ensure participation in an Instance (creates empty state if needed). */
    void EnableInstance(uint8_t instanceId);

    void SetRoot(bool isRoot);
    void SetRoot(uint8_t instanceId, bool isRoot);

    bool IsRoot() const;
    bool IsRoot(uint8_t instanceId) const;

    bool IsJoined() const;
    bool IsJoined(uint8_t instanceId) const;

    Ipv6Address GetPreferredParent() const;
    Ipv6Address GetPreferredParent(uint8_t instanceId) const;

    uint16_t GetRank() const;
    uint16_t GetRank(uint8_t instanceId) const;

    Ipv6Address GetDodagId() const;
    Ipv6Address GetDodagId(uint8_t instanceId) const;

    bool HasDownwardRoute(Ipv6Address dest);
    bool HasDownwardRoute(uint8_t instanceId, Ipv6Address dest);

  protected:
    void DoDispose() override;
    void DoInitialize() override;

  private:
    RplInstance& GetOrCreateInstance(uint8_t instanceId);
    RplInstance* GetInstance(uint8_t instanceId);
    const RplInstance* GetInstance(uint8_t instanceId) const;
    RplInstance& DefaultInstance();
    const RplInstance& DefaultInstance() const;
    void ApplySeeds(RplInstance& inst) const;
    void BecomeRoot(RplInstance& inst);
    void ClearRoot(RplInstance& inst);

    void BindToInterface(uint32_t interface);
    void UnbindFromInterface(uint32_t interface);
    void Receive(Ptr<Socket> socket);
    void HandleDio(Ptr<Packet> packet, Ipv6Address src, Ipv6Address dst, uint32_t interface);
    void HandleDis(Ptr<Packet> packet, Ipv6Address src, Ipv6Address dst, uint32_t interface);
    void HandleDao(Ptr<Packet> packet, Ipv6Address src, Ipv6Address dst, uint32_t interface);
    void HandleDaoAck(Ptr<Packet> packet, Ipv6Address src, Ipv6Address dst, uint32_t interface);

    void ProcessDio(RplInstance& inst,
                    Ptr<Packet> packet,
                    const DioBaseObjectHeader& dio,
                    Ipv6Address src,
                    uint32_t interface);
    void ProcessDao(RplInstance& inst,
                    Ptr<Packet> packet,
                    const DaoBaseObjectHeader& dao,
                    Ipv6Address src,
                    uint32_t interface);

    void EnsureObjectiveFunction(RplInstance& inst);
    void UpdateParentCandidate(RplInstance& inst,
                               Ipv6Address parent,
                               uint32_t interface,
                               const DioBaseObjectHeader& dio);
    std::size_t FindParentCandidateIndex(const RplInstance& inst, Ipv6Address parent) const;
    void MaybeUpdatePreferredParent(RplInstance& inst);
    void AcceptParent(RplInstance& inst, const RplParentCandidate& candidate);
    /** Poison and leave the current DODAG when no acceptable parent remains. */
    void DetachFromDodag(RplInstance& inst);
    RplParentSelectionContext MakeParentSelectionContext(const RplInstance& inst,
                                                         std::size_t currentPreferredIndex) const;
    void UpdateBackupParent(RplInstance& inst, std::size_t preferredIndex);
    void NoteAdvertisedRank(RplInstance& inst);
    void InstallParentDefaultRoute(RplInstance& inst);
    void ApplyDodagConfiguration(RplInstance& inst, const DodagConfigurationOptionHeader& config);
    void ConfigureTrickle(RplInstance& inst);
    void StartTrickle(RplInstance& inst);
    void StopTrickle(RplInstance& inst);
    void ScheduleDao(RplInstance& inst);
    void SendDao(uint8_t instanceId);
    void SendDio(uint8_t instanceId);
    void SendDioOnInterface(RplInstance& inst,
                            uint32_t interface,
                            Ptr<Socket> socket,
                            Ipv6Address dst);
    void SendDaoAck(RplInstance& inst,
                    Ipv6Address dst,
                    uint32_t interface,
                    uint8_t daoSequence,
                    uint8_t status);
    DioBaseObjectHeader BuildDioHeader(RplInstance& inst);
    DodagConfigurationOptionHeader BuildDodagConfiguration(const RplInstance& inst) const;
    void AddNetworkRouteTo(RplInstance& inst,
                           Ipv6Address network,
                           Ipv6Prefix networkPrefix,
                           Ipv6Address nextHop,
                           uint32_t interface);

    bool IsStoringMode(const RplInstance& inst) const;
    Ptr<Socket> GetSocketForInterface(uint32_t interface) const;
    bool IsLocalAddress(Ipv6Address addr) const;

    void SendDis();
    void SendDisOnInterface(uint32_t interface, Ptr<Socket> socket);
    void ScheduleNextDis();

    Ipv6Address SelectDodagId(uint32_t interface) const;
    Ipv6Address GetLinkLocalAddress(uint32_t interface) const;

    Ptr<Ipv6Route> Lookup(Ipv6Address dest, bool setSource, Ptr<NetDevice> oif);

    void RemoveNetworkRoute(Ipv6Address network, Ipv6Prefix networkPrefix);
    void InvalidateRoutesOnInterface(uint32_t interface);

    Ptr<Ipv6> m_ipv6;

    /** All Instances keyed by RPLInstanceID (\RFC{6550} Sec. 5). */
    std::map<uint8_t, std::unique_ptr<RplInstance>> m_instances;
    bool m_acceptHeardInstances; //!< Auto-create Instance state from heard DIO IDs

    bool m_isRoot; //!< TypeId seed for the default Instance
    std::set<uint32_t> m_interfaceExclusions;
    bool m_initialized;

    std::map<Ptr<Socket>, uint32_t> m_sockets;
    Ptr<Socket> m_multicastRecvSocket;

    // Seeds applied when creating an Instance (also TypeId attributes).
    uint8_t m_dioIntervalMin;
    uint8_t m_dioIntervalDoublings;
    uint16_t m_dioRedundancy;
    bool m_authEnabled;
    uint8_t m_pathControlSize;
    uint16_t m_maxRankIncrease;
    uint16_t m_minHopRankIncrease;
    uint16_t m_ocp;
    uint8_t m_defaultLifetime;
    uint16_t m_lifetimeUnit;
    Time m_disInterval;
    uint32_t m_disMaxAttempts;
    uint32_t m_disAttempts;
    EventId m_disTimerEvent;
    uint8_t m_rplInstanceId;
    uint8_t m_versionNumber;
    ModeOfOperation m_mop;
    Time m_daoDelay;
};

} // namespace ns3

#endif /* RPL_H */
