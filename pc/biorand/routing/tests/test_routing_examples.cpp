// Port of TestRoutingExamples.cs (biorand/common fix-softlock-routes a66445d) with its test data (tests/data,
// MIT like the code). GetTestCase builds the graph exactly as the C# does, in the same order, so the node ids match.
#include "json.h"
#include "test.h"

#include <map>
#include <regex>

using namespace biorand::routing;
using namespace biorand::routing::test;

namespace
{
    struct TestCaseGraph
    {
        GraphPtr Graph;
        std::map<int, std::pair<int, int>> Expectations;   // key id -> [min, max] placements
    };

    bool Applies(const Json& x, int player, int scenario)
    {
        if (!x["player"].IsNull() && x["player"].Number != player)
            return false;
        if (!x["scenario"].IsNull() && x["scenario"].Number != scenario)
            return false;
        return true;
    }

    KeyKind ParseKeyKind(std::string s)
    {
        for (auto& c : s)
            c = (char)std::tolower((unsigned char)c);
        if (s == "reusuable")
            return KeyKind::Reusuable;
        if (s == "consumable")
            return KeyKind::Consumable;
        if (s == "removable")
            return KeyKind::Removable;
        throw std::runtime_error("bad key kind " + s);
    }

    TestCaseGraph GetTestCase(const std::string& name, int player, int scenario)
    {
        auto exampleGraph = Json::ParseFile(std::string(BIORAND_TEST_DATA) + "/" + name + ".json");

        const Json* testCase = nullptr;
        for (const auto& tc : exampleGraph["testCases"].Array)
            if (tc["scenario"].Number == scenario && tc["player"].Number == player)
            {
                testCase = &tc;
                break;
            }
        if (!testCase)
            throw std::runtime_error("no test case");

        GraphBuilder builder;
        auto startNode = builder.Room("START");

        std::map<int, Key> keys;
        for (const auto& kv : exampleGraph["keys"].Object)
            keys[std::stoi(kv.first)] = builder.Key(kv.second["name"].String, 1, ParseKeyKind(kv.second["kind"].String));

        std::map<std::string, Node> roomNodes;
        auto transformRequirement = [&](const std::string& s) -> Requirement {
            std::smatch match;
            static const std::regex re(R"(([a-z]+)\(([A-Za-z0-9_]+)\))");
            if (std::regex_search(s, match, re))
            {
                std::string kind = match[1], value = match[2];
                if (kind == "item")
                {
                    if (!value.empty() && std::all_of(value.begin(), value.end(), ::isdigit))
                        return Requirement(keys.at(std::stoi(value)));
                }
                else if (kind == "room")
                {
                    return Requirement(roomNodes.at(value));
                }
                else if (kind == "flag")
                {
                    if (!roomNodes.count(value))
                        roomNodes[value] = builder.Room(value);
                    return Requirement(roomNodes.at(value));
                }
            }
            throw std::runtime_error("Failed to parse requirement: " + s);
        };
        auto transformAll = [&](const Json& list) {
            std::vector<Requirement> result;
            for (const auto& r : list.Array)
                result.push_back(transformRequirement(r.String));
            return result;
        };

        for (const auto& kv : exampleGraph["rooms"].Object)
        {
            const auto& roomName = exampleGraph["roomNames"][kv.first].String;
            roomNodes[kv.first] = builder.Room("ROOM:" + roomName);

            for (const auto& item : kv.second["items"].Array)
            {
                if (!Applies(item, player, scenario))
                    continue;

                int group = item["kind"].String == "low" ? 2 : 1;
                auto reqs = transformAll(item["requires"]);

                std::string itemName = exampleGraph["itemNames"][std::to_string(item["globalId"].Number)].String;
                if (itemName.empty())
                    itemName = std::to_string(item["globalId"].Number);
                builder.Item("ITEM:" + roomName + "/" + itemName, group, roomNodes[kv.first], reqs);
            }
        }

        for (const auto& kv : exampleGraph["rooms"].Object)
        {
            for (const auto& door : kv.second["doors"].Array)
            {
                if (!Applies(door, player, scenario))
                    continue;

                const auto& kind = door["kind"].String;
                if (kind == "locked" || kind == "side")
                    continue;

                auto target = door["target"].String;
                if (target.find(':') != std::string::npos)
                    target = target.substr(0, target.find(':'));

                auto reqs = transformAll(door["requires"]);
                EdgeKind edgeKind = kind == "oneway" ? EdgeKind::OneWay
                    : kind == "noreturn"             ? EdgeKind::NoReturn
                    : kind == "unblock"              ? EdgeKind::UnlockTwoWay
                                                     : EdgeKind::TwoWay;
                builder.Edge(roomNodes.at(kv.first), roomNodes.at(target), edgeKind, reqs);
            }
            for (const auto& flag : kv.second["flags"].Array)
            {
                if (!Applies(flag, player, scenario))
                    continue;

                const auto& flagName = flag["name"].String;
                if (!roomNodes.count(flagName))
                    roomNodes[flagName] = builder.Room("FLAG:" + flagName);

                auto reqs = transformAll(flag["requires"]);
                builder.Edge(roomNodes.at(kv.first), roomNodes.at(flagName), EdgeKind::TwoWay, reqs);
            }
        }

        builder.Door(startNode, roomNodes.at((*testCase)["start"].String));

        TestCaseGraph result{builder.ToGraph(), {}};
        for (const auto& kv : (*testCase)["expectations"].Object)
            result.Expectations[keys.at(std::stoi(kv.first)).Id] = {(int)kv.second.Array[0].Number, (int)kv.second.Array[1].Number};
        return result;
    }

