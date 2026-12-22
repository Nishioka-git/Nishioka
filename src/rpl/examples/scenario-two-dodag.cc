/*
 * 意図: 1 つの RPL Instance の中に、Root の異なる DODAG が 2 つできることを確認する。
 *
 * scenario.cc は Root 1 台の 3 ノードで、参加・DAO・UDP を確認する。
 * このファイルはそれとは別に、同じ Instance ID でも DODAGID が違えば
 * 別の木として区別できるかを見る。UDP の到達確認はしない。
 *
 * 配置は固定で、各 DODAG が枝分かれした木になるようにする。
 * 80 m 格子に置き、電波到達距離を 100 m にする。上下左右の隣（80 m）には届き、
 * 斜め（約 113 m）と 2 マス先（160 m）には届かない。
 * 届く組を線で結ぶと、その線がそのまま木の枝になる。
 *
 *   DODAG A                                DODAG B
 *      N0* --- N2 --- N10 --- N7 --- N5*
 *      |                              |
 *   N3 --- N1                         N6 --- N8
 *      |                              |
 *      N4                             N9
 *
 *   期待する親子: N1,N2 -> N0 / N3,N4 -> N1 / N6,N7 -> N5 / N8,N9 -> N6
 *
 * Node10 は境界ノードで、DODAG A の N2 と DODAG B の N7 の両方に届く。
 * 両方から Instance 0 の DIO を受け取るが、RFC 6550 Sec. 8.2.2.3 により
 * 1 つの Instance では 1 つの DODAG にしか参加できない。
 * 2 つの木が別々の Instance なら両方に参加できるので、ここで「同じ Instance」が
 * 動作として表れる。参加後に届く別 DODAG の DIO は [RPL DIO Ignore] として出る。
 *
 * N2 と N7 はどちらも Rank 4 なので、Node10 の Rank はどちらを選んでも 7 になる。
 * Grounded / Prf による DODAG の選択は未実装なので、先に届いた DIO の側に参加する。
 * どちらに入るかは固定せず、どちらか一方だけに入ったことを確認する。
 *
 * 両 Root は RPLInstanceID 0、Storing mode (MOP 2)。
 * DODAGID は Root のグローバルアドレスになる想定。
 *   DODAG A: Node0 の GUA
 *   DODAG B: Node5 の GUA
 *
 * 経路表のエントリには、そのノードが所属する DODAGID を付ける。
 * 20 秒後に各ノードの経路表を出し、最後に実際の親から組み立てた木を出す。
 *
 * 合格条件:
 *   - 全ノードが参加している
 *   - DODAGID は root A か root B のどちらか
 *   - 両方の DODAG に 1 台以上いる
 *   - Node0-9 の親が、上の期待する親子と一致する
 *   - Node10 は参加した側の境界ノード（N2 か N7）を親にしている
 *   - Node10 への下り経路は、参加した側の Root にだけある
 */

#include "ns3/core-module.h"
#include "ns3/internet-module.h"
#include "ns3/lr-wpan-module.h"
#include "ns3/mobility-module.h"
#include "ns3/rpl-module.h"
#include "ns3/sixlowpan-module.h"

#include <map>
#include <set>
#include <string>
#include <vector>

using namespace ns3;
// LrWpanMac など IEEE 802.15.4 の型は ns3::lrwpan にある。RPL の型は ns3 にある。
using namespace ns3::lrwpan;