    // Graph.FromJson (Graph.cs): the serialised graph format (GraphSerializationDtos.cs).
    GraphPtr GraphFromJson(const std::string& path)
    {
        auto dto = Json::ParseFile(path);
        std::vector<Key> keys;
        std::map<int, Key> keyMap;
        for (const auto& k : dto["Keys"].Array)
        {
            keys.emplace_back((int)k["Id"].Number, (int)k["Group"].Number, ParseKeyKind(k["Kind"].String), k["Label"].String);
            keyMap[keys.back().Id] = keys.back();
        }
        std::vector<Node> nodes;
        std::map<int, Node> nodeMap;
        for (const auto& n : dto["Nodes"].Array)
        {
            const auto& kind = n["Kind"].String;
            if (kind != "Default" && kind != "Item")
                throw std::runtime_error("bad node kind " + kind);
            nodes.emplace_back((int)n["Id"].Number, (int)n["Group"].Number, kind == "Item" ? NodeKind::Item : NodeKind::Default, n["Label"].String);
            nodeMap[nodes.back().Id] = nodes.back();
        }
        std::vector<Edge> edges;
        for (const auto& e : dto["Edges"].Array)
        {
            std::vector<Requirement> reqs;
            for (const auto& r : e["Requires"].Array)
            {
                if (r["Kind"].String == "Key")
                    reqs.emplace_back(keyMap.at((int)r["Id"].Number));
                else
                    reqs.emplace_back(nodeMap.at((int)r["Id"].Number));
            }
            const auto& kind = e["Kind"].String;
            EdgeKind edgeKind = kind == "TwoWay" ? EdgeKind::TwoWay
                : kind == "UnlockTwoWay"         ? EdgeKind::UnlockTwoWay
                : kind == "OneWay"               ? EdgeKind::OneWay
                : kind == "NoReturn"             ? EdgeKind::NoReturn
                                                 : throw std::runtime_error("bad edge kind " + kind);
            edges.emplace_back(nodeMap.at((int)e["Source"].Number), nodeMap.at((int)e["Destination"].Number), reqs, edgeKind);
        }
        return std::make_shared<const Graph>(keys, nodes, edges);
    }
}

GraphPtr LoadRe2LeonA() { return GetTestCase("re2", 0, 0).Graph; }
GraphPtr LoadRe9MultiConsume() { return GraphFromJson(std::string(BIORAND_TEST_DATA) + "/re9_multiconsume.json"); }

TEST(Example_RE2_LEON_A)
{
    auto testCase = GetTestCase("re2", 0, 0);
    auto route = testCase.Graph->GenerateRoute(0);
    for (const auto& k : route.Graph->Keys)
    {
        int count = (int)route.GetItemsContainingKey(k).size();
        auto it = testCase.Expectations.find(k.Id);
        auto expected = it == testCase.Expectations.end() ? std::make_pair(0, 0) : it->second;
        ASSERT_TRUE(count >= expected.first, k.Label + " was placed " + std::to_string(count) + " times");
        ASSERT_TRUE(count <= expected.second, k.Label + " was placed " + std::to_string(count) + " times");
    }
    ASSERT_TRUE(route.AllNodesVisited, "");
}

// A graph with a OneWay chain dead-ending in a fork where multiple consumable keys compete for limited item
// slots. Under universal semantics the solver detects that the player could choose a wrong consumable-key ordering
// and softlock; the route generator rejects such placements (AllNodesVisited = false).
TEST(Example_RE9_MultiConsumable)
{
    auto graph = LoadRe9MultiConsume();
    for (int seed = 5609; seed < 5609 + 20; seed++)
    {
        auto route = graph->GenerateRoute(seed);
        ASSERT_TRUE(!route.AllNodesVisited, "Seed " + std::to_string(seed) + ": expected incomplete route but got complete.");
    }
}