namespace
{

constexpr uint16_t kPanId = 5;
constexpr uint32_t kNodeCount = 11;
constexpr double kGridM = 80.0;   // 上下左右の隣とは届き、斜めとは届かない間隔
constexpr double kRangeM = 100.0;
constexpr uint32_t kRootA = 0;
constexpr uint32_t kRootB = 5;
constexpr uint32_t kBridge = 10;
constexpr uint32_t kBridgeNeighborA = 2;
constexpr uint32_t kBridgeNeighborB = 7;
constexpr int kNoParent = -1;

// 格子上の位置（単位はマス）。ノード番号順。
const double kGridPos[kNodeCount][2] = {
    {1, 0}, // Node0 root A
    {1, 1}, // Node1
    {2, 0}, // Node2
    {0, 1}, // Node3
    {1, 2}, // Node4
    {5, 0}, // Node5 root B
    {5, 1}, // Node6
    {4, 0}, // Node7
    {6, 1}, // Node8
    {5, 2}, // Node9
    {3, 0}, // Node10 bridge (hears Node2 and Node7)
};

// Node10 の親はどちらの DODAG に入るかで変わるので、ここでは判定しない。
const int kExpectedParent[kNodeCount] = {kNoParent, 0, 0, 1, 1, kNoParent, 5, 5, 6, 6, kNoParent};

// ノードに載っている RPL を取り出す。以降の Root 指定と所属確認に使う。
Ptr<Rpl>
GetRpl(Ptr<Node> node)
{
    return Ipv6RoutingHelper::GetRouting<Rpl>(node->GetObject<Ipv6>()->GetRoutingProtocol());
}

void
PrintTopologyImage()
{
    // 1 マス 7 文字。
    std::cout << "Topology (fixed, grid 80 m, MaxRange 100 m, * = root, line = in range)\n"
              << "  y\\x   " "0      " "80     " "160    " "240    " "320    " "400    " "480\n"
              << "  y=0   " "       " "N0* -- " "N2 --- " "N10 -- " "N7 --- " "N5*\n"
              << "        " "       " "|      " "       " "       " "       " "|\n"
              << "  y=80  " "N3 --- " "N1     " "       " "       " "       " "N6 --- " "N8\n"
              << "        " "       " "|      " "       " "       " "       " "|\n"
              << "  y=160 " "       " "N4     " "       " "       " "       " "N9\n"
              << "DODAG A = N0-N4, DODAG B = N5-N9, N10 hears both (N2 and N7)\n"
              << "Expected: N1,N2->N0  N3,N4->N1  N6,N7->N5  N8,N9->N6  N10->N2 or N7\n\n";
}

void
PrintSubtree(uint32_t node,
             const std::vector<std::vector<uint32_t>>& children,
             const std::vector<Ptr<Rpl>>& rplByNode,
             const std::string& prefix)
{
    const std::vector<uint32_t>& kids = children[node];
    for (std::size_t k = 0; k < kids.size(); ++k)
    {
        const bool last = (k + 1 == kids.size());
        std::cout << prefix << (last ? "`-- " : "|-- ") << "Node" << kids[k]
                  << " (rank " << rplByNode[kids[k]]->GetRank() << ")"
                  << (kids[k] == kBridge ? " <- bridge" : "") << "\n";
        PrintSubtree(kids[k], children, rplByNode, prefix + (last ? "    " : "|   "));
    }
}

} // namespace

int
main(int argc, char** argv)
{
    CommandLine cmd(__FILE__);
    cmd.Parse(argc, argv);

    NodeContainer nodes;
    nodes.Create(kNodeCount);

    // 位置は固定。移動による参加のやり直しは、この確認の対象外。
    MobilityHelper mobility;
    mobility.SetMobilityModel("ns3::ConstantPositionMobilityModel");
    Ptr<ListPositionAllocator> positions = CreateObject<ListPositionAllocator>();
    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        positions->Add(Vector(kGridM * kGridPos[i][0], kGridM * kGridPos[i][1], 0.0));
    }
    mobility.SetPositionAllocator(positions);
    mobility.Install(nodes);

    // 到達距離を切ることで、DIO が格子の隣へだけ渡り、上の図の木になるようにする。
    LrWpanHelper lrWpanHelper;
    lrWpanHelper.SetPropagationDelayModel("ns3::ConstantSpeedPropagationDelayModel");
    lrWpanHelper.AddPropagationLossModel("ns3::RangePropagationLossModel",
                                         "MaxRange",
                                         DoubleValue(kRangeM));
    NetDeviceContainer lrwpanDevices = lrWpanHelper.Install(nodes);

    // PAN ID を揃え、短いアドレスをノードごとに変える。
    // 6LoWPAN はこの短いアドレスから IPv6 のインタフェース ID を作る。
    // 802.15.4 のスキャンやアソシエーションは行わない。
    for (uint32_t i = 0; i < lrwpanDevices.GetN(); ++i)
    {
        Ptr<LrWpanMac> mac = lrwpanDevices.Get(i)->GetObject<LrWpanNetDevice>()->GetMac();
        mac->SetPanId(kPanId);
        Ptr<MacPibAttributes> shortAttr = Create<MacPibAttributes>();
        shortAttr->macShortAddress = Mac16Address(static_cast<uint16_t>(i + 1));
        mac->MlmeSetRequest(MacPibAttributeIdentifier::macShortAddress, shortAttr);
    }

    // ルーティングを RPL にする。
    RplHelper rplHelper;
    InternetStackHelper internetv6;
    internetv6.SetRoutingHelper(rplHelper);
    internetv6.Install(nodes);

    // 全ノードを同じ Instance 0 に置く。
    // Instance が同じでも、Root が違えば DODAGID の違う木になる、という点が確認対象。
    std::vector<Ptr<Rpl>> rplByNode;
    rplByNode.reserve(kNodeCount);
    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        Ptr<Rpl> rpl = GetRpl(nodes.Get(i));
        NS_ABORT_MSG_UNLESS(rpl, "RPL routing protocol was not installed on node " << i);
        rpl->SetAttribute("RplInstanceId", UintegerValue(0));
        rplByNode.push_back(rpl);
    }

    // 2 台を Root にする。Instance ID はどちらも 0。MOP 2 なので、DAO で下り経路も作る。
    for (uint32_t root : {kRootA, kRootB})
    {
        rplByNode[root]->SetRoot(true);
        rplByNode[root]->SetAttribute(
            "ModeOfOperation",
            EnumValue<ModeOfOperation>(ModeOfOperation::STORING_NO_MULTICAST));
    }

    SixLowPanHelper sixlowpan;
    NetDeviceContainer devices = sixlowpan.Install(lrwpanDevices);

    // グローバルアドレスを付ける。2 番目の引数 true はアドレス設定を有効にする指定。
    // DODAGID には、このあと読む Root のグローバルアドレスを使う。
    Ipv6AddressHelper ipv6;
    ipv6.SetBase(Ipv6Address("2001:2::"), Ipv6Prefix(64));
    Ipv6InterfaceContainer deviceInterfaces = ipv6.Assign(devices,
                                                          std::vector<bool>(kNodeCount, true),
                                                          std::vector<bool>(kNodeCount, false));

    // 合格判定で使う DODAGID。Root 自身のグローバルアドレスと一致する想定。
    const Ipv6Address rootA = deviceInterfaces.GetAddress(kRootA, 1);
    const Ipv6Address rootB = deviceInterfaces.GetAddress(kRootB, 1);
    const Ipv6Address bridgeGua = deviceInterfaces.GetAddress(kBridge, 1);

    PrintTopologyImage();
    std::cout << "Instance: all nodes RplInstanceId=0; MOP=2 (Storing)\n"
              << "Expect: DODAGID " << rootA << " for Node0-4, " << rootB
              << " for Node5-9, one of them for Node10.\n\n";

    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        std::cout << "Node" << i << " GUA=" << deviceInterfaces.GetAddress(i, 1) << "\n";
    }
    std::cout << "\n";

    // 20 秒は、DIO の広がりと DAO の下り経路が揃うのを待つ時間。
    // 経路表を出し、2 つの木の DODAGID が混ざっていないかを目で確認できるようにする。
    const Time simTime = Seconds(20);
    Simulator::Schedule(simTime, []() {
        std::cout << "\n=== Routing table of each node at " << Simulator::Now().As(Time::S)
                  << " ===\n";
    });
    Ptr<OutputStreamWrapper> stream = Create<OutputStreamWrapper>(&std::cout);
    for (uint32_t i = 0; i < rplByNode.size(); ++i)
    {
        Simulator::Schedule(simTime, &Rpl::PrintRoutingTable, rplByNode[i], stream, Time::S);
    }

    Simulator::Stop(simTime + MicroSeconds(1));
    Simulator::Run();

    // 親はリンクローカルで表示されるので、ノード番号に戻すための対応表を作る。
    std::map<Ipv6Address, uint32_t> llaToNode;
    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        Ptr<Ipv6> ip = nodes.Get(i)->GetObject<Ipv6>();
        for (uint32_t ifc = 0; ifc < ip->GetNInterfaces(); ++ifc)
        {
            for (uint32_t a = 0; a < ip->GetNAddresses(ifc); ++a)
            {
                const Ipv6Address addr = ip->GetAddress(ifc, a).GetAddress();
                if (addr.IsLinkLocal())
                {
                    llaToNode[addr] = i;
                }
            }
        }
    }

    // 終了後の所属と親を集計する。
    std::cout << "\n=== Final DODAG membership (Instance 0) ===\n";
    std::set<Ipv6Address> seen;
    bool allJoined = true;
    bool idsKnown = true;
    bool treeAsExpected = true;
    uint32_t countA = 0;
    uint32_t countB = 0;
    std::vector<int> actualParent(kNodeCount, kNoParent);
    std::vector<std::vector<uint32_t>> children(kNodeCount);

    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        Ptr<Rpl> rpl = rplByNode[i];
        const Ipv6Address id = rpl->GetDodagId();
        seen.insert(id);
        if (!rpl->IsJoined())
        {
            allJoined = false;
        }
        // Root 以外のアドレスが DODAGID になっていれば、想定した 2 つの木ではない。
        if (id != rootA && id != rootB)
        {
            idsKnown = false;
        }
        if (id == rootA)
        {
            ++countA;
        }
        if (id == rootB)
        {
            ++countB;
        }

        auto found = llaToNode.find(rpl->GetPreferredParent());
        if (!rpl->IsRoot() && found != llaToNode.end())
        {
            actualParent[i] = static_cast<int>(found->second);
            children[found->second].push_back(i);
        }
        if (i != kBridge && actualParent[i] != kExpectedParent[i])
        {
            treeAsExpected = false;
        }

        std::cout << "Node" << i << " joined=" << rpl->IsJoined() << " root=" << rpl->IsRoot()
                  << " rank=" << rpl->GetRank() << " parent=" << rpl->GetPreferredParent();
        if (actualParent[i] != kNoParent)
        {
            std::cout << " (Node" << actualParent[i] << ")";
        }
        std::cout << " DODAGID=" << id << "\n";
    }

    // 境界ノードは、参加した側の隣を親にし、その側の Root にだけ下り経路があるはず。
    const Ipv6Address bridgeDodag = rplByNode[kBridge]->GetDodagId();
    const bool bridgeInA = (bridgeDodag == rootA);
    const bool bridgeInB = (bridgeDodag == rootB);
    const int bridgeParent = actualParent[kBridge];
    const bool bridgeParentOk =
        (bridgeInA && bridgeParent == static_cast<int>(kBridgeNeighborA)) ||
        (bridgeInB && bridgeParent == static_cast<int>(kBridgeNeighborB));
    const bool routeAtA = rplByNode[kRootA]->HasDownwardRoute(bridgeGua);
    const bool routeAtB = rplByNode[kRootB]->HasDownwardRoute(bridgeGua);
    const bool bridgeRoutesOk = (bridgeInA && routeAtA && !routeAtB) ||
                                (bridgeInB && routeAtB && !routeAtA);

    std::cout << "\n=== Bridge node (hears both DODAGs on Instance 0) ===\n"
              << "Node" << kBridge << " joined DODAG " << (bridgeInA ? "A" : bridgeInB ? "B" : "?")
              << " DODAGID=" << bridgeDodag << " parent=Node" << bridgeParent << "\n"
              << "  Root A has DOWNWARD to Node" << kBridge << ": " << routeAtA << "\n"
              << "  Root B has DOWNWARD to Node" << kBridge << ": " << routeAtB << "\n"
              << "  DIOs from the other DODAG are logged as [RPL DIO Ignore] node=" << kBridge
              << "\n";

    // 実際の親から組み立てた木。上の期待する親子と見比べられるようにする。
    std::cout << "\n=== Formed DODAG trees (from preferred parents) ===\n";
    for (uint32_t root : {kRootA, kRootB})
    {
        std::cout << (root == kRootA ? "DODAG A" : "DODAG B")
                  << "  DODAGID=" << rplByNode[root]->GetDodagId() << "\n"
                  << "Node" << root << " (root, rank " << rplByNode[root]->GetRank() << ")\n";
        PrintSubtree(root, children, rplByNode, "");
        std::cout << "\n";
    }
    for (uint32_t i = 0; i < kNodeCount; ++i)
    {
        if (!rplByNode[i]->IsRoot() && actualParent[i] == kNoParent)
        {
            std::cout << "Node" << i << " is not attached to either tree\n";
        }
    }

    // 片側だけができた場合や、親子・境界ノードの所属が想定と違う場合は不合格。
    const bool twoDodags = (countA > 0 && countB > 0 && idsKnown && allJoined);
    const bool pass = twoDodags && treeAsExpected && bridgeParentOk && bridgeRoutesOk;
    std::cout << "DODAG A members=" << countA << " DODAG B members=" << countB
              << " distinct DODAGIDs=" << seen.size()
              << " tree matches expected=" << (treeAsExpected ? "yes" : "no")
              << " bridge in one DODAG only=" << (bridgeParentOk && bridgeRoutesOk ? "yes" : "no")
              << "\n";
    if (pass)
    {
        std::cout << "PASS: one Instance contains two tree-shaped DODAGs; the bridge node joined "
                     "only one of them.\n";
    }
    else
    {
        std::cout << "UNEXPECTED: two DODAGs, the expected tree shape, or single membership of the "
                     "bridge node were not observed.\n";
    }

    Simulator::Destroy();
    return pass ? 0 : 1;
}
